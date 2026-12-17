#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <AsyncTCP.h>
#include <ArduinoLog.h>

#include  <spaUtilities.h>
#include <mqttModule.h>
#include <rs485.h>
#include <cacheRead.h>
#include <faultCapture.h>
#include <faultWdtWatch.h>
#include <diagBridgeLog.h>
#include <wifiModule.h>

#include "bridge.h"
#include "spaMessage.h"
#include "balboa.h"

#define publishBridge(...) mqtt.publish((mqttTopic + "bridge/msg").c_str(), __VA_ARGS__)

// Local functions

void clientDataAvailable(void *r, AsyncClient *c, void *buf, size_t len);

CircularBuffer<uint8_t, BALBOA_MESSAGE_SIZE> Q_out;

uint8_t message[BALBOA_MESSAGE_SIZE];

AsyncServer bridge(BALBOA_PORT);          // Port number for the server
AsyncClient *clients[MAX_BRIDGE_CLIENTS]; // Array to hold the clients
/** Last known IPv4 for each slot (`clients[i]`); AsyncTCP often reports `0.0.0.0` in teardown callbacks. */
static char bridgeClientRip[MAX_BRIDGE_CLIENTS][40];
WiFiUDP Discovery;

char packetBuffer[255]; // buffer to hold incoming packet
char replyBuffer[30];

bool bridgeStarted = false;
static uint32_t bridgeIngressSequence = 0;

static void bridgeStoreClientRip(int slot, AsyncClient *client)
{
  if (slot < 0 || slot >= MAX_BRIDGE_CLIENTS || client == nullptr)
  {
    return;
  }
  const String rip = client->remoteIP().toString();
  strncpy(bridgeClientRip[slot], rip.c_str(), sizeof(bridgeClientRip[slot]) - 1);
  bridgeClientRip[slot][sizeof(bridgeClientRip[slot]) - 1] = '\0';
}

static String bridgeRipForSlot(int slot, AsyncClient *c)
{
  if (slot >= 0 && slot < MAX_BRIDGE_CLIENTS && bridgeClientRip[slot][0] != '\0')
  {
    return String(bridgeClientRip[slot]);
  }
  return c != nullptr ? c->remoteIP().toString() : String("0.0.0.0");
}

/** Resolve stored IP when only `AsyncClient *` is available (e.g. ingress path). */
static String bridgeRipForClient(AsyncClient *c)
{
  if (c == nullptr)
  {
    return String("0.0.0.0");
  }
  for (int i = 0; i < MAX_BRIDGE_CLIENTS; i++)
  {
    if (clients[i] == c)
    {
      return bridgeRipForSlot(i, c);
    }
  }
  return c->remoteIP().toString();
}

static bool bridgeAnyClientConnected()
{
  for (int i = 0; i < MAX_BRIDGE_CLIENTS; i++)
  {
    if (clients[i] && clients[i]->connected())
    {
      return true;
    }
  }
  return false;
}

/**
 * Module Identification response (`0x94`) as a Balboa Wi-Fi module would send it, using this gateway's
 * Balboa-style MAC (`00:15:27` + identity MAC bytes 3..5) so every gateway reports a unique MAC.
 * Layout unchanged from the previous hardcoded frame: `0A BF 94 02 14 80`, MAC (6), 7 zero bytes,
 * EUI-64-style MAC (`00 15 27 FF FF` + MAC[3..5]); length, CRC and SOF/EOF added by `addCRC`.
 */
static void bridgeBuildModuleIdentificationResponse(CircularBuffer<uint8_t, BALBOA_MESSAGE_SIZE> &out)
{
  uint8_t mac[6];
  gatewayBalboaMacBytes(mac);
  out.clear();
  const uint8_t head[] = {0x0A, 0xBF, 0x94, 0x02, 0x14, 0x80};
  for (uint8_t b : head)
    out.push(b);
  for (uint8_t b : mac)
    out.push(b);
  for (int i = 0; i < 7; i++)
    out.push(0x00);
  out.push(mac[0]);
  out.push(mac[1]);
  out.push(mac[2]);
  out.push(0xFF);
  out.push(0xFF);
  out.push(mac[3]);
  out.push(mac[4]);
  out.push(mac[5]);
  addCRC(out);
}

