// kegwatch pour engine: plain C++ with no ESPHome headers, so it can be
// unit-tested on the host (test/engine_test.cpp).
//
// One Keg per port. Feed it weight samples (kg, already tared and
// calibrated) and flow-meter pulse increments. tick() it often (~100 ms).
// It detects pours, confirms each pour's volume against the settled weight
// drop, auto-calibrates the flow meter's K-factor (pulses per litre), flags
// kicked or foaming kegs, and queues one PourRecord per finished pour.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>

namespace kw {

enum PourFlags : uint8_t {
  FLAG_KICKED = 1 << 0,       // flow without a matching weight drop (empty / foam)
  FLAG_CLEANING = 1 << 1,     // poured in cleaning mode, not counted
  FLAG_UNCONFIRMED = 1 << 2,  // the scale never settled (or no scale), flow volume only
  FLAG_WEIGHT_ONLY = 1 << 3,  // port has no flow meter, detected from a weight drop
};

struct PourRecord {
  uint8_t port = 0;           // 1..4
  uint32_t start_ms = 0;      // millis() when the pour started
  uint32_t duration_ms = 0;
  float volume_l = 0;         // the best estimate (weight if confirmed and sane, else flow)
  float volume_flow_l = NAN;  // pulses / K
  float volume_weight_l = NAN;
  float peak_lpm = 0;
  float k_used = 0;
  uint8_t flags = 0;
};

class Keg {
 public:
  // ---- configuration (set from ESPHome numbers / switches) ----
  uint8_t port = 1;
  float k_ppl = 5600.0f;       // pulses per litre
  float sg = 1.010f;           // beer specific gravity (≈ FG)
  float empty_kg = 13.5f;      // empty keg (US 1/2 barrel ≈ 13.5 kg)
  float full_l = 58.67f;       // nominal keg volume (US 1/2 barrel)
  bool flow_enabled = true;    // false = no flow meter on this port, weight-only detection
  bool auto_k = true;
  bool cleaning = false;

  // ---- tunables ----
  uint32_t start_pulses = 8;          // pulses within start_window_ms to call it a pour
                                      // (capped at ~1.5 ml worth, so coarse meters work too)
  uint32_t start_window_ms = 500;
  uint32_t end_idle_ms = 2000;        // no pulses this long = pour finished
  uint32_t settle_ms = 1500;          // wait after the pour before trusting the scale
  uint32_t confirm_timeout_ms = 30000;
  uint32_t stable_window_ms = 2000;   // weight must stay inside stable_band_kg this long
  float stable_band_kg = 0.06f;
  float min_confirm_l = 0.15f;        // smaller pours don't touch K
  float kick_ratio = 0.40f;           // weight volume < 40% of flow volume = kicked/foam
  float k_alpha = 0.5f;               // how far K moves toward the measured value per pour
  float k_step_clamp = 0.10f;         // max ±10% K change per pour
  float weight_only_drop_kg = 0.15f;  // weight-only ports: drop this big = a pour
  float refill_rise_kg = 2.0f;        // stable weight rises this much = keg swapped

  // ---- inputs ----
  void set_weight(float kg, uint32_t now) {
    if (std::isnan(kg)) return;
    last_weight_ = kg;
    last_weight_ms_ = now;
    // stability: track min/max since the window started
    if (std::isnan(win_min_) || kg < win_min_) win_min_ = kg;
    if (std::isnan(win_max_) || kg > win_max_) win_max_ = kg;
    if (win_max_ - win_min_ > stable_band_kg) {
      // reset the window around the newest sample
      win_start_ms_ = now;
      win_min_ = win_max_ = kg;
      stable_ = false;
      return;
    }
    if (now - win_start_ms_ >= stable_window_ms) {
      stable_ = true;
      stable_kg_ = (win_min_ + win_max_) * 0.5f;
      stable_ms_ = now;
      on_stable_(now);
    }
  }

