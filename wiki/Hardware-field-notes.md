# Hardware field notes

Community-reported combinations of **spa panel**, **board**, and **PlatformIO environment**. This is not a compatibility guarantee — add what you tested.

For the full controller and OEM brand index, see **[Spa controllers and brands](Spa-controllers-and-brands)**. **This page is for tested setups only.**

For **bring-up** boards (env present but not field-proven as “Supported”), steps live on **[Hardware targets](Hardware-targets)**.

**To add a row:** edit this page or open an [Issue](https://github.com/shomanjk/esp32_balboa_spa/issues) with the same fields.

---

## Reading BPxxx, CLxxx, and “Agency Model” strings

These labels come from **different layers** of the same system, so it is normal to see more than one “model” on a sticker:

| What you see | Typical meaning |
|----------------|------------------|
| **BP501** | **Balboa control pack family** — Balboa Water Group documents **BP501** (North America) and **BP601** (Europe) as the “BP 501/601” control system line. See [BP 501/601 — Balboa Water Group](https://www.balboawatergroup.com/BP501/). |
| **CL501X1** | Often printed as the **heater / spa-pack configuration** segment that dealers bundle with BP501 (parts listings frequently say “BP501 … with Heater CL501X1”). It is **not** a competing protocol name — tub-side RS485 for these packs is still Balboa’s usual **115200 8N1** framing (see [protocol.md — RS-485](https://github.com/ccutrer/balboa_worldwide_app/blob/master/doc/protocol.md)). |
| **Agency Model `BP501-CL501X1-AS`** | **Full agency / certification-style designation**: pack family (**BP501**) + configuration segment (**CL501X1**) + suffix (**AS**, often an agency or regional variant). Prefer this **full string** in the table below for searchability; keep **CL501X1** alongside it if the short code is what you remember. |

The firmware’s **information** response can expose a **system model** ASCII field (e.g. variants like `MQBP501 ` in examples from [protocol.md — Information Response](https://github.com/ccutrer/balboa_worldwide_app/blob/master/doc/protocol.md)); that is the runtime name from the controller, not the same typography as the enclosure label.

---

## Parts that worked (community)

Not a compatibility guarantee — verify pinout, wire gauge, and crimp tooling for your tub. You still need the correct **terminals** crimped into the housing (Molex publishes mate part numbers separately).

| Part | Supplier | Use |
|------|----------|-----|
| **Molex `0451320403`** (4-circuit plug housing) | [DigiKey `WM16117-ND`](https://www.digikey.com/short/p5ctrr0m) | On a **Balboa BP501** tub, maintainer report: mates cleanly with the **factory-installed header** on the spa board so you can run a short harness to the M5 Atomic RS485 base **VH‑3.96** / bus terminals without cutting the factory harness. Confirm **12 V / GND / A / B** (or your board’s pin order) against [ccutrer physical layer](https://github.com/ccutrer/balboa_worldwide_app/wiki#physical-layer) and your label before energizing. |

Add other SKUs here when you have a tested combination.

---

## Reported setups

| Tub / panel (report) | Board / stack | PlatformIO env | RS485 notes | Outcome |
|----------------------|---------------|----------------|-------------|---------|
| **Divine Spas Sinclair**; Balboa **BP501**; agency **`BP501-CL501X1-AS`**; also stamped **CL501X1** (heater/pack segment — see above) | [M5 Atom Lite](https://docs.m5stack.com/en/core/ATOM%20Lite) + [Atomic RS485 Base](https://docs.m5stack.com/en/atom/Atomic%20RS485%20Base) (stacked tub-side gateway) | `M5AtomLite-tub` | **`TX485_Rx` 22**, **`TX485_Tx` 19**; **`AUTO_TX true`**; A/B per base labeling (swap if no frames). **Harness:** [Molex `0451320403`](https://www.digikey.com/short/p5ctrr0m) (DigiKey `WM16117-ND`) plugged onto the **factory header** on the spa board → short leads to Atomic base (see [Parts that worked](#parts-that-worked-community)). [physical layer](https://github.com/ccutrer/balboa_worldwide_app/wiki#physical-layer); BWG [BP 501](https://www.balboawatergroup.com/BP501/) | **Works** — maintainer tub-side stack ([README](https://github.com/shomanjk/esp32_balboa_spa/blob/ESP32/README.md#m5-atom-lite--atomic-rs485-base-tub-side), [`config-example.h`](https://github.com/shomanjk/esp32_balboa_spa/blob/ESP32/src/config-example.h)) |
| *(not reported)* | [M5 Atom Lite](https://docs.m5stack.com/en/core/ATOM%20Lite) (ESP32-PICO-D4) + [**Tail485**](https://docs.m5stack.com/en/atom/tail485) (tail stack — **not** Grove) | Generic env + `config.h` **or** `M5AtomLite-tub` + **`#undef` / 32/26** | **`TX485_Rx` 32**, **`TX485_Tx` 26**; **`AUTO_TX true`**; reporter tried **`RS485_DIR_PIN`** (unsupported, not needed) | **Works on v2.28+** — [Issue #31](https://github.com/shomanjk/esp32_balboa_spa/issues/31): the web portal hung on firmware before **2.28**; after upgrading, the reporter called it "working 100%… rock solid". Prefer **`M5AtomLite-tub`** + **`#undef` block** on Atom hardware — see [alternate 32/26](Hardware-targets#atom-lite--alternate-rs485-3226-pins). |
| Balboa **BP200UX** (°C tub) | [M5 AtomS3 Lite](https://docs.m5stack.com/en/core/AtomS3%20Lite) + [Atomic RS485 Base](https://docs.m5stack.com/en/atom/Atomic%20RS485%20Base) | `M5AtomS3Lite-tub-ota` | Env pins **RX 5 / TX 6**, **`AUTO_TX`**. Gateway **powered from the spa**. A Balboa **ControlMySpa Wi‑Fi module** shares the bus; the gateway still gets client id **0x0A**. | **Works** (v2.28.1 – v2.30.1: status, commands, filter schedules, HA). **Known issue:** after a spa power cycle restarts both together, the gateway can get no Clear To Send, so nothing is sent until the gateway alone is restarted — [Issue #61](https://github.com/shomanjk/esp32_balboa_spa/issues/61) (open). Reports: [#43](https://github.com/shomanjk/esp32_balboa_spa/issues/43), [#44](https://github.com/shomanjk/esp32_balboa_spa/issues/44), [#45](https://github.com/shomanjk/esp32_balboa_spa/issues/45), [#60](https://github.com/shomanjk/esp32_balboa_spa/issues/60). |
| **AquaTerra Huntley**; Balboa **BP100G1** | [M5 AtomS3 Lite](https://docs.m5stack.com/en/core/AtomS3%20Lite) + [Atomic RS485 Base](https://docs.m5stack.com/en/atom/Atomic%20RS485%20Base), inside the sealed OEM equipment compartment | `M5AtomS3Lite-tub` | RS485 on the pack's **J34** header. 32 CRC errors in 3.99 M frames over 49 h; polarity locked, no re-detections. | **Works** (v2.28.0+) — [#35](https://github.com/shomanjk/esp32_balboa_spa/issues/35), [#36](https://github.com/shomanjk/esp32_balboa_spa/issues/36). |
| Balboa **BP6013G1** with **TP500S** topside | [M5 Atom Lite](https://docs.m5stack.com/en/core/ATOM%20Lite) + RS485 | `M5AtomLite-tub` | — | **Works** — [#42](https://github.com/shomanjk/esp32_balboa_spa/issues/42). The topside shows **RUN PUMPS FOR TEMP** after about an hour without circulation; firmware labels this state "Run pumps for temp" since v2.29.0. |

---

## Suggested fields for new reports

Copy this template into the table or an Issue:

```text
Tub / panel model:
Board (e.g. M5 Atom + Atomic RS485, generic ESP32):
PlatformIO env:
TX485_Rx / TX485_Tx:
AUTO_TX (true/false):
A/B wiring notes:
Firmware version (/api/version):
What works:
What does not:
```

---

## Official hardware docs in the main repo

- [Hardware targets — bring-up checklist](Hardware-targets) — AtomS3 Lite and other stacks
- [M5 Atom Lite + Atomic RS485 Base](https://github.com/shomanjk/esp32_balboa_spa/blob/ESP32/README.md#m5-atom-lite--atomic-rs485-base-tub-side)
- [config-example.h](https://github.com/shomanjk/esp32_balboa_spa/blob/ESP32/src/config-example.h) — pins for M5 stack, generic ESP32, Unit RS485

Bus tapping and wire colors: [ccutrer BWA wiki — physical layer](https://github.com/ccutrer/balboa_worldwide_app/wiki#physical-layer).

---

[← Wiki home](Home)
