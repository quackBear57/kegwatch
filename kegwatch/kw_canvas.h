#pragma once
// Emulation only: a slow, non-blocking HX711 reader for Velxio's canvas
// "HX711" chip (packages/scale-canvas.yaml). The real firmware uses ESPHome's
// hx711 driver; this speaks the same protocol, one pin edge per step() call,
// because the canvas chip runs in the browser and sees pins only as level
// changes relayed over the network:
//   DOUT low = a conversion is ready
//   24 x (SCK high -> read DOUT -> SCK low), MSB first, two's complement
//   a 25th SCK pulse selects channel A, gain 128 for the next conversion
#include <cstdint>
#include "driver/gpio.h"

namespace kw {

class CanvasHx711 {
 public:
  CanvasHx711(int dout, int sck, uint32_t phase_ms = 30)
      : dout_((gpio_num_t) dout), sck_((gpio_num_t) sck), phase_ms_(phase_ms) {}

  // Call often (every phase_ms or faster). Returns true with *out set when a
  // full 24-bit reading has been clocked in.
  bool step(uint32_t now, int32_t *out) {
    if (!init_) {
      gpio_reset_pin(sck_);
      gpio_set_direction(sck_, GPIO_MODE_OUTPUT);
      gpio_set_level(sck_, 0);
      gpio_reset_pin(dout_);
      gpio_set_direction(dout_, GPIO_MODE_INPUT);
      gpio_set_pull_mode(dout_, GPIO_PULLUP_ONLY);   // no chip = reads high = never ready
      init_ = true;
      t_ = now;
    }
    if (now - t_ < phase_ms_) return false;
    t_ = now;
    switch (st_) {
      case IDLE:
        if (gpio_get_level(dout_) == 0) {          // ready
          bits_ = 0;
          word_ = 0;
          gpio_set_level(sck_, 1);
          st_ = HIGH;
        }
        return false;
      case HIGH:                                   // the chip put the bit on DOUT at our rising edge
        if (bits_ < 24) word_ = (word_ << 1) | (gpio_get_level(dout_) ? 1u : 0u);
        gpio_set_level(sck_, 0);
        bits_++;
        st_ = LOW;
        return false;
      case LOW:
        if (bits_ < 25) {
          gpio_set_level(sck_, 1);
          st_ = HIGH;
          return false;
        }
        // Done. The chip raises DOUT now and lowers it again at its next
        // conversion (100 ms); that blip may never reach us as a level, so
        // just rest a few phases before looking for "ready" again.
        st_ = COOLDOWN;
        cool_ = 4;
        if (word_ == 0xFFFFFFu || word_ == 0) return false;   // clocked a chip that wasn't ready
        if (word_ & 0x800000u) word_ |= 0xFF000000u;           // sign-extend 24 -> 32 bits
        *out = (int32_t) word_;
        return true;
      case COOLDOWN:
        if (--cool_ <= 0) st_ = IDLE;
        return false;
    }
    return false;
  }

 private:
  enum State { IDLE, HIGH, LOW, COOLDOWN };
  gpio_num_t dout_, sck_;
  uint32_t phase_ms_;
  bool init_ = false;
  State st_ = IDLE;
  uint32_t t_ = 0;
  int bits_ = 0;
  int cool_ = 0;
  uint32_t word_ = 0;
};

}  // namespace kw
