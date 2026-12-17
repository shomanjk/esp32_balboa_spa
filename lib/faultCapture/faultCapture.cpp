#include "faultCapture.h"

#include <cstdarg>
#include <cstring>
#include <time.h>

#include <esp_system.h>

#if defined(DIAG_FAULT_CAPTURE)
#include <ArduinoJson.h>
#include <esp_freertos_hooks.h>
#include <esp_rom_crc.h>
#include <stddef.h>

#include "faultWdtWatch.h"

/** Bump when RTC ring layout changes (invalidates prior slow-memory contents). */
#define FAULT_MAGIC 0xFA914CAAu
#define FAULT_LINES 14
#define FAULT_MSG_MAX 76

#define FAULT_ABORT_MAGIC 0xA601EE01u
#define FAULT_INGRESS_MAGIC 0xB266DC01u

#define FAULT_TWDT_MAGIC 0x7D7C0001u
#define FAULT_TWDT_NAME_MAX 16 // configMAX_TASK_NAME_LEN
#define FAULT_TWDT_AGE_NEVER 0xFFFFFFFFu
#define FAULT_STEP_MS_MAX 0x00FFFFFFu

/** Consecutive identical messages within one boot share an entry: first/last time plus a count. */
typedef struct
{
  uint32_t uptimeMs;
  uint32_t wallUnix;
  uint32_t lastUptimeMs;
  uint32_t lastWallUnix;
  uint16_t count;
  uint16_t check; // over the rest of the entry; catches RTC data left by a build with another layout
  char msg[FAULT_MSG_MAX];
} FaultCaptureEntry;

typedef struct
{
  uint32_t magic;
  uint16_t head;
  uint16_t count;
  FaultCaptureEntry lines[FAULT_LINES];
} FaultCaptureRing;

/**
 * Most recent TASK_WDT reboot. Kept outside the ring so later bridge errors cannot push it out;
 * replaced by the next TASK_WDT reboot, lost on power-off.
 */
typedef struct
{
  // The first two are written by the TWDT interrupt, so `check` does not cover them.
  uint32_t crashUptimeMs;
  uint32_t loopStep; // FaultLoopStep in the top 8 bits, ms spent in it (saturating) below
  uint32_t wallUnix; // clock at the following boot; 0 = not set
  uint32_t reboots;  // TASK_WDT reboots since power-on
  uint32_t beatAgeMs[FAULT_WDT_WATCH_COUNT];
  char cpuTask[2][FAULT_TWDT_NAME_MAX];
  uint32_t check;
} FaultTwdtReport;

RTC_NOINIT_ATTR static FaultTwdtReport s_twdtReport;

RTC_NOINIT_ATTR static FaultCaptureRing s_fc;

static portMUX_TYPE s_fcMux = portMUX_INITIALIZER_UNLOCKED;
static bool s_fcValidated = false;
/** Entries from an earlier boot are never extended: their uptimes are not comparable. */
static bool s_fcAppendedThisBoot = false;

RTC_NOINIT_ATTR static char s_abortRtc[128];
RTC_NOINIT_ATTR static uint32_t s_abort_magic;

RTC_NOINIT_ATTR static char s_lastIngress[96];
RTC_NOINIT_ATTR static uint32_t s_ingress_magic;

/** Raw snapshot taken in the TWDT interrupt; formatted into fault-log lines on the next boot. */
typedef struct
{
  uint32_t magic;
  uint32_t beatAgeMs[FAULT_WDT_WATCH_COUNT];
  char cpuTask[2][FAULT_TWDT_NAME_MAX];
} FaultTwdtSnapshot;

RTC_NOINIT_ATTR static FaultTwdtSnapshot s_twdt;

volatile TickType_t g_faultWdtBeatTick[FAULT_WDT_WATCH_COUNT] = {};

volatile uint8_t g_faultLoopStep = FAULT_STEP_SETUP;
volatile TickType_t g_faultLoopStepTick = 0;
TaskHandle_t g_faultLoopTask = nullptr;