  void add_pulses(uint32_t n, uint32_t now) {
    if (n == 0 || !flow_enabled) return;
    // rate window (last ~1 s)
    rate_hist_[rate_idx_] = {now, n};
    rate_idx_ = (rate_idx_ + 1) % kRateSlots;
    if (st_ == State::CONFIRM) {
      // a new pour started before the last one could be confirmed
      finish_confirm_(now, /*timed_out=*/true);
    }
    if (st_ == State::IDLE) {
      if (now - pre_start_ms_ > start_window_ms) {
        pre_start_ms_ = now;
        pre_pulses_ = 0;
      }
      pre_pulses_ += n;
      const uint32_t need = std::max<uint32_t>(2, std::min<uint32_t>(start_pulses, (uint32_t) (k_ppl * 0.0015f + 0.5f)));
      if (pre_pulses_ >= need) {
        st_ = State::POURING;
        pour_ = PourRecord{};
        pour_.port = port;
        pour_.start_ms = pre_start_ms_;
        pour_.k_used = k_ppl;
        pour_pulses_ = pre_pulses_;
        weight_before_ = has_baseline_ ? baseline_kg_ : NAN;
        last_pulse_ms_ = now;
        pre_pulses_ = 0;
      }
      return;
    }
    if (st_ == State::POURING) {
      pour_pulses_ += n;
      last_pulse_ms_ = now;
      float r = flow_lpm(now);
      if (r > pour_.peak_lpm) pour_.peak_lpm = r;
    }
  }

  void tick(uint32_t now) {
    if (st_ == State::POURING && now - last_pulse_ms_ > end_idle_ms) {
      pour_.duration_ms = last_pulse_ms_ - pour_.start_ms;
      pour_.volume_flow_l = pour_pulses_ / k_ppl;
      end_ms_ = last_pulse_ms_;
      st_ = State::CONFIRM;
      stable_ = false;  // need a fresh stable reading after the pour
      win_start_ms_ = now;
      win_min_ = win_max_ = last_weight_;
    }
    if (st_ == State::CONFIRM && now - end_ms_ > confirm_timeout_ms) {
      finish_confirm_(now, /*timed_out=*/true);
    }
  }

  // ---- outputs ----
  bool pouring() const { return st_ == State::POURING; }
  bool stable() const { return stable_; }
  float stable_kg() const { return has_baseline_ ? baseline_kg_ : NAN; }
  float last_weight() const { return last_weight_; }
  float current_pour_l() const { return st_ == State::POURING ? pour_pulses_ / k_ppl : 0.0f; }

  float flow_lpm(uint32_t now) const {
    uint32_t pulses = 0;
    for (const auto &s : rate_hist_)
      if (s.n && now - s.ms <= 1000) pulses += s.n;
    return k_ppl > 0 ? pulses / k_ppl * 60.0f : 0.0f;
  }

  // Litres left: from the settled weight, minus whatever is being poured now.
  float volume_left_l() const {
    if (!has_baseline_) return NAN;
    float v = (baseline_kg_ - empty_kg) / density_();
    v -= current_pour_l();
    return v < 0 ? 0 : v;
  }

  bool has_record() const { return !records_.empty(); }
  PourRecord pop_record() {
    PourRecord r = records_.front();
    records_.pop_front();
    return r;
  }
  bool take_k_changed() {
    bool c = k_changed_;
    k_changed_ = false;
    return c;
  }
  bool take_refill() {
    bool c = refill_;
    refill_ = false;
    return c;
  }

 private:
  enum class State { IDLE, POURING, CONFIRM };
  static constexpr int kRateSlots = 16;
  struct RateSlot {
    uint32_t ms = 0;
    uint32_t n = 0;
  };

  float density_() const { return sg * 0.998f; }  // kg per litre

