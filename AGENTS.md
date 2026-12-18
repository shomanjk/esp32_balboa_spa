# Agent / maintainer context

This file helps AI coding agents and humans work on **`esp32_balboa_spa`** without rediscovering project facts. Update it when architecture, hardware targets, or workflows change.

## Project

- **Purpose:** ESP32 firmware to talk **Balboa** spa controllers: read status (temperature, pumps, etc.) and **send v1 commands** over RS485 via the shared [`spaCommandDispatcher.cpp`](lib/spaMessage/spaCommandDispatcher.cpp) from the **firmware web portal** (`/devices/sci`, interactive **`/status`**, **`/config`**) and **MQTT** (`Spa/<gateway>/cmd/#` → `cmd/result`). See README [MQTT command topics](README.md#mqtt-command-topics-v1).
- **Maintained fork:** Ongoing work lives in this repo; upstream ESP8266-era projects are archival. See [FORK.md](FORK.md) and [README.md](README.md) (“About this fork” + self-contained sections; **collapsed** verbatim snapshot of [NorthernMan54/esp32_balboa_spa](https://github.com/NorthernMan54/esp32_balboa_spa) `ESP32` README at the bottom for lineage).
- **Protocol reference:** [ccutrer/balboa_worldwide_app `doc/protocol.md`](https://github.com/ccutrer/balboa_worldwide_app/blob/master/doc/protocol.md) (linked from README).

## Hardware targets

| Target | PlatformIO env | Notes |
|--------|----------------|--------|
| Generic ESP32 dev board (tub-side RS485) | **`ESP32usb`** (USB), **`ESP32prodOta`**, **`ESP32ota`** (OTA), etc. | UART pins / **`AUTO_TX`** in `config.h` (`#ifndef` defaults RX **16**, TX **17** in [`config-example.h`](src/config-example.h)). **`ESP32serial`** is **`REMOTE_CLIENT`** only — not tub RS485. |
| **M5 Atom Lite + Atomic RS485 Base** | **`M5AtomLite-tub`**, **`M5AtomLite-tub-ota`** | `board = m5stack-atom` (**ESP32-PICO-D4**). Env defaults **RX 22** / **TX 19** / **`AUTO_TX`** — omit pin overrides for Atomic base. **Tail485** / **Unit RS485** at **32/26**: same env + **`#undef` block** in `config.h`. Manual DE/RE GPIO / **`RS485_DIR_PIN`** not supported. Wiki: [alternate RS485 (32/26)](https://github.com/shomanjk/esp32_balboa_spa/wiki/Hardware-targets#atom-lite--alternate-rs485-3226-pins). |
| **M5 AtomS3 Lite** + Atomic RS485 Base (not AtomS3) | **`M5AtomS3Lite-tub`**, **`M5AtomS3Lite-tub-ota`** | `board = esp32-s3-devkitc-1`, USB CDC. Env pins **RX 5** / **TX 6** / **`AUTO_TX`**. **`M5_STATUS_LED`**: FastLED WS2812 on GPIO **35** (same green/red/blue/yellow meaning as Atom Lite). Prefer `-ota` after first USB flash if CDC upload fails — [wiki · Hardware targets](https://github.com/shomanjk/esp32_balboa_spa/wiki/Hardware-targets). |
| LilyGo T5 ePaper (remote display) | `ESP32-epd47` | `REMOTE_CLIENT` + `spaEpaper`; separate use case from tub RS485. |

**Tub-side path:** `LOCAL_CLIENT` → RS485 at **115200 8N1** on `Serial2` ([`lib/localRS485Communication/rs485.cpp`](lib/localRS485Communication/rs485.cpp)).

## Configuration (required before a useful build)

- **`src/config.h`** is **gitignored** (see `.gitignore`). Copy from [`src/config-example.h`](src/config-example.h) and set Wi‑Fi / MQTT. **`TX485_Rx` / `TX485_Tx` / `AUTO_TX`:** set in `config.h` for **generic** envs; **M5\*‑tub** envs supply them via `platformio.ini` `build_flags` (use `#ifndef` guards — see example). Optional: **`TIMEZONE_POSIX`** (POSIX TZ rule, e.g. `"EST5EDT,M3.2.0,M11.1.0"`; replaces fixed **`GMT_OFFSET`** / **`DAYLIGHT_OFFSET`** so daylight saving time switches automatically — [`wifiModule.cpp`](lib/wifiModule/wifiModule.cpp)). Optional: **`AUTO_SYNC_PANEL_CLOCK`** (panel time from NTP once per boot when drift exceeds threshold; example defaults **on**, omitted in older configs → **off** — see [`spaCommandDispatcher.h`](lib/spaMessage/spaCommandDispatcher.h)). Optional MQTT overrides: **`MQTT_HA_DISCOVERY`**, **`MQTT_DISCOVERY_PREFIX`**, **`MQTT_HA_TEMP_UNIT`** (see [`lib/mqttModule/mqttModule.h`](lib/mqttModule/mqttModule.h) defaults). Optional **HTTP liveness watchdog:** **`HTTP_LIVENESS_WATCHDOG`**, **`HTTP_LIVENESS_PROBE_INTERVAL_MS`**, **`HTTP_LIVENESS_PROBE_TIMEOUT_MS`**, **`HTTP_LIVENESS_PROBE_FAIL_MAX`**, **`HTTP_LIVENESS_MIN_UPTIME_MS`** (loopback **GET `/api/version`**; restart after consecutive failures — omitted → on with defaults in example).
- **`VERSION`** string for serial logs: [`src/main.h`](src/main.h) (`#define VERSION`).

## Licensing

- **Firmware** (this repo’s `src/`, `lib/` except vendored carve-outs, build tooling, docs): [PolyForm Noncommercial 1.0.0](LICENSE-firmware). Commercial use requires separate permission.
- **Web UI** (`balboa-spa/` submodule): Apache-2.0 (`balboa-spa/LICENSE`).
- **Overview:** [`LICENSE`](LICENSE) · [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

## Build system

- **PlatformIO** ([`platformio.ini`](platformio.ini)). Web UI assets: `data_dir = balboa-spa/dist`, LittleFS, partition **`spa_module.csv`** (root).
- **Default env:** `default_envs = ESP32ota` (often **not** tub-side; check flags in each `[env:…]`).
- **Web SPA source:** `balboa-spa` is a tracked **git submodule** pinned in this repo, with fork origin `https://github.com/shomanjk/balboa-spa.git` and upstream `https://github.com/jozefnad/balboa-spa.git`.
- **First clone/setup:** run `git submodule update --init --recursive` before `uploadfs` builds.

### Compile-time flags (see README “Compiler Definitions”)

| Flag | Role |
|------|------|
| **`LOCAL_CLIENT`** | RS485 to spa controller (tub-side). |
| **`LOCAL_CONNECT`** | UDP discovery (port 30303) for Balboa-style discovery. |
| **`BRIDGE`** | TCP server on **4257**; pairs with Homebridge [homebridge-plugin-bwaspa](https://github.com/vincedarley/homebridge-plugin-bwaspa). |
| **`REMOTE_CLIENT`** | TCP **client** to port 4257 (remote/kitchen device), not tub RS485. |
| **`TELNET_LOG`** | Optional. **TelnetStream** on TCP **23** when defined; **`Log`** remains Serial + web ring ([`lib/wifiModule/wifiModule.cpp`](lib/wifiModule/wifiModule.cpp)). Default [`platformio.ini`](platformio.ini) tub/OTA envs **omit** this flag. |
| **`spaEpaper`** | ePaper UI (ESP32-S3 T5 env). |

**Tub-side typical:** `LOCAL_CLIENT` + `LOCAL_CONNECT` + `BRIDGE` (optional **`TELNET_LOG`** for the Telnet listener). **`M5AtomLite-tub`** sets the first three; **`TELNET_LOG`** is off unless you add it to your env.

## Architecture (where to change what)

| Area | Location | Notes |
|------|----------|--------|
| RS485 framing, CTS, CRC, spa **ID** (`0x0A`) | [`lib/localRS485Communication/rs485.cpp`](lib/localRS485Communication/rs485.cpp) | Inbound → `spaReadQueue`; outbound from `spaWriteQueue` on Clear-to-Send. **`rs485Setup()`** only initializes stats / boot-safety RTC; **`Serial2.begin` is deferred** via **`rs485EnsureUartBegun()`** until Wi‑Fi is up and **`ArduinoOTA.begin()`** has run (`wifiOtaIsStarted()`). **Safe mode** (skip UART) after Atom Lite GPIO **16/17** pin guard or repeated post-begin WDT/panic boots; clear with **`POST /api/rs485/retry`** or power-on. Health codes include **`UART_DEFERRED`** / **`RS485_SAFE_MODE`** / **`NO_CLEAR_TO_SEND`**. **Registration:** unsolicited Existing Client Response on the first *fresh* status frame (not UART backlog after a loop stall), re-sent when no Clear To Send for 5 s (backoff to 60 s; [#61](https://github.com/shomanjk/esp32_balboa_spa/issues/61)). UART RX buffer **1024** B. |
| Message parse, status, config requests | [`lib/spaMessage/spaMessage.cpp`](lib/spaMessage/spaMessage.cpp), [`lib/spaMessage/balboa.h`](lib/spaMessage/balboa.h) | `sendMessageToSpa()` enqueues to **`spaWriteQueue`** (returns **`false`** when UART deferred/safe or queue full). Config polling skips while UART not begun. |
| MQTT publish | [`lib/spaMessage/spaMqttMessage.cpp`](lib/spaMessage/spaMqttMessage.cpp) | Status/config topics under `Spa/<gateway>/…`. **`faultLog/`** publishes decoded fault code, message, and **`faultLogTime`** (fetched via settings request rotation). **`status/reminderText`** maps status byte 6 via **`reminderTypeMap`** in [`balboa.h`](lib/spaMessage/balboa.h) (e.g. Clean Filter, Check pH, **Change Water** `0x08`); unmapped non-zero codes show **Maintenance reminder**. |
| **Home Assistant MQTT Discovery** | [`lib/mqttModule/haMqttDiscovery.cpp`](lib/mqttModule/haMqttDiscovery.cpp) | After connect: **minimal** discovery (core status only). **Equipment** discovery expands after spa **config** / **information** frames (same rules as web `/status`); retracts optional discovery for slots not in the desired set (clears stale retained broker configs, not only in-RAM this boot). **`availability_topic`** = `Spa/<gateway>/node/state`. Diagnostic **`Gateway WiFi signal`** (`node/rssi`, **`enabled_by_default`: false**). See [HA MQTT Discovery](https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery). |
| MQTT subscribe / commands | [`lib/mqttModule/mqttModule.cpp`](lib/mqttModule/mqttModule.cpp) | Subscribes `Spa/<gateway>/cmd/#` and dispatches commands (`setTemp`, `setTime`, `syncTime`, `mode`, `preset`, `tempUnits`, `filter`, `filter/filter{1,2}/…`, `button/<code>`) through [`spaCommandDispatcher`](lib/spaMessage/spaCommandDispatcher.cpp); publishes command outcome JSON on `Spa/<gateway>/cmd/result`. Filter writes: JSON **`cmd/filter`** (merge from cache) and granular **`HH:MM`** sub-topics. Status telemetry includes **`filter1_running`** / **`filter2_running`**. **`nodeStateReport`** (~90s) publishes gateway diagnostics under **`node/`** (IP, uptime, heap, **`rssi`** when Wi‑Fi connected, etc.). |
| Web / SCI emulation | [`lib/spaWebServer/spaWebServer.cpp`](lib/spaWebServer/spaWebServer.cpp) | **`GET /`** serves **Spa Status** (same handler as **`/status`**); **`/state`** is the ESP State page (**Check for updates** compares gateway **`VERSION`** to latest GitHub release and **`src/main.h`** on **`FIRMWARE_REPO_DEFAULT_BRANCH`** via browser → GitHub API; links to Releases and **Source (branch)** as tagged vs tip source snapshots). **`parseBody`**: reads work; **`device_request`** dispatches **`Button`**, **`SetTemp`**, **`SystemTime`**, **`TempUnits`**, **`TimeFormat`**, and **`Filters`** (read via **`Request`/`Filters`**, write via base64 blob → **`spaSetFilterCycles`**) to [`spaCommandDispatcher`](lib/spaMessage/spaCommandDispatcher.cpp) (Balboa **`0x11`** / **`0x20`** / **`0x21`** / **`0x23`** / **`0x27`**) with accepted/rejected XML. Multi-chunk POST body handling is implemented. When no spa data exists yet, `/devices/sci` returns explicit not-ready XML (`ready=false`, `error=no_spa_data_yet`) instead of 404. **`GET /api/status/controls`** feeds live **`/status`** polling (includes **`reminderText`**, **`reminderHint`**). **`/config`** shows decoded fault-log fields when available. JSON: **`GET /api/version`**, **`GET /api/diagnostics`** (includes **`otaRunningPartition`**, **`otaPartitionState`**, **`otaBootVerified`** when rollback is enabled), **`GET /api/wifi`**, **`GET/POST /api/config/filter`**, **`GET /api/config/export`**, **`POST /api/config/import`**, **`GET /api/rs485`**, **`POST /api/rs485/retry`**. **Logs:** **`GET /logs`**, **`GET /api/logs?since=&limit=`**, **`WebSocket /api/logs/ws`**, **`GET/POST /api/logs/config`**; capture in [`lib/webLogBuffer/`](lib/webLogBuffer/) (tee on `Serial`; **recursive mutex** serializes tee assembly + ring + Serial so **`Log` from AsyncTCP** (e.g. bridge) does not race **`loop`**). The web ring skips idle Clear-to-Send lines (`[BridgeDiag]: cts … depth_before=0`, ~30/s); Serial and Telnet still receive them. **`/config`**: editable filter schedules + backup/restore toolbar ([`spaConfigExport.cpp`](lib/spaWebServer/spaConfigExport.cpp)). **Portal page gate:** only one of **`/status`**, **`/config`**, **`/state`**, **`/logs`** assembles/sends a large HTML body at a time (503 `portal page busy`; release on client disconnect). **HTTP liveness watchdog:** **`spaWebHttpLivenessTick()`** in **`spaWebServerLoop()`** — loopback **GET `/api/version`** when Wi‑Fi is up; **`ESP.restart()`** after consecutive probe failures (`HTTP liveness watchdog`; optional **`HTTP_LIVENESS_*`** in `config.h`). || TCP bridge (LAN clients) | [`lib/bridge/bridge.cpp`](lib/bridge/bridge.cpp) | Port **4257**; forwards to RS485 via [`cacheRead.cpp`](lib/spaMessage/cacheRead.cpp) / `sendMessageToSpa`. |
| Remote TCP to spa | [`lib/spaRemoteCommunication/spaCommunication.cpp`](lib/spaRemoteCommunication/spaCommunication.cpp) | Only when **`REMOTE_CLIENT`** is defined. |
| Status LED (`M5_STATUS_LED`) | [`src/led_control.cpp`](src/led_control.cpp) | Green/red Wi‑Fi; blue/yellow RS485 activity. **Fast** green/orange = RS485 safe mode; **slow** = UART up but no valid frames this boot (Wi‑Fi up only). |
| Main loop / init | [`src/main.ino`](src/main.ino) | Conditional compilation per flags above; LOCAL_CLIENT calls **`rs485EnsureUartBegun()`** after Wi‑Fi + OTA. |

**Queues:** `spaReadQueue` / `spaWriteQueue` — declared in [`lib/spaMessage/spaMessage.cpp`](lib/spaMessage/spaMessage.cpp), exposed via [`src/main.h`](src/main.h). Depth 10. Inbound frames are heap-allocated and must be `delete`d if enqueue fails. **`spaMessageLoop()`** drains up to that depth each pass (not one message); config polling still runs only when the read queue was empty.

## Known product gaps (do not assume they work)

1. **LittleFS `balboa-spa` tab** — upstream-style SPA bundle may not expose the same controls as firmware **`/status`**; treat as read-first unless verified for your build.
2. **Temperature history flash persist** — RTC 24h chart works; **`TEMP_HISTORY_FLASH_PERSIST`** defaults **off** (LittleFS `/TempHist.bin` writes paniced on field hardware). Do not re-enable without following [`docs/temp-history-littlefs-panic.md`](docs/temp-history-littlefs-panic.md).

## Active command-write scope

- **v1 shipped (web + MQTT):** **`0x11`** toggles (including temp range item **80** and heating mode item **81**), **`0x20`** set temperature, **`0x21`** set panel clock time (`setTime`/`syncTime`), **`0x23`** filter cycle schedules (`spaSetFilterCycles` / SCI **`Filters`** / **`/api/config/filter`** / MQTT **`cmd/filter`** + granular sub-topics), and **`0x27`** temp units (`TempUnits`) via shared dispatcher + RS485 **`addCRC`**; **`spaSetTargetTemperature`** enforces protocol setpoint bands; **`spaSetSpaPanelClockTime`** encodes hour/minute per [protocol.md](https://github.com/ccutrer/balboa_worldwide_app/blob/main/doc/protocol.md) Set Time (hour high bit follows current status **24h** flag). **Optional boot auto-sync:** **`AUTO_SYNC_PANEL_CLOCK`** in **`config.h`** (default **off** when omitted; **`config-example.h`** sets **on**) — once per boot drift-gated **`0x21`** via **`spaPanelClockAutoSyncTick()`**, confirmed from the next status panel time (`queued` → `synced`, one re-send, else `unconfirmed`) in [`spaCommandDispatcher.cpp`](lib/spaMessage/spaCommandDispatcher.cpp). **Config backup/restore:** **`GET /api/config/export`**, **`POST /api/config/import`** apply writable sections only; snapshot blocks mismatch without **`force`**. **Filter running MQTT:** **`status/filter1_running`**, **`status/filter2_running`** from live **`filterMode`**.
- **v1 shipped (web + config export/import only):** panel clock format **`TimeFormat`** (`12`/`24`, Balboa **`0x21`** piggyback via **`spaSetSpaPanelClockFormat`**) — SCI **`TimeFormat`**, **`/status`** controls, export/import **`clockFormat`**. No MQTT **`cmd/timeFormat`** topic yet.
- **v1 deferred:** MQTT panel clock format command; broader settings writes beyond the families above (e.g. raw **`0x2E`** configuration, **`0x26`** preferences beyond temp scale).
- **Protocol authority for wire behavior:** [ccutrer/balboa_worldwide_app `doc/protocol.md`](https://github.com/ccutrer/balboa_worldwide_app/blob/main/doc/protocol.md); validate frame bytes and payload semantics there before enabling each new command family.

## Product roadmap

Planned and deferred **product** direction lives in the README so it stays visible to contributors and users: [Roadmap](README.md#roadmap). **AGENTS.md** stays focused on how the code is structured, how to build it, and agent-oriented gaps (command scope, known bugs).

## Testing

- **Bench:** [`emulator/spaEmulator.js`](emulator/spaEmulator.js) + [`emulator/README.md`](emulator/README.md) for crude serial injection.
- **Logs:** `LOG_LEVEL_VERBOSE` in `platformio.ini` `[com]` `build_flags`.
- **Post-panic / bridge field breadcrumbs:** **`DIAG_FAULT_CAPTURE`** (compile-time; **on** for [`env:M5AtomLite-tub`](platformio.ini) / **`M5AtomLite-tub-ota`**, **off** elsewhere): RTC slow-memory ring of structured fault entries (survives panic reboot), appended on panic/WDT boots and selected bridge/queue failures; **`esp_system_abort()`** text via **`--wrap=esp_system_abort`** (next boot **`faultLog`** entry); on **`TASK_WDT`**, the **`esp_task_wdt_isr_user_handler`** hook records each watched task's heartbeat age (`loopTask`, `async_tcp`, idle0 — **`faultWdtHeartbeat()`** in [`faultWdtWatch.h`](lib/faultCapture/faultWdtWatch.h), called beside each **`esp_task_wdt_reset()`**; a new TWDT-subscribed task needs one too), the task running on each core, and the step `loopTask` was in (`TWDT last beat:` / `TWDT running:` / `TWDT loop step:` lines). Wrap new blocking main-loop work in a **`FaultLoopStepScope`**; `mqtt.publish` / `mqtt.connect` already mark themselves. The same data is kept in **`lastTaskWdt`**, outside the ring, until the next TWDT reboot or power-off. Adding or resizing **`RTC_NOINIT_ATTR`** data shifts everything after it (temp history, counters), so compare `nm -nS firmware.elf` `5000xxxx` addresses before an OTA you want that data to survive. The bare abort PC on a TWDT reboot always decodes to **`task_wdt_isr`**, so read those lines instead; **`GET /api/diagnostics`** exposes **`faultLog`** as JSON objects (`uptimeMs`, `msg`, optional `wallUnix`/`wallTime`, plus **`deviceUptimeMs`**) and **`lastBridgeIngress`** (along with chip temp and **`panelClockAutoSync`**). **`GET /api/version`** stays slim (identity + restart fields + update URLs). Implementation: [`lib/faultCapture/`](lib/faultCapture/).
- **Command-write debug ledger:** keep attempted wire-level fixes and outcomes in [`docs/command-write-debug-log.md`](docs/command-write-debug-log.md) to avoid duplicate troubleshooting passes.
- **Bridge artifact tracking:** keep hand-authored bridge inputs in git under **`docs/`** (`*.matrix.json`, `*.example.json`, curated fixtures/playbooks). Write generated run outputs, live gateway captures, marketing drafts, and review notes under **`docs/local/`** (entire folder gitignored). Example shape: [`docs/diag-light1-next-cts-live-run.example.json`](docs/diag-light1-next-cts-live-run.example.json).

## Flashing (PlatformIO CLI)

1. **`PATH`:** If `pio` is not found, use `~/.platformio/penv/bin/pio` or add `export PATH="$HOME/.platformio/penv/bin:$PATH"` to `~/.zshrc`.
2. **Local config:** Copy [`src/config-example.h`](src/config-example.h) → `src/config.h` (Wi‑Fi/MQTT/RS485 pins) and [`platformio_local.ini.example`](platformio_local.ini.example) → `platformio_local.ini` (USB/OTA ports; gitignored). **Replace the example `WIFI_SSID` / `WIFI_PASSWORD` (`xxxxxx`) with real credentials before any USB/OTA upload** — the flashed image embeds those strings. Placeholder uploads are refused by [`scripts/check_wifi_config_for_upload.py`](scripts/check_wifi_config_for_upload.py) (override only for bench: `SPA_ALLOW_PLACEHOLDER_WIFI=1`).
3. **Build:** `pio run -e M5AtomLite-tub` (first build may fetch toolchains and run the LittleFS `balboa-spa` pre-build — requires Node/npm if the web bundle is built).
4. **USB upload:** Connect the Atom; then `pio run -e M5AtomLite-tub -t upload` (ports from `platformio_local.ini` or `pio run ... -t upload --upload-port /dev/cu.…` if needed).
5. **Filesystem (web UI):** `pio run -e M5AtomLite-tub -t uploadfs` after firmware, if you use the bundled web assets.
6. **Serial monitor:** `pio device monitor -e M5AtomLite-tub -b 115200`.

## Releases & versioning

- **Changelog:** [`CHANGELOG.md`](CHANGELOG.md); **`[Unreleased]`** for work on a branch until its version bump.
- **Firmware version — bump on every merge:** each PR merged into **`ESP32`** carries a version bump commit, unless the maintainer says otherwise for that merge. Bump [`src/main.h`](src/main.h) **`VERSION`** (patch for fixes, minor for features) and keep **`ANALYTICS_VERSION`** in [`lib/Analytics/Analytics.h`](lib/Analytics/Analytics.h) aligned (label only; nothing reads it). Move the PR's **`[Unreleased]`** entries into a **`[x.y.z] - YYYY-MM-DD`** section with a short **Version bump** note. If another PR merges first, re-bump before merging. Add the bottom-of-file compare link for a version only when it is tagged.
- **Releases are separate:** a version number does **not** imply a tag or GitHub Release. Create tags / Releases only when the maintainer asks (agents may recommend one).
- **Process:** [FORK.md](FORK.md) (prefer feature-branch PRs into **`ESP32`**; wait for **Build** CI + Codex).

## Conventions for agents

- **Git:** Do **not** run **`git commit`**, **`git push`**, or push-implying **`gh`** steps unless the user **explicitly** asks in the same request. Summarize edits and let the maintainer commit/push.
- **PRs:** Prefer a feature branch + PR into **`ESP32`** for substantive firmware/protocol/MQTT/web or release-bound changes. Wait for [`.github/workflows/build.yml`](.github/workflows/build.yml) (**`M5AtomLite-tub`**, **`ESP32ota`**, **`ESP32usb`** compile jobs; ruleset merge gate is **`M5AtomLite-tub`** + **`ESP32ota`** only — see [FORK.md](FORK.md); CI uses `config-example.h` only) and **automatic Codex** (on PR open). Do not comment `@codex review` on open by default; use it only if auto missed, after substantive follow-ups, or for a focused review. Direct push is OK for tiny docs/typos or when the maintainer chooses it. Remind; do not open PRs unless asked. See [FORK.md](FORK.md).
- **Testing:** Prefer **`pio run -e M5AtomLite-tub`** (and **`ESP32ota`** / **`ESP32usb`** when changing shared **`ESP32tub`** build flags) locally before asking for a PR; CI mirrors those compile checks.
- Prefer **small, focused changes**; match existing style and naming.
- **Log format strings:** **`Log.*`** / **`BRIDGE_LOG_NOISY`** use ArduinoLog's own formatter, not printf: single-character specifiers only (`%s %d %u %x %X %l %c` …). **No width or padding flags** (`%02d`, `%02X`: they misread later arguments and can panic) and **no `%l` prefixes** (`%lu` prints a stray `u`, `%lx` prints decimal; use `%u`, which already reads an `unsigned long`, or `%x`). For padded output, `snprintf` into a buffer and log it with `%s`. `snprintf` itself (MQTT payloads, JSON) is real printf and is fine. These compile cleanly, so CI and review won't catch them — check new log lines on hardware.
- **Never commit `.claude/`** (local Claude / agent worktrees) or **`.cursor/`** (local Cursor rules); both are **gitignored**. Accidental gitlinks under `.claude/` broke `git submodule update` ([issue #6](https://github.com/shomanjk/esp32_balboa_spa/issues/6)).
- **`config.h`** secrets: never commit; use **`config-example.h`** for templates only. **Before any USB/OTA upload**, confirm `WIFI_SSID` / `WIFI_PASSWORD` are real (not `xxxxxx` / example placeholders). PlatformIO upload refuses placeholders via [`scripts/check_wifi_config_for_upload.py`](scripts/check_wifi_config_for_upload.py).
- When changing SPA behavior, update both places intentionally:
  - SPA source in submodule: `balboa-spa/src/...` (commit/push in SPA fork)
  - Firmware/API compatibility in parent repo: `lib/spaWebServer/...`, docs/changelog as needed
- After user-facing behavior or release steps change, update **CHANGELOG** `[Unreleased]` and this file if needed.
