
/*
 * LoRaBridge ESP8266 + RFM95 + MQTT + OTA
 * Mailbox integration with RadioHead-compatible binary framing.
 */

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <WiFiManager.h>
#include <ArduinoOTA.h>
#include <PubSubClient.h>
#include <RadioLib.h>
#include <ArduinoJson.h>

// ---------- Configuration ----------

const char* OTAhost = "LoraMqttBridgeA";
const char* MQTT_SERVER = "192.168.1.11";
const uint16_t MQTT_PORT = 1883;

// Enter your own credentials here.
const char* MQTT_USER = "alibabba";
const char* MQTT_PASSWORD = "sesamopenu";

const char* MQTT_CLIENT_ID = "LoRaBridgeA";
const char* TOPIC_TX = "lorabridge/tx";
const char* TOPIC_RX_PREFIX = "lorabridge/rx/";
const char* TOPIC_ACK_PREFIX = "lorabridge/ack/";
const char* TOPIC_STATUS = "lorabridge/status";
const char* WIFI_AP_NAME = "LoRaBridge-Setup";

SX1276 radio = new Module(15, 5, 4, RADIOLIB_NC);

ConfigLoRa_t config;

const size_t MAX_LORA_PACKET = 240;
const uint32_t LORA_RX_TIMEOUT_MS = 1000;
const uint8_t MAX_TX_ATTEMPTS = 3;
const uint32_t ACK_TIMEOUT_MS = 5000;

const unsigned long WIFI_RETRY_INTERVAL = 10000;
const unsigned long MQTT_RETRY_INTERVAL = 5000;

// ---------- Globals ----------

WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);
WiFiManager wifiManager;

unsigned long lastWiFiAttempt = 0;
unsigned long lastMQTTAttempt = 0;

bool otaInProgress = false;
bool radioReady = false;
bool commandPending = false;

String activePacket;
String activeDestination;

uint32_t activeCommandId = 0;
uint8_t txAttempts = 0;
unsigned long nextAttemptAt = 0;

// ---------- Helpers ----------

void debug(const String& s) {
  Serial.println(s);
}

bool validNodeName(const char* node) {
  if (!node) return false;

  size_t len = strlen(node);
  if (!len || len > 32) return false;

  for (size_t i = 0; i < len; ++i) {
    char c = node[i];

    if (!(
      (c >= 'a' && c <= 'z') ||
      (c >= 'A' && c <= 'Z') ||
      (c >= '0' && c <= '9') ||
      c == '_' || c == '-'
    )) {
      return false;
    }
  }

  return true;
}

void publishCommandStatus(
  const String& node,
  uint32_t id,
  const char* status,
  uint8_t attempts
) {
  if (!mqtt.connected()) return;

  JsonDocument doc;

  doc["id"] = id;
  doc["to"] = node;
  doc["status"] = status;
  doc["attempts"] = attempts;

  String payload;
  serializeJson(doc, payload);

  String topic = String(TOPIC_ACK_PREFIX) + node;

  if (!mqtt.publish(topic.c_str(), payload.c_str(), false)) {
    debug("[MQTT] Command status publish failed");
  }
}

// ---------- WiFi ----------

void setupWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.hostname(OTAhost);
  WiFi.setAutoReconnect(true);

  debug("Starting WiFiManager...");

  if (!wifiManager.autoConnect(WIFI_AP_NAME)) {
    ESP.restart();
  }

  debug("WiFi connected: " + WiFi.localIP().toString());
}

void maintainWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;

  if (millis() - lastWiFiAttempt < WIFI_RETRY_INTERVAL) {
    return;
  }

  lastWiFiAttempt = millis();
  WiFi.reconnect();
}

// ---------- OTA ----------

void setup_OTA() {
  ArduinoOTA.setHostname(OTAhost);

  ArduinoOTA.onStart([]() {
    otaInProgress = true;
    mqtt.disconnect();
    radio.sleep();
    debug("OTA started");
  });

  ArduinoOTA.onEnd([]() {
    debug("OTA complete");
  });

  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    if (total) {
      Serial.printf("OTA: %u%%\r", (progress * 100) / total);
    }
  });

  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("OTA error: %u\n", error);
    ESP.restart();
  });

  ArduinoOTA.begin();
}

// ---------- MQTT ----------

