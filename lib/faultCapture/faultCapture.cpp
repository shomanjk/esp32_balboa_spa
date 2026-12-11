#include "faultCapture.h"

#include <cstdarg>
#include <cstring>
#include <time.h>

#include <esp_system.h>

#if defined(DIAG_FAULT_CAPTURE)
#include <ArduinoJson.h>
#include <esp_freertos_hooks.h>

#include "faultWdtWatch.h"

/** Bump when RTC ring layout changes (invalidates prior slow-memory contents). */
#define FAULT_MAGIC 0xFA914CA9u
#define FAULT_LINES 16
#define FAULT_MSG_MAX 80

#define FAULT_ABORT_MAGIC 0xA601EE01u
#define FAULT_INGRESS_MAGIC 0xB266DC01u

typedef struct
{
  uint32_t uptimeMs;
  uint32_t wallUnix;
  char msg[FAULT_MSG_MAX];
} FaultCaptureEntry;

typedef struct
{
  uint32_t magic;
  uint16_t head;
  uint16_t count;
  FaultCaptureEntry lines[FAULT_LINES];
} FaultCaptureRing;

RTC_NOINIT_ATTR static FaultCaptureRing s_fc;

RTC_NOINIT_ATTR static char s_abortRtc[128];
RTC_NOINIT_ATTR static uint32_t s_abort_magic;

RTC_NOINIT_ATTR static char s_lastIngress[96];
RTC_NOINIT_ATTR static uint32_t s_ingress_magic;

#define FAULT_TWDT_MAGIC 0x7D7C0001u
#define FAULT_TWDT_NAME_MAX 16 // configMAX_TASK_NAME_LEN
#define FAULT_TWDT_AGE_NEVER 0xFFFFFFFFu

/** Raw snapshot taken in the TWDT interrupt; formatted into fault-log lines on the next boot. */
typedef struct
{
  uint32_t magic;
  uint32_t beatAgeMs[FAULT_WDT_WATCH_COUNT];
  char cpuTask[2][FAULT_TWDT_NAME_MAX];
} FaultTwdtSnapshot;

RTC_NOINIT_ATTR static FaultTwdtSnapshot s_twdt;

volatile TickType_t g_faultWdtBeatTick[FAULT_WDT_WATCH_COUNT] = {};

static bool faultWdtIdle0Hook()
{
  faultWdtHeartbeat(FAULT_WDT_IDLE0);
  return true;
}

static void faultTwdtCopyName(char *dst, TaskHandle_t task)
{
  const char *src = task != nullptr ? pcTaskGetName(task) : nullptr;
  if (src == nullptr)
  {
    src = "?";
  }
  size_t i = 0;
  for (; i < FAULT_TWDT_NAME_MAX - 1 && src[i] != '\0'; i++)
  {
    dst[i] = src[i];
  }
  dst[i] = '\0';
}

/**
 * Overrides the weak ESP-IDF hook. task_wdt_isr calls it after printing the stuck-task list to
 * serial and before abort(), while holding the TWDT spinlock with interrupts off: no TWDT APIs,
 * no heap, no logging, no printf. Only tick reads, TCB name reads and RTC stores.
 */
extern "C" void esp_task_wdt_isr_user_handler(void)
{
  const TickType_t now = xTaskGetTickCountFromISR();
  for (uint8_t i = 0; i < FAULT_WDT_WATCH_COUNT; i++)
  {
    const TickType_t beat = g_faultWdtBeatTick[i];
    s_twdt.beatAgeMs[i] = beat == 0 ? FAULT_TWDT_AGE_NEVER
                                    : static_cast<uint32_t>((now - beat) * portTICK_PERIOD_MS);
  }
  for (BaseType_t cpu = 0; cpu < 2; cpu++)
  {
    faultTwdtCopyName(s_twdt.cpuTask[cpu], xTaskGetCurrentTaskHandleForCPU(cpu));
  }
  s_twdt.magic = FAULT_TWDT_MAGIC;
}

static void faultTwdtFormatAge(char *out, size_t outLen, uint32_t ageMs)
{
  if (ageMs == FAULT_TWDT_AGE_NEVER)
  {
    snprintf(out, outLen, "never");
  }
  else
  {
    snprintf(out, outLen, "%lums", static_cast<unsigned long>(ageMs));
  }
}

