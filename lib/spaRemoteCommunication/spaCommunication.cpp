#include "spaCommunication.h"
#include <Arduino.h>
#include <ArduinoLog.h>
#include <WiFi.h>
#include <CircularBuffer.hpp>
#include <AsyncTCP.h>
#include <esp_task_wdt.h>

#include  <spaUtilities.h>
#include "../../src/main.h"

#define BALBOA_PORT 4257

CircularBuffer<uint8_t, BALBOA_MESSAGE_SIZE> Q_in;

void spaCommunicationSetup()
{

};

// SPA Communication State's

AsyncClient client;

/* TCP delivers the spa gateway's byte stream in arbitrary chunks: one packet can hold several frames or
 * end mid-frame. Reassemble here and queue one complete `7E len … crc 7E` frame per read-queue message,
 * as the RS485 path does, so parsing and bridge forwarding see whole frames. */
static uint8_t remoteRx[4 * BALBOA_MESSAGE_SIZE];
static size_t remoteRxLen = 0;

static void queueRemoteFrame(const uint8_t *frame, size_t frameLen)
{
  SpaReadQueueMessage *messageToSend = new SpaReadQueueMessage;
  messageToSend->length = frameLen;
  memcpy(messageToSend->message, frame, frameLen);
  if (xQueueSend(spaReadQueue, &messageToSend, 0) != pdTRUE)
  {
    Log.error(F("[Comm]: SPA Read Queue full, dropped %s" CR), msgToString(messageToSend->message, messageToSend->length).c_str());
    delete messageToSend;
  }
}

void dataAvailable(void *r, AsyncClient *c, void *buf, size_t len)
{
  const uint8_t *in = static_cast<const uint8_t *>(buf);
  for (size_t i = 0; i < len; i++)
  {
    if (remoteRxLen >= sizeof(remoteRx))
    {
      remoteRxLen = 0; // no valid frame fits in the buffer: resync from the next byte
    }
    remoteRx[remoteRxLen++] = in[i];
  }

  size_t pos = 0;
  while (pos < remoteRxLen)
  {
    if (remoteRx[pos] != 0x7E)
    {
      pos++;
      continue;
    }
    if (remoteRxLen - pos < 2)
    {
      break; // need the length byte
    }
    const size_t frameLen = static_cast<size_t>(remoteRx[pos + 1]) + 2;
    if (remoteRx[pos + 1] < 5 || frameLen > BALBOA_MESSAGE_SIZE)
    {
      pos++; // `7E 7E` between frames, or a stray 0x7E inside data
      continue;
    }
    if (remoteRxLen - pos < frameLen)
    {
      break; // frame not complete yet
    }
    if (remoteRx[pos + frameLen - 1] != 0x7E)
    {
      pos++;
      continue;
    }
    queueRemoteFrame(&remoteRx[pos], frameLen);
    pos += frameLen;
  }
  if (pos > 0)
  {
    memmove(remoteRx, remoteRx + pos, remoteRxLen - pos);
    remoteRxLen -= pos;
  }
}

unsigned long lastConnectTime = 0;

bool spaCommunicationLoop(IPAddress spaIP)
{
  if (!client.connected() && lastConnectTime < millis())
  {
    Log.verbose(F("[Comm]: Connecting to Spa %p" CR), spaIP);
    client.connect(spaIP, BALBOA_PORT);
    lastConnectTime = millis() + 5000;

    esp_task_wdt_init(RUNNING_WDT_TIMEOUT, true);
    client.onData(dataAvailable);
    client.onDisconnect([](void *r, AsyncClient *c)
                        {
                          remoteRxLen = 0; // drop any partial frame from the old connection
                          Log.verbose(F("[Comm]: Disconnected from Spa" CR)); });
    client.onConnect([](void *r, AsyncClient *c)
                     { Log.verbose(F("[Comm]: Connected to Spa %p" CR), c->remoteIP()); });
    client.onTimeout([](void *r, AsyncClient *c, uint32_t time)
                     { Log.verbose(F("[Comm]: Timeout from Spa" CR)); });
    client.onError([](void *r, AsyncClient *c, int8_t error)
                   { Log.verbose(F("[Comm]: Error from Spa %d" CR), error); });
    yield();
  }
  else if (client.connected() && uxQueueMessagesWaiting(spaWriteQueue) > 0)
  {
    SpaWriteQueueMessage *messageToSend;
    if (xQueueReceive(spaWriteQueue, &messageToSend, 0) == pdTRUE)
    {
      Log.verbose(F("[Comm]: Sending data to Spa %s" CR), msgToString(messageToSend->message, messageToSend->length).c_str());
      client.add(reinterpret_cast<const char *>(messageToSend->message), messageToSend->length);
      client.send();
      // client.write(messageToSend.message, messageToSend.length);
    }
    delete messageToSend;
  }
  else
  {
    // Log.verbose(F("[Comm]: No messages in Write Queue, and client not connected. %d" CR), client.connected());
  }

  // lastConnectTime is 5000,  millis is 4000 - return true
  // lastConnectTime is 5000,  millis is 6000 - return client.connected()
  // lastConnectTime is 0,  millis is 6000 - return client.connected()

  return (lastConnectTime > millis() ? true : client.connected());
};

void spaCommunicationEnd()
{
  Log.verbose(F("[Comm]: spaCommunicationEnd()" CR));
  if (client.connected())
  {
    client.close();
    client.free();
  }
};