void mqttCallback(
  char* topic,
  byte* payload,
  unsigned int length
) {
  if (otaInProgress || String(topic) != TOPIC_TX) return;
  if (!length || length > MAX_LORA_PACKET) return;

  String packet;
  packet.reserve(length);

  for (unsigned int i = 0; i < length; ++i) {
    packet += (char)payload[i];
  }

  JsonDocument doc;

  if (deserializeJson(doc, packet)) {
    debug("[MQTT] Invalid JSON");
    return;
  }

  const char* destination = doc["to"];

  if (!validNodeName(destination) ||
      !doc["id"].is<uint32_t>()) {
    debug("[MQTT] Invalid destination or ID");
    return;
  }

  uint32_t id = doc["id"].as<uint32_t>();

  if (commandPending) {
    publishCommandStatus(
      String(destination), id, "busy", 0
    );
    return;
  }

  activePacket = packet;
  activeDestination = String(destination);
  activeCommandId = id;

  txAttempts = 0;
  nextAttemptAt = 0;
  commandPending = true;

  publishCommandStatus(
    activeDestination,
    activeCommandId,
    "queued",
    0
  );

  debug("[COMMAND] Queued: " + activePacket);
}

void connectMQTT() {
  if (WiFi.status() != WL_CONNECTED || mqtt.connected()) {
    return;
  }

  if (millis() - lastMQTTAttempt < MQTT_RETRY_INTERVAL) {
    return;
  }

  lastMQTTAttempt = millis();

  bool ok;

  if (strlen(MQTT_USER)) {
    ok = mqtt.connect(
      MQTT_CLIENT_ID,
      MQTT_USER,
      MQTT_PASSWORD,
      TOPIC_STATUS,
      0,
      true,
      "offline"
    );
  } else {
    ok = mqtt.connect(
      MQTT_CLIENT_ID,
      TOPIC_STATUS,
      0,
      true,
      "offline"
    );
  }

  if (ok) {
    mqtt.publish(TOPIC_STATUS, "online", true);
    mqtt.subscribe(TOPIC_TX);
    debug("[MQTT] Connected");
  } else {
    debug("[MQTT] Connect failed: " + String(mqtt.state()));
  }
}

// ---------- MQTT -> LoRa ----------

void transmitPendingCommand() {
  if (!commandPending || otaInProgress || !radioReady) {
    return;
  }

  ++txAttempts;

  debug(
    "[TX] Attempt " + String(txAttempts) +
    ": " + activePacket
  );

  int16_t result = radio.transmit(activePacket);

  debug("[TX] Result: " + String(result));

  nextAttemptAt = millis() + ACK_TIMEOUT_MS;
}

void processPendingCommand() {
  if (!commandPending || otaInProgress) return;

  if (!txAttempts) {
    transmitPendingCommand();
    return;
  }

  if ((int32_t)(millis() - nextAttemptAt) < 0) {
    return;
  }

  if (txAttempts >= MAX_TX_ATTEMPTS) {
    publishCommandStatus(
      activeDestination,
      activeCommandId,
      "timeout",
      txAttempts
    );

    commandPending = false;
    activePacket = "";
    activeDestination = "";
    return;
  }

  transmitPendingCommand();
}

// ---------- ACK processing ----------

void processAck(JsonDocument& doc, const String& packet) {
  const char* from = doc["from"];
  const char* destination = doc["to"];

  if (!validNodeName(from) ||
      !doc["id"].is<uint32_t>() ||
      !destination ||
      strcmp(destination, "bridge")) {
    return;
  }

  uint32_t id = doc["id"].as<uint32_t>();

  debug("[ACK] " + packet);

  JsonDocument clean;

  clean["type"] = "ack";
  clean["id"] = id;
  clean["from"] = from;
  clean["status"] = doc["status"] | "accepted";

  String payload;
  String topic = String(TOPIC_ACK_PREFIX) + from;

  serializeJson(clean, payload);

  if (mqtt.connected()) {
    mqtt.publish(topic.c_str(), payload.c_str(), false);
  }

  if (commandPending &&
      id == activeCommandId &&
      String(from) == activeDestination) {

    commandPending = false;
    activePacket = "";
    activeDestination = "";
    txAttempts = 0;
    nextAttemptAt = 0;

    debug("[ACK] Matching command ACK; retries cancelled");
  }
}

// ---------- Mailbox duplicate cache ----------

const uint8_t MAILBOX_CACHE_SIZE = 16;

uint32_t mailboxIds[MAILBOX_CACHE_SIZE] = {};
uint8_t mailboxCacheIndex = 0;

bool mailboxMessageSeen(uint32_t id) {
  for (uint8_t i = 0; i < MAILBOX_CACHE_SIZE; ++i) {
    if (mailboxIds[i] == id) return true;
  }

  return false;
}

void rememberMailboxMessage(uint32_t id) {
  mailboxIds[mailboxCacheIndex] = id;

  mailboxCacheIndex =
    (mailboxCacheIndex + 1) % MAILBOX_CACHE_SIZE;
}

// ---------- RadioHead ACK ----------

int16_t sendRadioHeadMailboxAck(const String& json);

// ---------- Mailbox message processing ----------