static const char *faultLoopStepName(uint32_t step)
{
  static const char *const names[] = {
      "other", "setup", "rs485", "wifi", "mqtt_loop", "mqtt_connect", "mqtt_publish",
      "spa_client", "spa_message", "bridge", "bridge_send", "web_server", "http_probe"};
  static_assert(sizeof(names) / sizeof(names[0]) == FAULT_STEP_COUNT, "name every FaultLoopStep");
  return step < FAULT_STEP_COUNT ? names[step] : "?";
}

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
  s_twdtReport.crashUptimeMs = static_cast<uint32_t>(now * portTICK_PERIOD_MS);
  const uint32_t stepMs = static_cast<uint32_t>((now - g_faultLoopStepTick) * portTICK_PERIOD_MS);
  s_twdtReport.loopStep = (static_cast<uint32_t>(g_faultLoopStep) << 24) |
                          (stepMs < FAULT_STEP_MS_MAX ? stepMs : FAULT_STEP_MS_MAX);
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

static uint32_t faultTwdtReportCheck()
{
  const size_t from = offsetof(FaultTwdtReport, wallUnix);
  return esp_rom_crc32_le(FAULT_TWDT_MAGIC, reinterpret_cast<const uint8_t *>(&s_twdtReport) + from,
                          offsetof(FaultTwdtReport, check) - from);
}

static uint32_t faultCaptureWallUnix();

static void faultTwdtStoreReport()
{
  const uint32_t earlier = s_twdtReport.check == faultTwdtReportCheck() ? s_twdtReport.reboots : 0;
  s_twdtReport.reboots = earlier + 1;
  s_twdtReport.wallUnix = faultCaptureWallUnix();
  memcpy(s_twdtReport.beatAgeMs, s_twdt.beatAgeMs, sizeof(s_twdtReport.beatAgeMs));
  memcpy(s_twdtReport.cpuTask, s_twdt.cpuTask, sizeof(s_twdtReport.cpuTask));
  s_twdtReport.check = faultTwdtReportCheck();
}

/** Heartbeat age per watched task (the stalled one is >= the TWDT timeout), what each core was running, and loopTask's step. */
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
  faultTwdtStoreReport();
  faultCaptureAppendf("[fault] TWDT last beat: loop %s, async_tcp %s, idle0 %s", loopAge, tcpAge, idleAge);
  faultCaptureAppendf("[fault] TWDT running: cpu0 %s, cpu1 %s", s_twdt.cpuTask[0], s_twdt.cpuTask[1]);
  faultCaptureAppendf("[fault] TWDT loop step: %s for %lums", faultLoopStepName(s_twdtReport.loopStep >> 24),
                      static_cast<unsigned long>(s_twdtReport.loopStep & FAULT_STEP_MS_MAX));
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

static uint16_t faultEntryCheck(const FaultCaptureEntry &entry)
{
  uint32_t crc = esp_rom_crc32_le(FAULT_MAGIC, reinterpret_cast<const uint8_t *>(&entry),
                                  offsetof(FaultCaptureEntry, check));
  crc = esp_rom_crc32_le(crc, reinterpret_cast<const uint8_t *>(entry.msg), sizeof(entry.msg));
  return static_cast<uint16_t>(crc ^ (crc >> 16));
}

/** `age` 0 = newest. Caller ensures age < s_fc.count. */
static FaultCaptureEntry *faultEntryByAge(uint16_t age)
{
  return &s_fc.lines[(s_fc.head + FAULT_LINES - 1 - age) % FAULT_LINES];
}

static bool faultRingValid()
{
  if (s_fc.magic != FAULT_MAGIC || s_fc.head >= FAULT_LINES || s_fc.count > FAULT_LINES)
  {
    return false;
  }
  for (uint16_t age = 0; age < s_fc.count; age++)
  {
    const FaultCaptureEntry *entry = faultEntryByAge(age);
    if (entry->check != faultEntryCheck(*entry))
    {
      return false;
    }
  }
  return true;
}

