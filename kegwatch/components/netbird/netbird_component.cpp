#include "netbird_component.h"

#include <cstdio>

#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "netbird_lite.h"

namespace esphome {
namespace netbird {

static const char *const TAG = "netbird";
static const uint32_t POLL_MS = 2000;

static const char *state_str(nbl_state_t s) {
  switch (s) {
    case NBL_IDLE: return "idle";
    case NBL_WAIT_TIME: return "waiting for time";
    case NBL_CONNECTING: return "connecting";
    case NBL_LOGIN: return "logging in";
    case NBL_SYNCED: return "synced";
    case NBL_RETRY_WAIT: return "retrying";
    case NBL_FATAL: return "error";
  }
  return "unknown";
}

void NetbirdComponent::setup() { this->publish_(); }

void NetbirdComponent::loop() {
  if (!this->started_) {
    // netbird-lite needs a working IP link before nbl_start(); it then keeps
    // reconnecting on its own across WiFi drops.
    if (wifi::global_wifi_component == nullptr || !wifi::global_wifi_component->is_connected())
      return;
    nbl_config_t cfg = {};
    cfg.management_url = this->management_url_.c_str();
    cfg.setup_key = this->setup_key_.empty() ? nullptr : this->setup_key_.c_str();
    cfg.hostname = this->hostname_.empty() ? nullptr : this->hostname_.c_str();
    esp_err_t err = nbl_start(&cfg);
    if (err != ESP_OK) {
      ESP_LOGE(TAG, "nbl_start failed: %s", esp_err_to_name(err));
      this->status_set_error();
      this->mark_failed();
      return;
    }
    ESP_LOGI(TAG, "Started (netbird-lite " NETBIRD_LITE_VERSION ") -> %s", this->management_url_.c_str());
    this->started_ = true;
  }
  const uint32_t now = millis();
  if (now - this->last_poll_ < POLL_MS)
    return;
  this->last_poll_ = now;
  this->publish_();
}

void NetbirdComponent::publish_() {
  nbl_status_t st;
  nbl_get_status(&st);
  const bool connected = st.state == NBL_SYNCED && st.relay_up && st.ip[0] != '\0';

  std::string ip = st.ip;
  auto slash = ip.find('/');
  if (slash != std::string::npos)
    ip.resize(slash);

  char buf[160];
  if (st.state == NBL_FATAL || (st.state == NBL_RETRY_WAIT && st.last_error[0] != '\0')) {
    snprintf(buf, sizeof(buf), "%s: %s", state_str(st.state), st.last_error);
  } else if (st.state == NBL_SYNCED) {
    snprintf(buf, sizeof(buf), "synced, relay %s, peers %d/%d", st.relay_up ? "up" : "down", st.peers_up,
             st.peers);
  } else {
    snprintf(buf, sizeof(buf), "%s", state_str(st.state));
  }
  std::string status = buf;

  if (status != this->last_status_) {
    ESP_LOGI(TAG, "%s", status.c_str());
    this->last_status_ = status;
    if (this->status_sensor_ != nullptr)
      this->status_sensor_->publish_state(status);
  }
  if (ip != this->last_ip_) {
    if (!ip.empty())
      ESP_LOGI(TAG, "NetBird address %s", st.ip);
    this->last_ip_ = ip;
    if (this->ip_sensor_ != nullptr)
      this->ip_sensor_->publish_state(ip);
  }
  if ((int) connected != this->last_connected_) {
    this->last_connected_ = connected;
    if (this->connected_sensor_ != nullptr)
      this->connected_sensor_->publish_state(connected);
  }
  if (st.state == NBL_FATAL)
    this->status_set_warning();
  else
    this->status_clear_warning();
}

void NetbirdComponent::dump_config() {
  nbl_status_t st;
  nbl_get_status(&st);
  ESP_LOGCONFIG(TAG,
                "NetBird (netbird-lite " NETBIRD_LITE_VERSION "):\n"
                "  Management: %s\n"
                "  Hostname: %s\n"
                "  Setup key: %s\n"
                "  Public key: %s",
                this->management_url_.c_str(), this->hostname_.c_str(),
                this->setup_key_.empty() ? "none" : "set", st.pubkey[0] ? st.pubkey : "(not yet)");
}

}  // namespace netbird
}  // namespace esphome
