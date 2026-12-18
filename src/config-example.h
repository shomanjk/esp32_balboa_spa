// Update as needed and copy to config.h

// Optional: override firmware repo URLs (defaults in main.h). Define before any header
// that includes main.h, or use build_flags -DFIRMWARE_REPO_OWNER=\"you\" in platformio.ini.
// #undef FIRMWARE_REPO_OWNER
// #define FIRMWARE_REPO_OWNER "myuser"
// #undef FIRMWARE_REPO_NAME
// #define FIRMWARE_REPO_NAME "esp32_balboa_spa"
// #undef FIRMWARE_REPO_DEFAULT_BRANCH
// #define FIRMWARE_REPO_DEFAULT_BRANCH "ESP32"
// Optional: branch/source tree URL for /state firmware links (defaults from owner/name/branch).
// #undef FIRMWARE_REPO_BRANCH_URL
// #define FIRMWARE_REPO_BRANCH_URL "https://github.com/myuser/esp32_balboa_spa/tree/ESP32"
// Optional: sponsor button on /state points at GitHub login (defaults to FIRMWARE_REPO_OWNER).
// #undef FIRMWARE_SPONSOR_BUTTON_SRC
// #define FIRMWARE_SPONSOR_BUTTON_SRC "https://github.com/sponsors/myuser/button"

#define WIFI_SSID "xxxxxx"
#define WIFI_PASSWORD "xxxxxx"
// Replace both before any USB/OTA upload. PlatformIO refuses placeholder credentials on
// `pio run … -t upload` (see scripts/check_wifi_config_for_upload.py). Compile-only is fine.
// Optional: lock STA to one mesh AP (BSSID). Omit for strongest-AP selection on connect/reconnect.
// First remote OTA of the mesh STA build should leave this undefined until /api/wifi confirms the desired AP.
// #define WIFI_BSSID "aa:bb:cc:dd:ee:ff"
// Optional reconnect knobs (defaults in lib/wifiModule/wifiModule.h):
// #define WIFI_RECONNECT_INITIAL_MS 5000UL
// #define WIFI_RECONNECT_MAX_MS 60000UL
// #define WIFI_CONNECT_ATTEMPT_TIMEOUT_MS 15000UL
// Legacy WIFI_CONNECT_TIMEOUT (if set without WIFI_CONNECT_ATTEMPT_TIMEOUT_MS) maps to the async attempt timeout.

#define MQTT_SERVER "mqtt.local"
#define MQTT_PORT 1883

#define BROKER_LOGIN ""
#define BROKER_PASS ""

// Home Assistant MQTT Discovery (defaults also in mqttModule.h if omitted here)
// #define MQTT_HA_DISCOVERY 0   /* set to 0 to skip publishing homeassistant/.../config */
// #define MQTT_DISCOVERY_PREFIX "homeassistant"  /* broker discovery prefix */
// #define MQTT_HA_TEMP_UNIT "\xC2\xB0" "C"      /* °C — discovery uses static unit; match your tub */

// OTA controls
// Keep false for trusted-LAN setups; set true + password before broader exposure.
#define ENABLE_OTA_AUTH false
#define OTA_PASSWORD "change-me-before-enabling-auth"
// OTA transport timeout in milliseconds (applies to ArduinoOTA session)
#define OTA_TIMEOUT_MS 15000
// If Wi-Fi remains offline for this long, firmware self-restarts to recover.
// #define WIFI_OFFLINE_RESTART_TIMEOUT_MS (10UL * 60UL * 1000UL)
// Optional guard to avoid reboot churn during early boot.
// #define WIFI_OFFLINE_RESTART_MIN_UPTIME_MS (2UL * 60UL * 1000UL)
// HTTP liveness: periodic loopback GET /api/version; restart after consecutive probe
// failures (recovers connected-but-unreachable web stack without rebooting idle gateways).
// Omitted → on.
// #define HTTP_LIVENESS_WATCHDOG 0
// #define HTTP_LIVENESS_PROBE_INTERVAL_MS (2UL * 60UL * 1000UL)
// #define HTTP_LIVENESS_PROBE_TIMEOUT_MS 5000UL
// #define HTTP_LIVENESS_PROBE_FAIL_MAX 3
// #define HTTP_LIVENESS_MIN_UPTIME_MS (3UL * 60UL * 1000UL)

#define GMT_OFFSET -14400
#define DAYLIGHT_OFFSET 0
// Optional: POSIX TZ rule with automatic daylight saving time. When defined, it replaces
// GMT_OFFSET / DAYLIGHT_OFFSET (those give a fixed offset all year, so the clock is an hour off
// for half of it). Examples:
//   US Eastern:               #define TIMEZONE_POSIX "EST5EDT,M3.2.0,M11.1.0"
//   Sweden / Central Europe:  #define TIMEZONE_POSIX "CET-1CEST,M3.5.0,M10.5.0/3"

