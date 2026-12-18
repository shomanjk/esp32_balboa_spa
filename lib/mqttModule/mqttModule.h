#ifndef MQTT_MODULE_H
#define MQTT_MODULE_H

#include <PubSubClient.h>
#include <WiFi.h> // Add this line to include the WiFi library

#include <faultWdtWatch.h>

#include "../../src/config.h" // Default passwords and SSID

#ifndef MQTT_SERVER
#warning "MQTT_SERVER not defined, please define in config.h"
#define MQTT_SERVER "mqtt.local"
#endif

#ifndef MQTT_PORT
#warning "MQTT_PORT not defined, please define in config.h"
#define MQTT_PORT 1883
#endif

#ifndef BROKER_LOGIN
#warning "BROKER_LOGIN not defined, please define in config.h"
#define BROKER_LOGIN ""
#endif

#ifndef BROKER_PASS
#warning "BROKER_LOGIN not defined, please define in config.h"
#define BROKER_PASS ""
#endif

/** Home Assistant MQTT Discovery (retained homeassistant/.../config). Set to 0 in config.h to disable. */
#ifndef MQTT_HA_DISCOVERY
#define MQTT_HA_DISCOVERY 1
#endif

#ifndef MQTT_DISCOVERY_PREFIX
#define MQTT_DISCOVERY_PREFIX "homeassistant"
#endif

/** Static unit for HA temperature sensors (see README); tub °C vs °F is not auto-detected in discovery. */
#ifndef MQTT_HA_TEMP_UNIT
#define MQTT_HA_TEMP_UNIT "\xC2\xB0" "F"
#endif

#define publishDebug(...) mqtt.publish((mqttTopic + "debug/message").c_str(), __VA_ARGS__);
#define publishError(...) mqtt.publish((mqttTopic + "debug/error").c_str(), __VA_ARGS__);
#define publishNodeStatus(topic, ...) mqtt.publish((mqttTopic + "node/" + topic).c_str(), __VA_ARGS__);

extern String mqttTopic;
extern unsigned long mqttLastReconnectAttempt;

/**
 * WiFiClient that remembers how many bytes its last write was asked to send and how many it sent,
 * so SpaMqttClient can tell a send that sent nothing from one that sent part of a packet.
 */
class SpaMqttNetClient : public WiFiClient
{
public:
  using WiFiClient::write;
  size_t write(const uint8_t *buf, size_t size) override
  {
    lastWriteBuf_ = buf;
    lastWriteRequested_ = size;
    lastWriteSent_ = WiFiClient::write(buf, size);
    return lastWriteSent_;
  }
  void clearLastWrite()
  {
    lastWriteBuf_ = nullptr;
    lastWriteRequested_ = 0;
    lastWriteSent_ = 0;
  }
  /** Start of the last write's data; valid only until the caller's buffer changes. */
  const uint8_t *lastWriteBuf() const { return lastWriteBuf_; }
  size_t lastWriteRequested() const { return lastWriteRequested_; }
  size_t lastWriteSent() const { return lastWriteSent_; }

private:
  const uint8_t *lastWriteBuf_ = nullptr;
  size_t lastWriteRequested_ = 0;
  size_t lastWriteSent_ = 0;
};

/**
 * PubSubClient that marks its blocking calls for the task-watchdog report (faultWdtWatch.h) and
 * limits how long a stalled Wi-Fi link can block the main loop.
 *
 * WiFiClient::write waits up to 10 s for buffer space, then returns how many bytes it sent and
 * leaves the socket open. Without a limit, every publish of a status update (about 50) waited
 * again and the update passed the 60 s task watchdog. On a failed send, keep the connection and
 * skip the rest of this main-loop pass, so a short Wi-Fi stall costs no reconnect and Home
 * Assistant does not see the gateway go offline. If part of the packet went out, the unsent tail
 * is kept and written first at the next startSendPass(), before anything else, so the MQTT stream
 * stays intact.
 *
 * Close the socket instead when the next pass stalls again (tail not finished, or another failed
 * send before one succeeds), the socket has failed, or a retained message that is only sent on
 * connect or change (discovery config, filter settings; not the periodic node/state) would be lost. The broker then publishes the will (node/state OFF), and
 * mqttModuleLoop() reconnects and republishes the retained topics.
 */
class SpaMqttClient : public PubSubClient
{
public:
  explicit SpaMqttClient(SpaMqttNetClient &net) : PubSubClient(net), net_(net) {}

  boolean publish(const char *topic, const char *payload);
  boolean publish(const char *topic, const char *payload, boolean retained);
  boolean publish(const char *topic, const uint8_t *payload, unsigned int plength);
  boolean publish(const char *topic, const uint8_t *payload, unsigned int plength, boolean retained);
  template <typename... Args>
  boolean connect(Args... args)
  {
    FaultLoopStepScope step(FAULT_STEP_MQTT_CONNECT);
    clearPendingTail();
    stalled_ = false;
    skipThisPass_ = false;
    return PubSubClient::connect(args...);
  }

  /**
   * Call once per main-loop pass, before publishing: finishes a packet left half-sent by a stall
   * (or drops the connection if it still cannot), then allows publishing again.
   */
  void startSendPass();

  /** PubSubClient::loop(), except it does not write while a packet is half-sent. */
  boolean loop();

  /** Connections closed since boot after a failed send. */
  uint32_t sendFailDrops() const { return sendFailDrops_; }
  /** Sends that stalled without sending anything and kept the connection, since boot. */
  uint32_t sendStalls() const { return sendStalls_; }
  /** Publishes skipped since boot because an earlier send in the same pass stalled. */
  uint32_t sendStallSkips() const { return sendStallSkips_; }
  /** Half-sent packets finished on the next pass without dropping the connection, since boot. */
  uint32_t sendTailsFinished() const { return sendTailsFinished_; }

private:
  boolean dropConnection(const char *topic, const char *why);
  void clearPendingTail();

  SpaMqttNetClient &net_;
  uint8_t *pendingTail_ = nullptr; // unsent end of a half-sent packet
  size_t pendingTailLen_ = 0;
  bool stalled_ = false;      // a send stalled and none has succeeded since
  bool skipThisPass_ = false; // skip publishes until startSendPass()
  uint32_t sendFailDrops_ = 0;
  uint32_t sendStalls_ = 0;
  uint32_t sendStallSkips_ = 0;
  uint32_t sendTailsFinished_ = 0;
};

extern SpaMqttNetClient wifiClient;
extern SpaMqttClient mqtt;

void mqttModuleSetup();
void mqttModuleLoop();

#endif