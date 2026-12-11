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

#if defined(DIAG_FAULT_CAPTURE)
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

/** Tick of each task's last heartbeat; 0 = none yet this boot. */
extern volatile TickType_t g_faultWdtBeatTick[FAULT_WDT_WATCH_COUNT];

static inline void faultWdtHeartbeat(FaultWdtWatch which)
{
  g_faultWdtBeatTick[which] = xTaskGetTickCount();
}
#else
static inline void faultWdtHeartbeat(FaultWdtWatch) {}
#endif

#endif