// After Wi-Fi/NTP is up, sync spa panel clock once per boot when drift exceeds threshold (Balboa 0x21).
// Requires correct GMT_OFFSET / DAYLIGHT_OFFSET above. Set to 0 to disable. Omitted in older config.h → off.
#define AUTO_SYNC_PANEL_CLOCK 1
// #define AUTO_SYNC_PANEL_CLOCK_THRESHOLD_MIN 2

// Present a Balboa-OUI Wi-Fi MAC (00:15:27 + last three bytes of the factory MAC) so Home Assistant's
// built-in Balboa integration DHCP-discovers the gateway. The router sees a new MAC: DHCP reservations
// and MAC filters keyed to the old one stop matching. Gateway name and MQTT ids are unchanged.
// If you add Home Assistant's Balboa integration, consider #define MQTT_HA_DISCOVERY 0 (above) to
// avoid duplicate spa entities; MQTT topics and cmd/ commands keep working either way.
// Set to 0 to disable. Omitted in older config.h → off.
#define BALBOA_OUI_MAC 1

// Used by LOCAL_CLIENT — UART2 pins for TTL side of RS485 transceiver (see README).
//
// Pin ownership:
//   - M5AtomLite-tub / M5AtomLite-tub-ota: env sets TX485_Rx=22, TX485_Tx=19, AUTO_TX — omit overrides here.
//   - M5AtomS3Lite-tub (AtomS3 Lite, not AtomS3): env sets TX485_Rx=5, TX485_Tx=6, AUTO_TX — omit overrides here.
//   - Generic envs (ESP32usb, ESP32ota, ESP32prodOta, …): set pins / AUTO_TX in this file (defaults below).
// Migration: if your private config.h still #define's TX485_* / AUTO_TX unconditionally, M5 envs will
// redefinition-warn/error until you wrap them in #ifndef (as below) or remove those lines.

#ifndef AUTO_TX
#define AUTO_TX true
#endif

// Default (generic ESP32 dev board wiring, e.g. GPIO16/17) when the env does not -D the pins:
#ifndef TX485_Rx
#define TX485_Rx 16
#endif
#ifndef TX485_Tx
#define TX485_Tx 17
#endif

// RS485 UART (default ESP32: Serial2). Override in config.h if you use a different port.
#ifndef RS485_SERIAL_PORT
#define RS485_SERIAL_PORT Serial2
#endif

// ---------------------------------------------------------------------------
// Known M5 stacks (pins from PlatformIO env — do not redefine above)
// ---------------------------------------------------------------------------
// M5 Atom Lite + Atomic RS485 Base (M5AtomLite-tub / -ota): RX=22, TX=19
//   https://docs.m5stack.com/en/atom/Atomic%20RS485%20Base
// M5 AtomS3 Lite + Atomic RS485 Base (M5AtomS3Lite-tub): RX=5, TX=6
//   Not the screen AtomS3 / AtomS3R — https://docs.m5stack.com/en/core/AtomS3%20Lite
//   wiki: Hardware-targets
//
// ---------------------------------------------------------------------------
// Alternate Atom Lite RS485 at 32/26 (Tail485 tail stack or Unit RS485 Grove)
// ---------------------------------------------------------------------------
// Use with M5AtomLite-tub / -ota on Atom Lite hardware (recommended — correct
// m5stack-atom board, USB upload, status LED, pin guard). Env defaults 22/19
// for Atomic base; this #undef block OVERRIDES env -D pins to 32/26.
// (#ifndef-only lines above do NOT override the env.)
//
// M5 Atom Lite MCU is ESP32-PICO-D4 ("ESP32 Pico" in community posts).
//
// Tail485 (tail stack — NOT Grove): https://docs.m5stack.com/en/atom/tail485
//   Atom G26=TX, G32=RX → TX485_Tx=26, TX485_Rx=32
//
// Unit RS485 (Grove): https://docs.m5stack.com/en/unit/rs485
//   Black=GND, Red=5V, Yellow=G26, White=G32
//   ESP TX (G26) -> module RX; ESP RX (G32) -> module TX (swap if no frames)
//
// AUTO_TX true. Manual DE/RE from an ESP32 GPIO is NOT supported (no
// RS485_DIR_PIN). Tail485 handles direction on-module; only TX/RX reach the Atom.
// Generic ESP32usb / ESP32ota: esp32dev tub-side boards, not Atom Lite — see wiki Hardware-targets.
//
// Uncomment below for Tail485 / Unit RS485 on Atom Lite:
// #undef TX485_Rx
// #undef TX485_Tx
// #undef AUTO_TX
// #define TX485_Rx 32
// #define TX485_Tx 26
// #define AUTO_TX true
