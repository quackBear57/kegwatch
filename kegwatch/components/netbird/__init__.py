"""NetBird peer for ESPHome (ESP32, ESP-IDF), on top of netbird-lite.

netbird-lite (github.com/insight-it-gmbh/netbird-esp32, Apache-2.0) is a C
client: management + signal over gRPC, WireGuard over the NetBird TLS relay,
inbound firewall from the NetBird policies. This component builds the vendored copy
(kegwatch/idf/netbird_lite), starts it once WiFi is up and reports its state.

Relay only (no direct UDP), IPv4 only, setup-key login only, at most
max_peers remote peers, single-port policy rules only. See its README.
"""

from pathlib import Path

import esphome.codegen as cg
from esphome.components import binary_sensor, esp32, socket, text_sensor
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    CONF_IP_ADDRESS,
    CONF_STATUS,
    DEVICE_CLASS_CONNECTIVITY,
    ENTITY_CATEGORY_DIAGNOSTIC,
)
from esphome.core import CORE

DEPENDENCIES = ["wifi", "esp32"]
AUTO_LOAD = ["text_sensor", "binary_sensor", "socket"]

# netbird-lite 0.3.0, vendored in kegwatch/idf/netbird_lite with one build
# fix (see KEGWATCH.md there): its randombytes() clashes with libsodium's.
NETBIRD_LITE = "netbird_lite"
NETBIRD_LITE_DIR = Path(__file__).resolve().parent.parent.parent / "idf" / "netbird_lite"

CONF_MANAGEMENT_URL = "management_url"
CONF_SETUP_KEY = "setup_key"
CONF_HOSTNAME = "hostname"
CONF_MAX_PEERS = "max_peers"
CONF_CONNECTED = "connected"

netbird_ns = cg.esphome_ns.namespace("netbird")
NetbirdComponent = netbird_ns.class_("NetbirdComponent", cg.Component)

CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(NetbirdComponent),
            cv.Required(CONF_MANAGEMENT_URL): cv.url,
            # Only sent until the server has accepted the device key once.
            cv.Optional(CONF_SETUP_KEY): cv.string_strict,
            cv.Optional(CONF_HOSTNAME): cv.string_strict,
            cv.Optional(CONF_MAX_PEERS, default=4): cv.int_range(min=1, max=8),
            cv.Optional(CONF_IP_ADDRESS): text_sensor.text_sensor_schema(
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC, icon="mdi:ip-network"
            ),
            cv.Optional(CONF_STATUS): text_sensor.text_sensor_schema(
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC, icon="mdi:vpn"
            ),
            cv.Optional(CONF_CONNECTED): binary_sensor.binary_sensor_schema(
                device_class=DEVICE_CLASS_CONNECTIVITY,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            ),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    cv.only_with_framework(cv.Framework.ESP_IDF),
    # management, signal and relay: one TLS connection each
    socket.consume_sockets(3, "netbird"),
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_management_url(config[CONF_MANAGEMENT_URL]))
    if CONF_SETUP_KEY in config:
        cg.add(var.set_setup_key(config[CONF_SETUP_KEY]))
    cg.add(var.set_hostname(config.get(CONF_HOSTNAME, CORE.name)))

    if CONF_IP_ADDRESS in config:
        sens = await text_sensor.new_text_sensor(config[CONF_IP_ADDRESS])
        cg.add(var.set_ip_sensor(sens))
    if CONF_STATUS in config:
        sens = await text_sensor.new_text_sensor(config[CONF_STATUS])
        cg.add(var.set_status_sensor(sens))
    if CONF_CONNECTED in config:
        sens = await binary_sensor.new_binary_sensor(config[CONF_CONNECTED])
        cg.add(var.set_connected_sensor(sens))

    esp32.add_idf_component(name=NETBIRD_LITE, path=str(NETBIRD_LITE_DIR))
    # TLS client through esp-tls (ESPHome strips it unless asked), ECDHE, and
    # the common-CA bundle to verify the management/relay certificates.
    esp32.request_tls()
    esp32.require_mbedtls_ecp()
    esp32.require_certificate_bundle()

    esp32.add_idf_sdkconfig_option("CONFIG_NBL_MAX_PEERS", config[CONF_MAX_PEERS])
    # ESPHome's sntp time sets the system clock; netbird-lite waits for it.
    esp32.add_idf_sdkconfig_option("CONFIG_NBL_SNTP", False)
    # netbird-lite's measured tuning: a 16-segment TCP window over the relay
    # round trip (55 -> 150 kB/s), TLS record buffers only while in use.
    esp32.add_idf_sdkconfig_option("CONFIG_LWIP_TCP_SND_BUF_DEFAULT", 23040)
    esp32.add_idf_sdkconfig_option("CONFIG_LWIP_TCP_WND_DEFAULT", 23040)
    esp32.add_idf_sdkconfig_option("CONFIG_LWIP_TCP_RECVMBOX_SIZE", 16)
    esp32.add_idf_sdkconfig_option("CONFIG_MBEDTLS_DYNAMIC_BUFFER", True)
    esp32.add_idf_sdkconfig_option("CONFIG_MBEDTLS_DYNAMIC_FREE_CONFIG_DATA", True)
    cg.add_define("USE_NETBIRD")