/**
 * Open the TCP listener on port 4257 at boot, before Wi-Fi has an address. Home Assistant's Balboa
 * integration connects the moment it sees the gateway's DHCP request and does not retry; starting the
 * listener from the loop after Wi-Fi reported connected lost that race (connection refused).
 */
static void bridgeStartTcpListener()
{
  bridge.onClient([](void *arg, AsyncClient *client) { // On new client
#if defined(DIAG_FAULT_CAPTURE)
    {
      const String rip = client->remoteIP().toString();
      Log.warning(F("[Bridge]: New Client Connected %s" CR), rip.c_str());
      faultCaptureAppendf("[fault] bridge new_client ip=%s", rip.c_str());
    }
#else
    Log.verbose(F("[Bridge]: New Client Connected %s" CR), client->remoteIP().toString().c_str());
#endif
    bool added = false;
    for (int i = 0; i < MAX_BRIDGE_CLIENTS; i++)
    {
      if (clients[i] == nullptr || !clients[i]->connected())
      {
        clients[i] = client;
        bridgeStoreClientRip(i, client);
        const int slot = i;
        publishDebug(("Bridge Client Connected (" + String(i) + ") " + String(bridgeClientRip[slot])).c_str());
        added = true;
        clients[i]->onData(clientDataAvailable);
        clients[i]->onDisconnect([slot](void *r, AsyncClient *c) {
          const String rip = bridgeRipForSlot(slot, c);
#if defined(DIAG_FAULT_CAPTURE)
          Log.warning(F("[Bridge]: Disconnected from Spa %s" CR), rip.c_str());
          faultCaptureAppendf("[fault] bridge disconnect ip=%s", rip.c_str());
#else
          Log.verbose(F("[Bridge]: Disconnected from Spa %s" CR), rip.c_str());
#endif
          publishDebug(("Bridge Client Disconnected (" + String(slot) + ") " + rip).c_str());
          if (!bridgeAnyClientConnected())
          {
            Log.notice(F("[Bridge]: bridge/out idle — no TCP client connected" CR));
          }
        });
        clients[i]->onConnect([slot](void *r, AsyncClient *c) {
#if defined(DIAG_FAULT_CAPTURE)
          const String rip = bridgeRipForSlot(slot, c);
          Log.warning(F("[Bridge]: Connected to Spa %s" CR), rip.c_str());
          faultCaptureAppendf("[fault] bridge tcp_connect ip=%s", rip.c_str());
#else
          const String rip = bridgeRipForSlot(slot, c);
          Log.verbose(F("[Bridge]: Connected to Spa %s" CR), rip.c_str());
#endif
        });
        clients[i]->onTimeout([slot](void *r, AsyncClient *c, uint32_t time) {
#if defined(DIAG_FAULT_CAPTURE)
          const String rip = bridgeRipForSlot(slot, c);
          Log.warning(F("[Bridge]: Timeout from Spa %s ms=%u" CR), rip.c_str(), static_cast<unsigned long>(time));
          faultCaptureAppendf("[fault] bridge timeout ip=%s", rip.c_str());
#else
          const String rip = bridgeRipForSlot(slot, c);
          Log.verbose(F("[Bridge]: Timeout from Spa %s ms=%u" CR), rip.c_str(), static_cast<unsigned long>(time));
#endif
        });
        clients[i]->onError([slot](void *r, AsyncClient *c, int8_t error) {
#if defined(DIAG_FAULT_CAPTURE)
          const String rip = bridgeRipForSlot(slot, c);
          Log.warning(F("[Bridge]: Error from Spa %s err=%d" CR), rip.c_str(), static_cast<int>(error));
          faultCaptureAppendf("[fault] bridge tcp_error ip=%s err=%d", rip.c_str(), static_cast<int>(error));
#else
          const String rip = bridgeRipForSlot(slot, c);
          Log.verbose(F("[Bridge]: Error from Spa %s err=%d" CR), rip.c_str(), static_cast<int>(error));
#endif
        });
        break;
      }
    }

    if (!added)
    {
      publishError(("Bridge Client not Connected - no slots " + client->remoteIP().toString()).c_str());
#if defined(DIAG_FAULT_CAPTURE)
      {
        const String rip = client->remoteIP().toString();
        Log.warning(F("[Bridge]: no slots for client %s" CR), rip.c_str());
        faultCaptureAppendf("[fault] bridge no_slots ip=%s", rip.c_str());
      }
#endif
      client->close();
    }
  },
                  NULL); // We don't need to pass any arguments to the callback
  bridge.begin();
}

