#ifndef FAULT_WDT_WATCH_H
#define FAULT_WDT_WATCH_H

#include <stdint.h>

/**
 * Tasks subscribed to the ESP-IDF task watchdog (TWDT). Each one records a heartbeat next to its
 * esp_task_wdt_reset() so the TWDT interrupt hook in faultCapture.cpp can tell, after a
 * TASK_WDT reboot, which task stopped checking in. The IDF prints that list only on the serial
 * port; this keeps it in the RTC fault log (GET /api/diagnostics faultLog).
 *
 * Kept free of Arduino / ArduinoJson includes so vendored libraries (AsyncTCP) can use it.
 */
enum FaultWdtWatch : uint8_t
{
  FAULT_WDT_LOOP = 0,  // Arduino loopTask (src/main.ino)
  FAULT_WDT_ASYNC_TCP, // async_tcp service task (lib/AsyncTCP, CONFIG_ASYNC_TCP_USE_WDT)
  FAULT_WDT_IDLE0,     // FreeRTOS idle task on core 0 (CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0)
  FAULT_WDT_WATCH_COUNT
};

/**
 * What loopTask is doing. The TWDT hook saves the current step, so a hang in the main loop can be
 * traced to one area (names: faultLoopStepName() in faultCapture.cpp; keep the two in sync).
 */
enum FaultLoopStep : uint8_t
{
  FAULT_STEP_OTHER = 0, // not inside any marked step
  FAULT_STEP_SETUP,
  FAULT_STEP_RS485,
  FAULT_STEP_WIFI, // reconnect handling and ArduinoOTA
  FAULT_STEP_MQTT_LOOP,
  FAULT_STEP_MQTT_CONNECT,
  FAULT_STEP_MQTT_PUBLISH,
  FAULT_STEP_SPA_CLIENT, // REMOTE_CLIENT discovery and TCP connection to the spa gateway
  FAULT_STEP_SPA_MESSAGE,
  FAULT_STEP_BRIDGE,
  FAULT_STEP_BRIDGE_SEND,
  FAULT_STEP_WEB_SERVER,
  FAULT_STEP_HTTP_PROBE, // loopback liveness probe
  FAULT_STEP_COUNT
};

#if defined(DIAG_FAULT_CAPTURE)
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

/** Tick of each task's last heartbeat; 0 = none yet this boot. */
extern volatile TickType_t g_faultWdtBeatTick[FAULT_WDT_WATCH_COUNT];

static inline void faultWdtHeartbeat(FaultWdtWatch which)
{
  g_faultWdtBeatTick[which] = xTaskGetTickCount();
}

extern volatile uint8_t g_faultLoopStep;
extern volatile TickType_t g_faultLoopStepTick; // when the current step began
extern TaskHandle_t g_faultLoopTask;            // set by faultCaptureInit()

/**
 * Marks a step for the enclosing block and restores the outer one on exit, so steps can nest.
 * Ignored on other tasks: async_tcp also publishes to MQTT and sends to bridge clients.
 */
class FaultLoopStepScope
{
public:
  explicit FaultLoopStepScope(FaultLoopStep step)
      : active_(xTaskGetCurrentTaskHandle() == g_faultLoopTask), outer_(g_faultLoopStep), outerTick_(g_faultLoopStepTick)
  {
    if (active_)
    {
      g_faultLoopStepTick = xTaskGetTickCount();
      g_faultLoopStep = step;
    }
  }
  ~FaultLoopStepScope()
  {
    if (active_)
    {
      g_faultLoopStep = outer_;
      g_faultLoopStepTick = outerTick_;
    }
  }
  FaultLoopStepScope(const FaultLoopStepScope &) = delete;
  FaultLoopStepScope &operator=(const FaultLoopStepScope &) = delete;

private:
  const bool active_;
  const uint8_t outer_;
  const TickType_t outerTick_;
};
#else
static inline void faultWdtHeartbeat(FaultWdtWatch) {}
class FaultLoopStepScope
{
public:
  explicit FaultLoopStepScope(FaultLoopStep) {}
};
#endif

#endif