static void faultCaptureEnsureInit()
{
  portENTER_CRITICAL(&s_fcMux);
  if (!s_fcValidated)
  {
    if (!faultRingValid())
    {
      memset(&s_fc, 0, sizeof(s_fc));
      s_fc.magic = FAULT_MAGIC;
    }
    s_fcValidated = true;
  }
  portEXIT_CRITICAL(&s_fcMux);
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
  g_faultLoopTask = xTaskGetCurrentTaskHandle(); // setup() and loop() share a task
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
  FaultCaptureEntry next = {};
  next.uptimeMs = next.lastUptimeMs = millis();
  next.wallUnix = next.lastWallUnix = faultCaptureWallUnix();
  next.count = 1;
  strncpy(next.msg, faultCaptureMessageText(line), FAULT_MSG_MAX - 1);
  next.check = faultEntryCheck(next);

  // Called from loopTask and async_tcp.
  portENTER_CRITICAL(&s_fcMux);
  FaultCaptureEntry *newest = s_fc.count > 0 ? faultEntryByAge(0) : nullptr;
  if (s_fcAppendedThisBoot && newest != nullptr && strcmp(newest->msg, next.msg) == 0)
  {
    newest->lastUptimeMs = next.lastUptimeMs;
    newest->lastWallUnix = next.lastWallUnix;
    if (newest->count < UINT16_MAX)
    {
      newest->count++;
    }
    newest->check = faultEntryCheck(*newest);
  }
  else
  {
    s_fc.lines[s_fc.head] = next;
    s_fc.head = static_cast<uint16_t>((s_fc.head + 1) % FAULT_LINES);
    if (s_fc.count < FAULT_LINES)
    {
      s_fc.count++;
    }
    s_fcAppendedThisBoot = true;
  }
  portEXIT_CRITICAL(&s_fcMux);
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

static void faultAddWallJson(JsonObject obj, const char *unixKey, const char *timeKey, uint32_t wallUnix)
{
  if (wallUnix == 0)
  {
    return;
  }
  obj[unixKey] = wallUnix;
  char wallIso[20] = "";
  faultCaptureFormatWallIso(wallUnix, wallIso, sizeof(wallIso));
  if (wallIso[0] != '\0')
  {
    obj[timeKey] = wallIso;
  }
}

static void faultAddBeatJson(JsonObject obj, const char *key, uint32_t ageMs)
{
  if (ageMs == FAULT_TWDT_AGE_NEVER)
  {
    obj[key] = nullptr;
  }
  else
  {
    obj[key] = ageMs;
  }
}

static void faultAppendTwdtReportJson(JsonObject root)
{
  if (s_twdtReport.check != faultTwdtReportCheck())
  {
    root["lastTaskWdt"] = nullptr;
    return;
  }
  JsonObject wdt = root.createNestedObject("lastTaskWdt");
  wdt["reboots"] = s_twdtReport.reboots;
  wdt["uptimeMs"] = s_twdtReport.crashUptimeMs;
  faultAddWallJson(wdt, "wallUnix", "wallTime", s_twdtReport.wallUnix);
  faultAddBeatJson(wdt, "loopMs", s_twdtReport.beatAgeMs[FAULT_WDT_LOOP]);
  faultAddBeatJson(wdt, "asyncTcpMs", s_twdtReport.beatAgeMs[FAULT_WDT_ASYNC_TCP]);
  faultAddBeatJson(wdt, "idle0Ms", s_twdtReport.beatAgeMs[FAULT_WDT_IDLE0]);
  wdt["cpu0"] = s_twdtReport.cpuTask[0];
  wdt["cpu1"] = s_twdtReport.cpuTask[1];
  wdt["loopStep"] = faultLoopStepName(s_twdtReport.loopStep >> 24);
  wdt["loopStepMs"] = s_twdtReport.loopStep & FAULT_STEP_MS_MAX;
}

void faultCaptureAppendToJson(JsonObject root)
{
  faultCaptureEnsureInit();
  root["deviceUptimeMs"] = millis();
  faultAppendTwdtReportJson(root);
  JsonArray arr = root.createNestedArray("faultLog");
  for (uint16_t i = 0; i < FAULT_LINES; i++)
  {
    FaultCaptureEntry entry; // copied under the lock: async_tcp and loopTask keep appending
    portENTER_CRITICAL(&s_fcMux);
    const bool present = i < s_fc.count;
    if (present)
    {
      entry = *faultEntryByAge(static_cast<uint16_t>(s_fc.count - 1 - i));
    }
    portEXIT_CRITICAL(&s_fcMux);
    if (!present)
    {
      break;
    }
    JsonObject item = arr.createNestedObject();
    item["uptimeMs"] = entry.uptimeMs;
    item["msg"] = entry.msg; // non-const array: ArduinoJson copies it
    faultAddWallJson(item, "wallUnix", "wallTime", entry.wallUnix);
    if (entry.count > 1)
    {
      item["count"] = entry.count;
      item["lastUptimeMs"] = entry.lastUptimeMs;
      faultAddWallJson(item, "lastWallUnix", "lastWallTime", entry.lastWallUnix);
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
  root["lastTaskWdt"] = nullptr;
  root.createNestedArray("faultLog");
  root["lastBridgeIngress"] = "";
}

#endif