/** Two lines: heartbeat age per watched task (the stalled one is >= the TWDT timeout), then what each core was running. */
static void faultTwdtAppendSnapshot()
{
  if (s_twdt.magic != FAULT_TWDT_MAGIC)
  {
    return;
  }
  s_twdt.magic = 0;
  char loopAge[16];
  char tcpAge[16];
  char idleAge[16];
  faultTwdtFormatAge(loopAge, sizeof(loopAge), s_twdt.beatAgeMs[FAULT_WDT_LOOP]);
  faultTwdtFormatAge(tcpAge, sizeof(tcpAge), s_twdt.beatAgeMs[FAULT_WDT_ASYNC_TCP]);
  faultTwdtFormatAge(idleAge, sizeof(idleAge), s_twdt.beatAgeMs[FAULT_WDT_IDLE0]);
  s_twdt.cpuTask[0][FAULT_TWDT_NAME_MAX - 1] = '\0';
  s_twdt.cpuTask[1][FAULT_TWDT_NAME_MAX - 1] = '\0';
  faultCaptureAppendf("[fault] TWDT last beat: loop %s, async_tcp %s, idle0 %s", loopAge, tcpAge, idleAge);
  faultCaptureAppendf("[fault] TWDT running: cpu0 %s, cpu1 %s", s_twdt.cpuTask[0], s_twdt.cpuTask[1]);
}

static const char *faultResetReasonName(esp_reset_reason_t r)
{
  switch (r)
  {
  case ESP_RST_UNKNOWN:
    return "UNKNOWN";
  case ESP_RST_POWERON:
    return "POWERON";
  case ESP_RST_EXT:
    return "EXT";
  case ESP_RST_SW:
    return "SW";
  case ESP_RST_PANIC:
    return "PANIC";
  case ESP_RST_INT_WDT:
    return "INT_WDT";
  case ESP_RST_TASK_WDT:
    return "TASK_WDT";
  case ESP_RST_WDT:
    return "WDT";
  case ESP_RST_DEEPSLEEP:
    return "DEEPSLEEP";
  case ESP_RST_BROWNOUT:
    return "BROWNOUT";
  case ESP_RST_SDIO:
    return "SDIO";
  default:
    return "OTHER";
  }
}

static void faultCaptureEnsureInit()
{
  if (s_fc.magic != FAULT_MAGIC)
  {
    memset(&s_fc, 0, sizeof(s_fc));
    s_fc.magic = FAULT_MAGIC;
  }
}

static uint32_t faultCaptureWallUnix()
{
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo, 0))
  {
    return 0;
  }
  time_t now = 0;
  time(&now);
  return now > 0 ? static_cast<uint32_t>(now) : 0;
}

static void faultCaptureFormatWallIso(uint32_t wallUnix, char *out, size_t outLen)
{
  if (out == nullptr || outLen == 0 || wallUnix == 0)
  {
    return;
  }
  time_t t = static_cast<time_t>(wallUnix);
  struct tm timeinfo;
  if (localtime_r(&t, &timeinfo) == nullptr)
  {
    return;
  }
  strftime(out, outLen, "%Y-%m-%dT%H:%M:%S", &timeinfo);
}

static const char *faultCaptureMessageText(const char *line)
{
  if (line == nullptr)
  {
    return "";
  }
  if (strncmp(line, "[fault] ", 8) == 0)
  {
    return line + 8;
  }
  return line;
}

void faultCaptureInit()
{
  faultCaptureEnsureInit();
  if (esp_register_freertos_idle_hook_for_cpu(faultWdtIdle0Hook, 0) != ESP_OK)
  {
    faultCaptureAppend("[fault] idle0 TWDT heartbeat hook not registered");
  }
}