void processMailboxMessage(
  JsonDocument& doc,
  bool radioHeadMailbox
) {
  const char* from = doc["from"] | "";
  const char* origin = doc["origin"] | "";
  const char* to = doc["to"] | "";
  const char* cmd = doc["cmd"] | "";

  if (
    strcmp(from, "mailbox") ||
    strcmp(origin, "mailbox") ||
    strcmp(to, "bridge") ||
    (
      strcmp(cmd, "mail") &&
      strcmp(cmd, "open_door") &&
      strcmp(cmd, "heartbeat")
    )
  ) {
    debug("[MAILBOX] Invalid addressing/command");
    return;
  }

  if (
    !doc["id"].is<uint32_t>() ||
    !doc["count"].is<uint8_t>() ||
    doc["battery_mv"].is<int32_t>()
  ) {
    debug("[MAILBOX] Invalid ID/count/battery");
    return;
  }

  uint32_t id = doc["id"].as<uint32_t>();

  if (!id) return;

  JsonArray path = doc["path"].as<JsonArray>();

  if (
    path.isNull() ||
    path.size() < 1 ||
    path.size() > 6 ||
    path[0].as<String>() != "mailbox"
  ) {
    debug("[MAILBOX] Invalid path");
    return;
  }

  for (JsonVariant item : path) {
    if (!validNodeName(item.as<const char*>())) {
      debug("[MAILBOX] Invalid path node");
      return;
    }
  }

  if (!mailboxMessageSeen(id)) {
    // Handle mailbox door-opening request.
    if (!strcmp(cmd, "open_door")) {
      const char* doorTopic = "domoticz/out";
      const char* doorPayload = "{\"idx\":12,\"nvalue\":1}";

      debug("[MAILBOX] Open door request received");

      if (!mqtt.publish(doorTopic, doorPayload, false)) {
        debug("[MAILBOX] Domoticz publish failed; no ACK");
        return;
      }

      debug("[MAILBOX] Domoticz door command published");
    }    
    if (!mqtt.connected()) {
      debug("[MAILBOX] MQTT offline; no ACK");
      return;
    }

    String topic = String(TOPIC_RX_PREFIX) + "mailbox";
    String payload;

    serializeJson(doc, payload);

    if (!mqtt.publish(topic.c_str(), payload.c_str(), false)) {
      debug("[MAILBOX] MQTT publish failed; no ACK");
      return;
    }

    rememberMailboxMessage(id);

    debug("[MAILBOX] Published: " + payload);
  } else {
    debug("[MAILBOX] Duplicate; MQTT publish skipped");
  }

  JsonDocument ack;

  ack["type"] = "ack";
  ack["id"] = id;
  ack["from"] = "bridge";
  ack["to"] = "mailbox";
  ack["origin"] = "mailbox";
  ack["status"] = "accepted";

  JsonArray ackPath = ack["path"].to<JsonArray>();

  for (JsonVariant item : path) {
    ackPath.add(item.as<const char*>());
  }

  ack["ackPos"] = (int)ackPath.size() - 1;

  String ackPayload;
  serializeJson(ack, ackPayload);

  debug("[MAILBOX] ACK TX: " + ackPayload);

  int16_t result;

  if (radioHeadMailbox) {
    result = sendRadioHeadMailboxAck(ackPayload);
  } else {
    result = radio.transmit(ackPayload);
  }

  debug("[MAILBOX] ACK result: " + String(result));
}

// ---------- RadioHead packet framing ----------

bool extractRadioHeadMailbox(
  const String& raw,
  String& json
) {
  if (
    raw.length() < 6 ||
    (uint8_t)raw[0] != 0xFF ||
    (uint8_t)raw[1] != 0xFF ||
    (uint8_t)raw[2] != 0x00 ||
    (uint8_t)raw[3] != 0x00 ||
    raw[4] != '{'
  ) {
    return false;
  }

  json = raw.substring(4);

  JsonDocument probe;

  if (deserializeJson(probe, json)) {
    return false;
  }

  const char* from = probe["from"] | "";
  const char* origin = probe["origin"] | "";
  const char* to = probe["to"] | "";

  return
    strcmp(from, "mailbox") == 0 &&
    strcmp(origin, "mailbox") == 0 &&
    strcmp(to, "bridge") == 0;
}

int16_t sendRadioHeadMailboxAck(const String& json) {
  if (json.length() + 4 > MAX_LORA_PACKET) {
    return -1;
  }

  uint8_t raw[MAX_LORA_PACKET];

  raw[0] = 0xFF;
  raw[1] = 0xFF;
  raw[2] = 0x00;
  raw[3] = 0x00;

  memcpy(raw + 4, json.c_str(), json.length());

  return radio.transmit(raw, json.length() + 4);
}

// ---------- LoRa receive ----------