void bridgeSetup()
{
  uint8_t mac[6];
  gatewayBalboaMacBytes(mac);
  snprintf(replyBuffer, sizeof(replyBuffer), "BWGSPA\r\n%02X-%02X-%02X-%02X-%02X-%02X\r\n",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  //  bridge.setNoDelay(true);
  bridgeStartTcpListener();
  Log.verbose(F("[Bridge]: Setup complete, listening on TCP %d" CR), BALBOA_PORT);
};

void bridgeLoop()
{
  FaultLoopStepScope step(FAULT_STEP_BRIDGE);

  if (!bridgeStarted && WiFi.status() == WL_CONNECTED)
  {
    bridgeStarted = true;
    Log.verbose(F("[Bridge]: Begin @ %p" CR), WiFi.localIP());
#ifdef LOCAL_CONNECT
    Discovery.begin(BALBOA_UDP_DISCOVERY_PORT);
#endif
  }
  /*
  // Handle data from connected clients
  for (int i = 0; i < MAX_BRIDGE_CLIENTS; i++)
  {
    if (clients[i]->connected())
    {
      if (!clients[i]->connected())
      {
        // Client disconnected
        publishDebug(("Client Disconnected (" + String(i) + ") " + clients[i]->remoteIP().toString()).c_str());
        clients[i]->stop();
      }
    }
  }*/

#ifdef LOCAL_CONNECT
  // Check for UDP Discovery
  int packetSize = Discovery.parsePacket();
  if (packetSize)
  {
    // receive incoming UDP packets
    Discovery.read(packetBuffer, 255);
    Discovery.beginPacket(Discovery.remoteIP(), Discovery.remotePort());
    Discovery.write((const uint8_t *)replyBuffer, strlen(replyBuffer));
    Discovery.endPacket();
    mqtt.publish((mqttTopic + "bridge/udpMsg").c_str(), packetBuffer);
  }
#endif
};

void clientDataAvailable(void *r, AsyncClient *client, void *buffer, size_t length)
{
  // Log.verbose(F("[Comm]: Data Available %x, %d" CR), String((char *)buf).substring(0, len).c_str(), len);

  if (length > 0 && length <= BALBOA_MESSAGE_SIZE)
  {
    u_int8_t *message = (u_int8_t *)buffer;
    const uint32_t ingressId = ++bridgeIngressSequence;
    const unsigned long ingressMs = millis();
    const String ingressStr = msgToString(message, length);
#if defined(DIAG_FAULT_CAPTURE)
    faultCaptureSetLastBridgeIngress(ingressStr.c_str());
#endif
    Log.verbose(F("[Bridge]: bridge/in %s" CR), ingressStr.c_str());
    BRIDGE_LOG_NOISY(F("[BridgeDiag]: ingress=%u ms=%u len=%u from=%s frame=%s" CR),
                     ingressId,
                     ingressMs,
                     static_cast<unsigned int>(length),
                     bridgeRipForClient(client).c_str(),
                     ingressStr.c_str());
    mqtt.publish((mqttTopic + "bridge/in").c_str(), ingressStr.c_str());
    // The bridge always presents as Wi-Fi module 0x0A, even before the RS485 channel id is assigned.
    if (length >= 5 && message[2] == WIFI_MODULE_ID && message[4] == 0x04)
    {
      BRIDGE_LOG_NOISY(F("[BridgeDiag]: ingress=%u handled=wifi_module_configuration" CR), ingressId);
      bridgeBuildModuleIdentificationResponse(Q_out);
      bridgeSend(Q_out);
      Q_out.clear();
    }
    else
    {
      //  P_in.clear();
      publishBridge((String(length) + " Msg Received").c_str());
      BRIDGE_LOG_NOISY(F("[BridgeDiag]: ingress=%u forwarding=cacheRead" CR), ingressId);
      cacheRead(message, length);
    }
  }
  else
  {
    publishBridge("No Msg Received");
  }
};

void bridgeSend(CircularBuffer<uint8_t, BALBOA_MESSAGE_SIZE> &data)
{
  FaultLoopStepScope step(FAULT_STEP_BRIDGE_SEND);
  bool sent = false;
  for (int i = 0; i < MAX_BRIDGE_CLIENTS; i++)
  {
    if (clients[i] && clients[i]->connected())
    {
      sent = true;

      const String ripOut = bridgeRipForSlot(i, clients[i]);
      Log.verbose(F("[Bridge]: before bridge/out %s - %s" CR), ripOut.c_str(), msgToString(data).c_str());
      uint8_t output[BALBOA_MESSAGE_SIZE];
      data.copyToArray(output);
      clients[i]->add(reinterpret_cast<const char *>(output), data.size());
      if (!clients[i]->send())
      {
        Log.error(F("[Bridge]: Error sending to client %s - %s" CR), ripOut.c_str(), msgToString(data).c_str());
#if defined(DIAG_FAULT_CAPTURE)
        faultCaptureAppendf("[fault] bridge send_fail ip=%s", ripOut.c_str());
#endif
      };

      // Log.verbose(F("[Bridge]: after bridge/out %p - %s" CR), clients[i]->remoteIP(), msgToString(data).c_str());
    }
    else
    {
    }
  }
  if (sent)
  {
    Log.verbose(F("[Bridge]: bridge/out %s" CR), msgToString(data).c_str());
    mqtt.publish((mqttTopic + "bridge/out").c_str(), msgToString(data).c_str());
  }
  data.clear();
};

void bridgeSend(uint8_t *message, int length)
{
  FaultLoopStepScope step(FAULT_STEP_BRIDGE_SEND);
  bool sent = false;
  for (int i = 0; i < MAX_BRIDGE_CLIENTS; i++)
  {
    if (clients[i] && clients[i]->connected())
    {
      sent = true;
      const String ripOut = bridgeRipForSlot(i, clients[i]);
      Log.verbose(F("[Bridge]: before bridge/out %s - %s" CR), ripOut.c_str(), msgToString(message, length).c_str());
      clients[i]->add(reinterpret_cast<const char *>(message), length);
      if (!clients[i]->send())
      {
        Log.error(F("[Bridge]: Error sending to client %s - %s" CR), ripOut.c_str(), msgToString(message, length).c_str());
#if defined(DIAG_FAULT_CAPTURE)
        faultCaptureAppendf("[fault] bridge send_fail ip=%s", ripOut.c_str());
#endif
      };
      // Log.verbose(F("[Bridge]: after bridge/out %p - %s" CR), clients[i]->remoteIP(), msgToString(message, length).c_str());
    }
  }
  if (sent)
  {
    // Log.verbose(F("[Bridge]: bridge/out %s" CR), msgToString(message, length).c_str());
    mqtt.publish((mqttTopic + "bridge/out").c_str(), msgToString(message, length).c_str());
  }
};