void faultCaptureOnBootFromResetReason()
{
  faultCaptureEnsureInit();
  faultTwdtAppendSnapshot(); // taken in the TWDT ISR, before the abort below
  if (s_abort_magic == FAULT_ABORT_MAGIC)
  {
    faultCaptureAppendf("[fault] esp_system_abort %s", s_abortRtc);
    s_abort_magic = 0;
    s_abortRtc[0] = '\0';
  }
  const esp_reset_reason_t r = esp_reset_reason();
  if (r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT)
  {
    char buf[96];
    snprintf(buf, sizeof(buf), "[fault] boot after %s", faultResetReasonName(r));
    faultCaptureAppend(buf);
  }
}

void faultCaptureRecordEspSystemAbort(const char *details)
{
  const char *src = details ? details : "(null)";
  size_t i = 0;
  for (; i < 127 && src[i] != '\0'; i++)
  {
    char c = src[i];
    if (c == '\r' || c == '\n')
    {
      c = ' ';
    }
    s_abortRtc[i] = c;
  }
  s_abortRtc[i] = '\0';
  s_abort_magic = FAULT_ABORT_MAGIC;
}

void faultCaptureSetLastBridgeIngress(const char *asciiFrame)
{
  if (asciiFrame == nullptr)
  {
    return;
  }
  size_t i = 0;
  for (; i < 95 && asciiFrame[i] != '\0'; i++)
  {
    char c = asciiFrame[i];
    if (c == '\r' || c == '\n')
    {
      c = ' ';
    }
    s_lastIngress[i] = c;
  }
  s_lastIngress[i] = '\0';
  s_ingress_magic = FAULT_INGRESS_MAGIC;
}

void faultCaptureAppend(const char *line)
{
  if (line == nullptr)
  {
    return;
  }
  faultCaptureEnsureInit();
  const char *msg = faultCaptureMessageText(line);
  const uint16_t w = static_cast<uint16_t>(s_fc.head % FAULT_LINES);
  FaultCaptureEntry *entry = &s_fc.lines[w];
  entry->uptimeMs = millis();
  entry->wallUnix = faultCaptureWallUnix();
  strncpy(entry->msg, msg, FAULT_MSG_MAX - 1);
  entry->msg[FAULT_MSG_MAX - 1] = '\0';
  s_fc.head = static_cast<uint16_t>((s_fc.head + 1) % FAULT_LINES);
  if (s_fc.count < FAULT_LINES)
  {
    s_fc.count++;
  }
}

void faultCaptureAppendf(const char *fmt, ...)
{
  char buf[96];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  faultCaptureAppend(buf);
}

void faultCaptureAppendToJson(JsonObject root)
{
  faultCaptureEnsureInit();
  root["deviceUptimeMs"] = millis();
  JsonArray arr = root.createNestedArray("faultLog");
  if (s_fc.count > 0)
  {
    const uint16_t start = static_cast<uint16_t>((s_fc.head + FAULT_LINES - s_fc.count) % FAULT_LINES);
    for (uint16_t i = 0; i < s_fc.count; i++)
    {
      const uint16_t idx = static_cast<uint16_t>((start + i) % FAULT_LINES);
      const FaultCaptureEntry *entry = &s_fc.lines[idx];
      JsonObject item = arr.createNestedObject();
      item["uptimeMs"] = entry->uptimeMs;
      item["msg"] = entry->msg;
      if (entry->wallUnix != 0)
      {
        item["wallUnix"] = entry->wallUnix;
        char wallIso[20];
        faultCaptureFormatWallIso(entry->wallUnix, wallIso, sizeof(wallIso));
        if (wallIso[0] != '\0')
        {
          item["wallTime"] = wallIso;
        }
      }
    }
  }
  if (s_ingress_magic == FAULT_INGRESS_MAGIC)
  {
    root["lastBridgeIngress"] = s_lastIngress;
  }
  else
  {
    root["lastBridgeIngress"] = "";
  }
}

#else

#include <ArduinoJson.h>

void faultCaptureInit() {}
void faultCaptureOnBootFromResetReason() {}
void faultCaptureAppend(const char *) {}
void faultCaptureAppendf(const char *fmt, ...)
{
  (void)fmt;
}

void faultCaptureAppendToJson(JsonObject root)
{
  root["deviceUptimeMs"] = millis();
  root.createNestedArray("faultLog");
  root["lastBridgeIngress"] = "";
}

#endif
