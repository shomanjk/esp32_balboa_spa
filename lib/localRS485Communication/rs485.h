#ifndef RS485_H
#define RS485_H

#include <Arduino.h>
#include <CircularBuffer.hpp>
#include "../../src/main.h"

/** Balboa wire framing: prepend length, append CRC-8 (per protocol), wrap 0x7E … 0x7E. Same as RS485 transmit path. */
void addCRC(CircularBuffer<uint8_t, BALBOA_MESSAGE_SIZE> &data);

#define RS485_WRITE_QUEUE 10
#define RS485_HISTORY_SIZE 60
#define RS485_RAW_CAPTURE_SIZE 256
/** UART RX buffer. The core default (256 B) fills in ~22 ms at 115200 baud, so any longer main-loop
 * stall dropped bus bytes; 1024 B covers ~89 ms. */
#define RS485_RX_BUFFER_SIZE 1024
/** A frame counts as fresh, not backlog left by a main-loop stall, when at most this many bytes were
 * waiting in the UART as its last byte was read (~11 ms of bus time; a stall backlog is far larger). Only fresh status frames trigger
 * a registration (#61). */
#define RS485_FRESH_FRAME_MAX_BACKLOG 128
/** Re-send the Existing Client Response when no Clear To Send has arrived for this long since the last
 * registration or CTS; doubles per attempt up to the max, resets when CTS arrives (#61). */
#define RS485_REGISTER_RETRY_MIN_MS 5000UL
#define RS485_REGISTER_RETRY_MAX_MS 60000UL
/** Health reports NO_CLEAR_TO_SEND once the id is set and no CTS has arrived for this long. */
#define RS485_NO_CTS_HEALTH_MS 30000UL

void rs485Setup();
/** Idempotent UART begin + polarity after Wi‑Fi/OTA; no-op if safe mode or already begun. */
bool rs485EnsureUartBegun();
bool rs485UartBegun();
/** Milliseconds since UART begin, or 0 if not begun. */
uint32_t rs485UartUptimeMs();
/** Valid CRC frames since this boot (RAM; not RTC day counters). */
extern uint32_t rs485ValidFramesSinceBoot;
bool rs485SafeModeActive();
/** Clear safe mode / streak and set retry-pending (main loop calls ensure). */
void rs485RequestRetry();
bool rs485RetryPending();
uint8_t rs485FaultBootStreak();
bool rs485BeginAttemptedFlag();
const char *rs485SafeModeReason();
/** Clear streak after healthy UART uptime; call from loop. */
void rs485BootSafetyTick();
void rs485Loop();
/** After spa id is assigned: restart if no valid RS485 frame for `RUNNING_WDT_TIMEOUT` seconds. */
void rs485CheckSpaSilenceWatchdog();
void rs485ClearToSend();
void rs485SampleHistory();
const char *rs485HealthCode();
int rs485RxGpio();
int rs485TxGpio();
int rs485Baud();
bool rs485AutoTxEnabled();
uint32_t rs485LastCtsMs();
uint32_t rs485CtsCount();
uint32_t rs485NextCtsArmCount();
uint32_t rs485NextCtsFireCount();
/** Existing Client Response frames sent this boot (first registration included). */
uint32_t rs485RegisterAttempts();
/** millis() of the last Existing Client Response, or 0 if none this boot. */
uint32_t rs485LastRegisterMs();
/** Status frames skipped for the first registration because they were UART backlog. */
uint32_t rs485RegisterStaleSkips();
bool rs485ArmFrameOnNextCts(const uint8_t *frame, int length, uint32_t *outArmCount = nullptr);

// void rs485Send(uint8_t *data, int length, boolean addCrc, boolean force = false);
// void rs485Send(CircularBuffer<uint8_t, BALBOA_MESSAGE_SIZE> &data, boolean addCrc, boolean force = false);

extern uint8_t id; // spa id

// Analytics

struct Rs485Stats
{
  uint32_t rawBytesToday;
  uint32_t rawBytesYesterday;
  uint32_t rawBytesNormalToday;
  uint32_t rawBytesNormalYesterday;
  uint32_t rawBytesInvertedToday;
  uint32_t rawBytesInvertedYesterday;
  uint32_t framesToday;
  uint32_t framesYesterday;
  uint32_t messagesToday;
  uint32_t messagesYesterday;
  uint32_t badFormatToday;
  uint32_t badFormatYesterday;
  uint32_t crcToday;
  uint32_t crcYesterday;
  uint32_t lastByteMs;
  uint32_t lastValidFrameMs;
  uint32_t polaritySwitchesToday;
  uint32_t polaritySwitchesYesterday;
  uint8_t polarityInverted;
  uint8_t polarityLocked;
  uint32_t frameMarkersToday;
  uint32_t frameMarkersYesterday;
  uint32_t maxUartAvailableToday;
  uint32_t maxUartAvailableYesterday;
  uint32_t rawCaptureOverflowsToday;
  uint32_t rawCaptureOverflowsYesterday;
  uint32_t magicNumber;
};

extern Rs485Stats rs485Stats;

struct Rs485Snapshot
{
  uint32_t tMs;
  uint32_t rawBytesToday;
  uint32_t rawBytesNormalToday;
  uint32_t rawBytesInvertedToday;
  uint32_t framesToday;
  uint32_t messagesToday;
  uint32_t crcToday;
  uint32_t badFormatToday;
  uint32_t polaritySwitchesToday;
  uint8_t polarityInverted;
  uint8_t polarityLocked;
  uint8_t detectPhase;
  char health[32];
};

int rs485GetHistoryNewestFirst(Rs485Snapshot *out, int maxCount);

struct Rs485RawByte
{
  uint32_t tMs;
  uint16_t gapMs;
  uint8_t value;
  uint8_t polarityInverted;
  uint8_t uartAvailable;
};

int rs485GetRawRecent(Rs485RawByte *out, int maxCount);

struct rs485WriteQueueMessage
{
  char message[BALBOA_MESSAGE_SIZE];
  int length;
};

#endif