  void on_stable_(uint32_t now) {
    if (st_ == State::CONFIRM) {
      if (now - end_ms_ >= settle_ms) finish_confirm_(now, false);
      return;
    }
    if (st_ == State::POURING) return;
    // IDLE
    if (!has_baseline_) {
      baseline_kg_ = stable_kg_;
      has_baseline_ = true;
      return;
    }
    float drop = baseline_kg_ - stable_kg_;
    if (-drop >= refill_rise_kg) {
      refill_ = true;  // keg swapped / refilled
      baseline_kg_ = stable_kg_;
      return;
    }
    if (!flow_enabled && drop >= weight_only_drop_kg) {
      PourRecord r;
      r.port = port;
      r.start_ms = now;
      r.volume_weight_l = drop / density_();
      r.volume_l = r.volume_weight_l;
      r.flags = FLAG_WEIGHT_ONLY | (cleaning ? FLAG_CLEANING : 0);
      push_(r);
      baseline_kg_ = stable_kg_;
      return;
    }
    // drift tracking (small changes, temperature, condensation)
    if (std::fabs(drop) < weight_only_drop_kg) baseline_kg_ = stable_kg_;
    else if (flow_enabled) baseline_kg_ = stable_kg_;  // unexplained change: accept it
  }

  void finish_confirm_(uint32_t now, bool timed_out) {
    PourRecord r = pour_;
    if (cleaning) r.flags |= FLAG_CLEANING;
    if (timed_out || std::isnan(weight_before_)) {
      r.flags |= FLAG_UNCONFIRMED;
      r.volume_l = r.volume_flow_l;
    } else {
      r.volume_weight_l = (weight_before_ - stable_kg_) / density_();
      if (r.volume_flow_l >= min_confirm_l && r.volume_weight_l < kick_ratio * r.volume_flow_l) {
        r.flags |= FLAG_KICKED;
        r.volume_l = r.volume_weight_l > 0 ? r.volume_weight_l : 0;
      } else {
        r.volume_l = r.volume_weight_l;
        if (auto_k && !cleaning && r.volume_flow_l >= min_confirm_l && r.volume_weight_l > 0) {
          float ratio = r.volume_flow_l / r.volume_weight_l;
          if (ratio > 0.5f && ratio < 2.0f) {
            float f = 1.0f + k_alpha * (ratio - 1.0f);
            if (f > 1.0f + k_step_clamp) f = 1.0f + k_step_clamp;
            if (f < 1.0f - k_step_clamp) f = 1.0f - k_step_clamp;
            k_ppl *= f;
            k_changed_ = true;
          }
        }
      }
      baseline_kg_ = stable_kg_;
    }
    push_(r);
    st_ = State::IDLE;
  }

  void push_(const PourRecord &r) {
    if (records_.size() >= 64) records_.pop_front();
    records_.push_back(r);
  }

  State st_ = State::IDLE;
  PourRecord pour_;
  uint32_t pour_pulses_ = 0;
  uint32_t pre_pulses_ = 0, pre_start_ms_ = 0, last_pulse_ms_ = 0, end_ms_ = 0;
  float weight_before_ = NAN;

  float last_weight_ = NAN;
  uint32_t last_weight_ms_ = 0;
  float win_min_ = NAN, win_max_ = NAN;
  uint32_t win_start_ms_ = 0;
  bool stable_ = false;
  float stable_kg_ = NAN;
  uint32_t stable_ms_ = 0;
  float baseline_kg_ = NAN;
  bool has_baseline_ = false;

  RateSlot rate_hist_[kRateSlots];
  int rate_idx_ = 0;

  std::deque<PourRecord> records_;
  bool k_changed_ = false;
  bool refill_ = false;
};

// ---- emulation helper (only driven by the sim package) ----
struct Sim {
  bool active = false;
  int port = 0;              // 1..4 while pouring
  uint32_t until_ms = 0;
  uint32_t last_ms = 0;
  float lpm = 4.0f;
  float true_k_factor = 1.08f;  // the "real" meter runs 8% off the configured K
  float true_ppl = 0;
  float true_ppl_port[4] = {0, 0, 0, 0};  // fixed per port: set on its first pour
  float pulse_acc = 0;
  float poured_kg[4] = {0, 0, 0, 0};
  // Velxio canvas flow meter: its pulses-per-litre setting. Pulses it sends
  // take that volume off the keg's simulated weight. 0 = off (real hardware).
  float canvas_ppl = 0;
};

}  // namespace kw