void receiveLoRa() {
  if (otaInProgress || !radioReady) return;

  // Use a binary buffer: RadioHead headers contain zero bytes.
  uint8_t raw[256] = {0};

  int16_t result = radio.receive(
    raw,
    sizeof(raw) - 1,
    LORA_RX_TIMEOUT_MS
  );

  if (result == RADIOLIB_ERR_RX_TIMEOUT) {
    return;
  }

  if (result != RADIOLIB_ERR_NONE) {
    debug("[RX] Error: " + String(result));
    return;
  }

  size_t rawLen = radio.getPacketLength();

  if (rawLen == 0 || rawLen >= sizeof(raw)) {
    debug("[RX] Invalid packet length: " + String(rawLen));
    return;
  }

  debug("[RX] Raw length: " + String(rawLen));

  String hex;

  for (size_t i = 0; i < rawLen; ++i) {
    char buf[5];
    snprintf(buf, sizeof(buf), "%02X ", raw[i]);
    hex += buf;
  }

  debug("[RX] HEX: " + hex);

  debug(
    "[RX] RSSI: " + String(radio.getRSSI()) +
    " SNR: " + String(radio.getSNR())
  );

  // RadioHead header:
  // destination, source, ID, flags.
  bool radioHeadMailbox =
    rawLen >= 5 &&
    raw[0] == 0xFF &&
    raw[1] == 0xFF &&
    raw[2] == 0x00 &&
    raw[3] == 0x00 &&
    raw[4] == '{';

  size_t jsonOffset = radioHeadMailbox ? 4 : 0;

  // JSON starts after the four-byte RadioHead header.
  raw[rawLen] = 0;

  String packet = String((char*)(raw + jsonOffset));

  if (!packet.length() || packet.length() > MAX_LORA_PACKET) {
    debug("[RX] Empty or oversized packet");
    return;
  }

  if (radioHeadMailbox) {
    debug("[MAILBOX] RadioHead header removed");
  }

  debug("[RX] " + packet);

  JsonDocument doc;

  if (deserializeJson(doc, packet)) {
    debug("[RX] Invalid JSON");
    return;
  }

  const char* type = doc["type"];

  // ACK received from another LoRa node.
  if (type && !strcmp(type, "ack")) {
    processAck(doc, packet);
    return;
  }

  // Heartbeat messages from other nodes.
  if (type && !strcmp(type, "heartbeat")) {
    const char* node = doc["node"];
    const char* status = doc["status"];

    if (!validNodeName(node) || !status ||
        strcmp(status, "online")) {
      return;
    }

    String topic = String(TOPIC_RX_PREFIX) + node;

    if (mqtt.connected()) {
      mqtt.publish(topic.c_str(), packet.c_str(), false);
    }

    return;
  }

  // Mailbox messages use the RadioHead application frame.
  if (doc["cmd"].is<const char*>()) {
    const char* destination = doc["to"];
    const char* origin = doc["origin"];

    if (
      destination &&
      origin &&
      !strcmp(destination, "bridge") &&
      !strcmp(origin, "mailbox")
    ) {
      processMailboxMessage(doc, radioHeadMailbox);
      return;
    }

    if (!validNodeName(destination)) return;

    debug(
      "[MESH] Command ignored by bridge; destination: " +
      String(destination)
    );

    return;
  }

  // Forward ordinary node messages to MQTT.
  const char* node = doc["from"];

  if (!validNodeName(node)) return;

  String topic = String(TOPIC_RX_PREFIX) + node;

  if (mqtt.connected()) {
    mqtt.publish(topic.c_str(), packet.c_str(), false);
  }
}

// ---------- Setup ----------

void setup() {
  Serial.begin(115200);
  delay(1500);

  debug("LoRaBridge + mailbox integration");

  setupWiFi();
  setup_OTA();

  mqtt.setServer(MQTT_SERVER, MQTT_PORT);
  mqtt.setCallback(mqttCallback);
  mqtt.setBufferSize(512);
  mqtt.setKeepAlive(30);

  config.frequency = RADIOLIB_UNIT_KILO(868400);
  config.bandwidth = RADIOLIB_UNIT_KILO(125);
  config.spreadingFactor = 7;
  config.codingRate = 5;
  config.syncWord = 0x12;
  config.power = 14;
  config.preambleLength = 8;

  int16_t result = radio.begin(config);

  debug("Radio begin: " + String(result));

  if (result == RADIOLIB_ERR_NONE) {
    radioReady = true;
  } else {
    debug("FATAL: LoRa initialization failed");

    while (true) {
      ArduinoOTA.handle();
      delay(10);
    }
  }

  debug("LoRaBridge ready");
}

// ---------- Main loop ----------

void loop() {
  ArduinoOTA.handle();

  if (otaInProgress) return;

  maintainWiFi();
  connectMQTT();

  if (mqtt.connected()) {
    mqtt.loop();
  }

  receiveLoRa();
  processPendingCommand();

  ArduinoOTA.handle();
}
