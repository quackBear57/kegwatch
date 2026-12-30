#pragma once

#include <string>

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/component.h"

namespace esphome {
namespace netbird {

class NetbirdComponent : public Component {
 public:
  void set_management_url(const std::string &v) { this->management_url_ = v; }
  void set_setup_key(const std::string &v) { this->setup_key_ = v; }
  void set_hostname(const std::string &v) { this->hostname_ = v; }
  void set_ip_sensor(text_sensor::TextSensor *s) { this->ip_sensor_ = s; }
  void set_status_sensor(text_sensor::TextSensor *s) { this->status_sensor_ = s; }
  void set_connected_sensor(binary_sensor::BinarySensor *s) { this->connected_sensor_ = s; }

  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

 protected:
  void publish_();

  std::string management_url_;
  std::string setup_key_;
  std::string hostname_;
  text_sensor::TextSensor *ip_sensor_{nullptr};
  text_sensor::TextSensor *status_sensor_{nullptr};
  binary_sensor::BinarySensor *connected_sensor_{nullptr};

  bool started_{false};
  uint32_t last_poll_{0};
  std::string last_ip_;
  std::string last_status_;
  int last_connected_{-1};
};

}  // namespace netbird
}  // namespace esphome
