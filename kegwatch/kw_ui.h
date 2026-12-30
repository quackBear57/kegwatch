// kegwatch shared state, screen drawing and pour-record delivery.
// Included into the ESPHome build (esphome: includes:), so ESPHome types are
// available here. The pour logic itself lives in kw_engine.h.
#pragma once

#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <string>

#include "kw_engine.h"

namespace kw {

constexpr int NKEGS = 4;
constexpr int NPAGES = 6;  // 0 overview, 1..4 keg detail, 5 status
constexpr int NMENU = 6;

inline Keg kegs[NKEGS];
inline Sim sim;
inline uint32_t last_raw_ms[NKEGS] = {0, 0, 0, 0};

inline bool connected(int n) {
  uint32_t t = last_raw_ms[n - 1];
  return t != 0 && millis() - t < 5000;
}

struct KegView {
  bool connected = false;
  bool pouring = false;
  bool flow_meter = true;
  std::string name;
  float pct = NAN, left_l = NAN, pints = NAN;
  float last_ml = 0, pour_l = 0, flow_lpm = 0;
  uint32_t today = 0;
};

struct Ui {
  KegView keg[NKEGS];
  int page = 0;
  bool menu = false;
  int menu_item = 0;
  int menu_keg = 1;
  float cabinet_c = NAN;
  bool door_open = false;
  uint32_t door_open_since = 0;
  bool door_alarm = false;
  bool silenced = false;     // door-alarm screen dismissed until the door closes
  bool cleaning = false;
  bool lights_on = false;
  bool wifi = false;
  std::string ip;
  float cal_kg = 10;
  uint32_t last_activity_ms = 0;
  bool asleep = false;
  char toast[32] = {0};      // fixed buffer: no heap or std::string temporaries
  uint32_t toast_until = 0;
  uint32_t day_key = 0;
};
inline Ui ui;

inline void toast(const char *msg, uint32_t now, uint32_t ms = 2500) {
  snprintf(ui.toast, sizeof ui.toast, "%s", msg);
  ui.toast_until = now + ms;
}

inline const char *menu_label(int i, char *buf, size_t len) {
  const KegView &k = ui.keg[ui.menu_keg - 1];
  switch (i) {
    case 0: return "Tare empty scale";
    case 1: return "New keg";
    case 2: snprintf(buf, len, "Calibrate %.1f kg", ui.cal_kg); return buf;
    case 3: snprintf(buf, len, "Cleaning: %s", ui.cleaning ? "ON" : "off"); return buf;
    case 4: snprintf(buf, len, "Flow meter: %s", k.flow_meter ? "yes" : "no"); return buf;
    default: return "Exit";
  }
}

// ---------------------------------------------------------------- drawing --
using esphome::display::Display;
using esphome::display::TextAlign;
using esphome::display::BaseFont;
static const esphome::Color ON = esphome::display::COLOR_ON;
static const esphome::Color OFF = esphome::display::COLOR_OFF;

inline void bar(Display &it, int x, int y, int w, int h, float pct) {
  it.rectangle(x, y, w, h, ON);
  if (!std::isnan(pct)) {
    int f = (int) ((w - 2) * (pct < 0 ? 0 : pct > 100 ? 100 : pct) / 100.0f);
    if (f > 0) it.filled_rectangle(x + 1, y + 1, f, h - 2, ON);
  }
}

inline void short_name(const std::string &s, char *out, size_t max_chars) {
  size_t n = s.size() < max_chars ? s.size() : max_chars;
  memcpy(out, s.data(), n);
  out[n] = 0;
}

inline void draw(Display &it, BaseFont *fs, BaseFont *fm, BaseFont *fl, uint32_t now) {
  // slow 3-position pixel shift against OLED burn-in
  const int sx = (int) ((now / 120000) % 3) - 1;
  char buf[40], nm[24];

  // ---- alarms take over the screen ----
  if (ui.door_alarm && !ui.silenced) {
    it.filled_rectangle(0, 0, 128, 64, ON);
    it.print(64, 20, fm, OFF, TextAlign::CENTER, "DOOR OPEN");
    snprintf(buf, sizeof buf, "%lus", (unsigned long) ((now - ui.door_open_since) / 1000));
    it.print(64, 44, fl, OFF, TextAlign::CENTER, buf);
    return;
  }

  // ---- menu ----
  if (ui.menu) {
    snprintf(buf, sizeof buf, "Keg %d menu", ui.menu_keg);
    it.print(sx, 0, fs, ON, TextAlign::TOP_LEFT, buf);
    it.line(0, 12, 127, 12, ON);
    int first = ui.menu_item > 3 ? ui.menu_item - 3 : 0;
    for (int r = 0; r < 4 && first + r < NMENU; r++) {
      int i = first + r, y = 14 + r * 12;
      if (i == ui.menu_item) it.filled_rectangle(0, y, 128, 12, ON);
      it.print(4, y, fs, i == ui.menu_item ? OFF : ON, TextAlign::TOP_LEFT, menu_label(i, buf, sizeof buf));
    }
    return;
  }

  // ---- live pour view ----
  for (int i = 0; i < NKEGS; i++) {
    const KegView &k = ui.keg[i];
    if (!k.pouring) continue;
    short_name(k.name, nm, 14);
    snprintf(buf, sizeof buf, "%d %s", i + 1, nm);
    it.print(sx, 0, fm, ON, TextAlign::TOP_LEFT, buf);
    snprintf(buf, sizeof buf, "%.0f ml", k.pour_l * 1000.0f);
    it.print(64, 34, fl, ON, TextAlign::CENTER, buf);
    snprintf(buf, sizeof buf, "%.1f L/min", k.flow_lpm);
    it.print(64 + sx, 63, fs, ON, TextAlign::BOTTOM_CENTER, buf);
    return;
  }

  // ---- pages ----
  if (ui.page == 0) {
    for (int i = 0; i < NKEGS; i++) {
      const KegView &k = ui.keg[i];
      int y = i * 16;
      snprintf(buf, sizeof buf, "%d", i + 1);
      it.print(sx + 1, y + 2, fs, ON, TextAlign::TOP_LEFT, buf);
      if (!k.connected) {
        it.print(sx + 12, y + 2, fs, ON, TextAlign::TOP_LEFT, "- empty -");
        continue;
      }
      short_name(k.name, nm, 10);
      it.print(sx + 12, y + 2, fs, ON, TextAlign::TOP_LEFT, nm);
      snprintf(buf, sizeof buf, "%.0f%%", std::isnan(k.pct) ? 0.0f : k.pct);
      it.print(sx + 96, y + 2, fs, ON, TextAlign::TOP_RIGHT, buf);
      bar(it, sx + 99, y + 4, 28, 9, k.pct);
    }
  } else if (ui.page >= 1 && ui.page <= NKEGS) {
    const KegView &k = ui.keg[ui.page - 1];
    short_name(k.name, nm, 16);
    snprintf(buf, sizeof buf, "%d %s", ui.page, k.connected ? nm : "(empty port)");
    it.print(sx, 0, fs, ON, TextAlign::TOP_LEFT, buf);
    it.line(0, 12, 127, 12, ON);
    if (k.connected) {
      snprintf(buf, sizeof buf, "%.0f%%", std::isnan(k.pct) ? 0.0f : k.pct);
      it.print(sx, 15, fl, ON, TextAlign::TOP_LEFT, buf);
      snprintf(buf, sizeof buf, "%.1f L", std::isnan(k.left_l) ? 0.0f : k.left_l);
      it.print(127 + sx, 15, fs, ON, TextAlign::TOP_RIGHT, buf);
      snprintf(buf, sizeof buf, "%.0f glasses", std::isnan(k.pints) ? 0.0f : k.pints);
      it.print(127 + sx, 28, fs, ON, TextAlign::TOP_RIGHT, buf);
      snprintf(buf, sizeof buf, "last %.0fml  today %lu", k.last_ml, (unsigned long) k.today);
      it.print(sx, 52, fs, ON, TextAlign::TOP_LEFT, buf);
    } else {
      it.print(64, 34, fs, ON, TextAlign::CENTER, "plug a scale into");
      snprintf(buf, sizeof buf, "port K%d", ui.page);
      it.print(64, 48, fs, ON, TextAlign::CENTER, buf);
    }
  } else {
    it.print(sx, 0, fs, ON, TextAlign::TOP_LEFT, "Status");
    it.line(0, 12, 127, 12, ON);
    if (std::isnan(ui.cabinet_c)) snprintf(buf, sizeof buf, "Cabinet  --.- C");
    else snprintf(buf, sizeof buf, "Cabinet  %.1f C", ui.cabinet_c);
    it.print(sx, 14, fs, ON, TextAlign::TOP_LEFT, buf);
    snprintf(buf, sizeof buf, "Door %s  Lights %s", ui.door_open ? "OPEN" : "shut", ui.lights_on ? "on" : "off");
    it.print(sx, 26, fs, ON, TextAlign::TOP_LEFT, buf);
    if (ui.cleaning) it.print(sx, 38, fs, ON, TextAlign::TOP_LEFT, "CLEANING mode");
    snprintf(buf, sizeof buf, "WiFi %s", ui.wifi ? ui.ip.c_str() : "offline");
    it.print(sx, 50, fs, ON, TextAlign::TOP_LEFT, buf);
  }

  if (now < ui.toast_until) {
    it.filled_rectangle(0, 50, 128, 14, ON);
    it.print(64, 57, fs, OFF, TextAlign::CENTER, ui.toast);
  }
}

// ------------------------------------------------------- pour delivery --
struct OutRecord {
  PourRecord r;
  uint32_t pour_id = 0;
  uint32_t keg_id = 0;
  std::string beer;
  int64_t epoch = 0;  // 0 = wall time unknown when the pour happened
};
inline std::deque<OutRecord> outbox;  // RAM only; survives WiFi/HA outages, not reboots

inline uint32_t queued_n[4] = {0, 0, 0, 0};   // records queued per port since boot
inline void queue_record(const PourRecord &r, uint32_t pour_id, uint32_t keg_id, const std::string &beer,
                         int64_t now_epoch) {
  OutRecord o;
  o.r = r;
  o.pour_id = pour_id;
  if (r.port >= 1 && r.port <= 4) queued_n[r.port - 1]++;
  o.keg_id = keg_id;
  o.beer = beer;
  if (now_epoch > 1600000000) o.epoch = now_epoch - (int64_t) ((millis() - r.start_ms) / 1000);
  if (outbox.size() >= 200) outbox.pop_front();
  outbox.push_back(o);
}

inline std::string iso8601(int64_t epoch) {
  if (epoch <= 0) return "";
  time_t t = (time_t) epoch;
  struct tm tm;
  gmtime_r(&t, &tm);
  char b[24];
  strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%SZ", &tm);
  return b;
}

inline std::string flags_str(uint8_t f) {
  std::string s;
  auto add = [&](const char *x) {
    if (!s.empty()) s += ",";
    s += x;
  };
  if (f & FLAG_KICKED) add("kicked");
  if (f & FLAG_CLEANING) add("cleaning");
  if (f & FLAG_UNCONFIRMED) add("unconfirmed");
  if (f & FLAG_WEIGHT_ONLY) add("weight_only");
  return s;
}

inline std::string json_escape(const std::string &in) {
  std::string o;
  for (char c : in) {
    if (c == '"' || c == '\\') o += '\\';
    if ((unsigned char) c >= 0x20) o += c;
  }
  return o;
}

inline std::string to_json(const OutRecord &o, const std::string &device) {
  char b[512];
  auto nn = [](float v) { return std::isnan(v) ? -1.0f : v * 1000.0f; };
  snprintf(b, sizeof b,
           "{\"device\":\"%s\",\"port\":%u,\"pour_id\":%lu,\"keg_id\":%lu,\"beer\":\"%s\","
           "\"started_at\":\"%s\",\"duration_ms\":%lu,\"volume_ml\":%.0f,\"volume_ml_flow\":%.0f,"
           "\"volume_ml_weight\":%.0f,\"peak_lpm\":%.2f,\"k_factor\":%.1f,\"flags\":\"%s\"}",
           device.c_str(), o.r.port, (unsigned long) o.pour_id, (unsigned long) o.keg_id,
           json_escape(o.beer).c_str(), iso8601(o.epoch).c_str(), (unsigned long) o.r.duration_ms,
           o.r.volume_l * 1000.0f, nn(o.r.volume_flow_l), nn(o.r.volume_weight_l), o.r.peak_lpm, o.r.k_used,
           flags_str(o.r.flags).c_str());
  return b;
}

// ---- sim self-test hooks (kegwatch/packages/selftest.yaml); unused on hardware ----
inline bool test_link = false;
inline int test_fail = 0, test_pass = 0;
inline std::string test_failed;         // names of failed checks, for the summary line
inline void test_check(bool ok, const char *what) {
  if (ok) { ESP_LOGI("selftest", "PASS  %s", what); test_pass++; }
  else {
    ESP_LOGE("selftest", "FAIL  %s", what);
    test_fail++;
    if (!test_failed.empty()) test_failed += " | ";
    test_failed += what;
  }
}          // pretend a delivery link is up
inline uint32_t test_delivered_n = 0;
inline uint32_t test_last_pour_id[4] = {0, 0, 0, 0};
inline bool test_dup = false;           // a pour id delivered twice / out of order
inline void test_delivered(const OutRecord &o) {
  int i = o.r.port - 1;
  if (i >= 0 && i < 4) {
    if (o.pour_id <= test_last_pour_id[i]) test_dup = true;
    test_last_pour_id[i] = o.pour_id;
  }
  test_delivered_n++;
  ESP_LOGI("selftest", "delivered K%d pour #%lu %.0f ml", o.r.port, (unsigned long) o.pour_id, o.r.volume_l * 1000.0f);
}

inline bool api_up() {
#ifdef USE_API
  return esphome::api::global_api_server != nullptr && esphome::api::global_api_server->is_connected();
#else
  return false;
#endif
}

inline bool mqtt_up() {
#ifdef USE_MQTT
  return esphome::mqtt::global_mqtt_client != nullptr && esphome::mqtt::global_mqtt_client->is_connected();
#else
  return false;
#endif
}

inline bool mqtt_publish(const std::string &topic, const std::string &payload) {
#ifdef USE_MQTT
  if (!mqtt_up()) return false;
  return esphome::mqtt::global_mqtt_client->publish(topic, payload, 1, false);
#else
  return false;
#endif
}

}  // namespace kw
