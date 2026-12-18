
/************************************************************
   LoRaBridge
   ESP8266 + RFM95 + MQTT + WiFi + OTA

   MQTT -> LoRa:
     lorabridge/tx

   LoRa telemetry -> MQTT:
     lorabridge/rx/<node>

   LoRa ACK -> MQTT:
     lorabridge/ack/<node>

   Bridge status:
     lorabridge/status

   Features:
     - ACK recognition
     - 3 transmission attempts total
     - 5-second ACK timeout
     - Same command ID on every retry
     - One outstanding command at a time
     - Bounded LoRa receive window
     - WiFi, MQTT and OTA servicing

   Serial port: Debugging only
************************************************************/

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <WiFiManager.h>
#include <ArduinoOTA.h>
#include <PubSubClient.h>
#include <RadioLib.h>
#include <ArduinoJson.h>

// ==========================================================
// CONFIGURATION
// ==========================================================

// OTA
const char* OTAhost = "LoraMqttBridgeA";

// MQTT
const char* MQTT_SERVER = "192.168.1.11";
const uint16_t MQTT_PORT = 1883;

// Enter your existing MQTT credentials locally.
// Do not publish these credentials in shared code.
const char* MQTT_USER = "alibabba";
const char* MQTT_PASSWORD = "sesamopenu";

const char* MQTT_CLIENT_ID = "LoRaBridgeA";

// MQTT topics
const char* TOPIC_TX = "lorabridge/tx";
const char* TOPIC_RX_PREFIX = "lorabridge/rx/";
const char* TOPIC_ACK_PREFIX = "lorabridge/ack/";
const char* TOPIC_STATUS = "lorabridge/status";

// WiFiManager
const char* WIFI_AP_NAME = "LoRaBridge-Setup";

// ==========================================================
// LORA CONFIGURATION
// Keep existing wiring unchanged
// CS=15, DIO0=5, RESET=4, DIO1=NC
// ==========================================================

SX1276 radio = new Module(15, 5, 4, RADIOLIB_NC);

ConfigLoRa_t config;

const size_t MAX_LORA_PACKET = 240;

// Finite receive window.
// This is bounded blocking, not fully asynchronous.
const uint32_t LORA_RX_TIMEOUT_MS = 1000;

// ==========================================================
// RETRY CONFIGURATION
// ==========================================================

const uint8_t MAX_TX_ATTEMPTS = 3;
const uint32_t ACK_TIMEOUT_MS = 5000;

// ==========================================================
// NETWORK OBJECTS
// ==========================================================

WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);

WiFiManager wifiManager;

// ==========================================================
// TIMING
// ==========================================================

unsigned long lastWiFiAttempt = 0;
unsigned long lastMQTTAttempt = 0;

const unsigned long WIFI_RETRY_INTERVAL = 10000;
const unsigned long MQTT_RETRY_INTERVAL = 5000;

// ==========================================================
// STATE
// ==========================================================

bool otaInProgress = false;
bool radioReady = false;

// One outstanding command
bool commandPending = false;

String activePacket;
String activeDestination;

uint32_t activeCommandId = 0;

uint8_t txAttempts = 0;

unsigned long nextAttemptAt = 0;

// ==========================================================
// DEBUG
// ==========================================================

void debug(const String& message)
{
  Serial.println(message);
}

// ==========================================================
// NODE NAME VALIDATION
// ==========================================================

bool validNodeName(const char* node)
{
  if (node == nullptr)
    return false;

  size_t len = strlen(node);

  if (len == 0 || len > 32)
    return false;

  for (size_t i = 0; i < len; i++)
  {
    char c = node[i];

    bool valid =
      (c >= 'a' && c <= 'z') ||
      (c >= 'A' && c <= 'Z') ||
      (c >= '0' && c <= '9') ||
      c == '_' ||
      c == '-';

    if (!valid)
      return false;
  }

  return true;
}

// ==========================================================
// MQTT COMMAND STATUS PUBLISHING
// ==========================================================

void publishCommandStatus(
  const String& node,
  uint32_t id,
  const char* status,
  uint8_t attempts)
{
  if (!mqtt.connected())
  {
    debug("[MQTT] Cannot publish command status");
    return;
  }

  String topic = String(TOPIC_ACK_PREFIX) + node;

  JsonDocument doc;

  doc["id"] = id;
  doc["to"] = node;
  doc["status"] = status;
  doc["attempts"] = attempts;

  String payload;
  serializeJson(doc, payload);

  if (mqtt.publish(topic.c_str(), payload.c_str(), false))
  {
    debug("[MQTT] Command status published: " + payload);
  }
  else
  {
    debug("[MQTT] Command status publish failed");
  }
}

// ==========================================================
// WIFI SETUP
// ==========================================================

void setupWiFi()
{
  WiFi.mode(WIFI_STA);
  WiFi.hostname(OTAhost);
  WiFi.setAutoReconnect(true);

  debug("Starting WiFiManager...");

  if (!wifiManager.autoConnect(WIFI_AP_NAME))
  {
    debug("WiFi connection failed");
    ESP.restart();
  }

  debug("WiFi connected");
  debug("IP address: " + WiFi.localIP().toString());
}

// ==========================================================
// WIFI RECONNECTION
// ==========================================================

void maintainWiFi()
{
  if (WiFi.status() == WL_CONNECTED)
    return;

  if (millis() - lastWiFiAttempt < WIFI_RETRY_INTERVAL)
    return;

  lastWiFiAttempt = millis();

  debug("WiFi disconnected. Reconnecting...");

  WiFi.reconnect();
}

// ==========================================================
// OTA SETUP
// ==========================================================

void setup_OTA()
{
  ArduinoOTA.setHostname(OTAhost);

  ArduinoOTA.onStart([]()
  {
    debug("OTA update starting");

    otaInProgress = true;

    mqtt.disconnect();

    radio.sleep();

    debug("MQTT and LoRa stopped for OTA");
  });

  ArduinoOTA.onEnd([]()
  {
    debug("OTA update completed");
  });

  ArduinoOTA.onProgress([](unsigned int progress,
                           unsigned int total)
  {
    if (total > 0)
    {
      Serial.printf(
        "OTA progress: %u%%\r",
        (progress * 100) / total
      );
    }
  });

  ArduinoOTA.onError([](ota_error_t error)
  {
    Serial.printf("OTA error: %u\n", error);
    ESP.restart();
  });

  ArduinoOTA.begin();

  debug("OTA service started");
  debug("OTA hostname: " + String(OTAhost));
}

// ==========================================================
// MQTT CONNECTION
// ==========================================================

void connectMQTT()
{
  if (WiFi.status() != WL_CONNECTED)
    return;

  if (mqtt.connected())
    return;

  if (millis() - lastMQTTAttempt < MQTT_RETRY_INTERVAL)
    return;

  lastMQTTAttempt = millis();

  debug("Connecting to MQTT broker...");

  bool connected;

  if (strlen(MQTT_USER) > 0)
  {
    connected = mqtt.connect(
      MQTT_CLIENT_ID,
      MQTT_USER,
      MQTT_PASSWORD,
      TOPIC_STATUS,
      0,
      true,
      "offline"
    );
  }
  else
  {
    connected = mqtt.connect(
      MQTT_CLIENT_ID,
      TOPIC_STATUS,
      0,
      true,
      "offline"
    );
  }

  if (connected)
  {
    debug("MQTT connected");

    mqtt.publish(TOPIC_STATUS, "online", true);

    mqtt.subscribe(TOPIC_TX);

    debug("Subscribed: " + String(TOPIC_TX));
  }
  else
  {
    debug("MQTT connection failed: " +
          String(mqtt.state()));
  }
}

// ==========================================================
// MQTT CALLBACK
// MQTT -> COMMAND QUEUE
//
// Do not transmit LoRa here.
// The main loop handles transmission and retries.
// ==========================================================

void mqttCallback(char* topic,
                  byte* payload,
                  unsigned int length)
{
  if (otaInProgress)
    return;

  if (String(topic) != TOPIC_TX)
    return;

  debug("");
  debug("========== MQTT RX ==========");

  debug("Topic: " + String(topic));

  if (length == 0 || length > MAX_LORA_PACKET)
  {
    debug("Invalid packet size");
    return;
  }

  String packet;
  packet.reserve(length);

  for (unsigned int i = 0; i < length; i++)
  {
    packet += (char)payload[i];
  }

  debug("Payload: " + packet);

  JsonDocument doc;

  DeserializationError error =
    deserializeJson(doc, packet);

  if (error)
  {
    debug("Invalid JSON");
    return;
  }

  const char* destination = doc["to"];

  if (!validNodeName(destination))
  {
    debug("Missing or invalid destination");
    return;
  }

  if (!doc["id"].is<uint32_t>())
  {
    debug("Missing or invalid command ID");
    return;
  }

  uint32_t id = doc["id"].as<uint32_t>();

  // Only one outstanding command supported
  if (commandPending)
  {
    debug("[COMMAND] Another command is already pending");

    publishCommandStatus(
      String(destination),
      id,
      "busy",
      0
    );

    return;
  }

  // Queue command
  activePacket = packet;
  activeDestination = String(destination);
  activeCommandId = id;

  txAttempts = 0;
  nextAttemptAt = 0;

  commandPending = true;

  debug("[COMMAND] Queued");
  debug("[COMMAND] Destination: " + activeDestination);
  debug("[COMMAND] ID: " + String(activeCommandId));

  publishCommandStatus(
    activeDestination,
    activeCommandId,
    "queued",
    0
  );

  debug("=============================");
}

// ==========================================================
// SEND COMMAND
// ==========================================================

void transmitPendingCommand()
{
  if (!commandPending || otaInProgress || !radioReady)
    return;

  txAttempts++;

  debug("");
  debug("========== LORA COMMAND TX ==========");

  debug("[COMMAND] Destination: " + activeDestination);
  debug("[COMMAND] ID: " + String(activeCommandId));

  debug("[TX] Attempt " +
        String(txAttempts) +
        " of " +
        String(MAX_TX_ATTEMPTS));

  debug("[TX] Payload: " + activePacket);

  int16_t result = radio.transmit(activePacket);

  debug("[TX] LoRa result: " + String(result));

  if (result == RADIOLIB_ERR_NONE)
  {
    debug("[TX] Transmission successful");
  }
  else
  {
    debug("[TX] Transmission failed");
  }

  // Wait 5 seconds for ACK before next attempt.
  nextAttemptAt = millis() + ACK_TIMEOUT_MS;

  debug("[ACK] Waiting " + String(ACK_TIMEOUT_MS / 1000.0, 1) + " seconds for ACK");

  debug("=====================================");
}

// ==========================================================
// RETRY SCHEDULER
// ==========================================================

void processPendingCommand()
{
  if (!commandPending || otaInProgress)
    return;

  // First transmission
  if (txAttempts == 0)
  {
    transmitPendingCommand();
    return;
  }

  // Wait until ACK deadline
  if ((int32_t)(millis() - nextAttemptAt) < 0)
    return;

  // All attempts completed
  if (txAttempts >= MAX_TX_ATTEMPTS)
  {
    debug("");
    debug("[ACK] No ACK received after 3 attempts");
    debug("[COMMAND] Command timed out");

    publishCommandStatus(
      activeDestination,
      activeCommandId,
      "timeout",
      txAttempts
    );

    commandPending = false;

    activePacket = "";
    activeDestination = "";

    debug("[COMMAND] Pending command cleared");

    return;
  }

  debug("[ACK] Timeout - retrying command");

  // Retransmit the exact same packet and ID
  transmitPendingCommand();
}

// ==========================================================
// ACK PROCESSING
// LoRa ACK keeps routing information.
// MQTT ACK contains only essential information.
// ==========================================================

void processAck(JsonDocument& doc,
                const String& packet)
{
    const char* from = doc["from"];

    if (!validNodeName(from))
    {
        debug("[ACK] Invalid sender");
        return;
    }

    if (!doc["id"].is<uint32_t>())
    {
        debug("[ACK] Invalid command ID");
        return;
    }

    uint32_t ackId = doc["id"].as<uint32_t>();

    const char* destination = doc["to"];

    if (destination == nullptr ||
        String(destination) != "bridge")
    {
        debug("[ACK] ACK is not addressed to bridge");
        return;
    }

    debug("");
    debug("========== LORA ACK ==========");

    debug("[ACK] Sender: " + String(from));
    debug("[ACK] ID: " + String(ackId));
    debug("[ACK] Payload: " + packet);

    String ackTopic = String(TOPIC_ACK_PREFIX) + from;

    // ======================================================
    // CREATE CLEAN MQTT ACK
    // ======================================================

    JsonDocument mqttAck;

    mqttAck["type"] = "ack";
    mqttAck["id"] = ackId;
    mqttAck["from"] = from;
    mqttAck["status"] = doc["status"] | "accepted";

    String mqttPayload;
    serializeJson(mqttAck, mqttPayload);

    // ======================================================
    // CHECK MATCHING COMMAND
    // ======================================================

    bool matchingAck =
        commandPending &&
        ackId == activeCommandId &&
        String(from) == activeDestination;

    if (matchingAck)
    {
        debug("[ACK] Matching ACK received");
        debug("[ACK] Command accepted by node");

        // Publish clean ACK to MQTT
        if (mqtt.connected())
        {
            if (mqtt.publish(
                    ackTopic.c_str(),
                    mqttPayload.c_str(),
                    false))
            {
                debug("[MQTT] ACK published: " + ackTopic);
                debug("[MQTT] Payload: " + mqttPayload);
            }
            else
            {
                debug("[MQTT] ACK publish failed");
            }
        }

        // Stop retries
        commandPending = false;

        activePacket = "";
        activeDestination = "";

        txAttempts = 0;
        nextAttemptAt = 0;

        debug("[COMMAND] Retry sequence cancelled");
    }
    else
    {
        debug("[ACK] ACK does not match pending command");

        // Still publish clean ACK for monitoring
        if (mqtt.connected())
        {
            mqtt.publish(
                ackTopic.c_str(),
                mqttPayload.c_str(),
                false
            );
        }
    }

    debug("==============================");
}

// ==========================================================
// LORA RECEIVE
// LORA -> MQTT
// ==========================================================


// ==========================================================
// LORA RECEIVE
// LORA -> MQTT
//
// ACK:
//   lorabridge/ack/<node>
//
// Heartbeat and telemetry:
//   lorabridge/rx/<node>
// ==========================================================

// ==========================================================
// LORA RECEIVE
// LORA -> MQTT
//
// ACK:
// lorabridge/ack/<node>
//
// Heartbeat and telemetry:
// lorabridge/rx/<node>
//
// Mesh commands:
// Recognized and ignored when originating from bridge
// ==========================================================

void receiveLoRa()
{
    if (otaInProgress || !radioReady)
        return;

    String packet;

    int16_t result = radio.receive(
        packet,
        0,
        LORA_RX_TIMEOUT_MS
    );

    if (result == RADIOLIB_ERR_RX_TIMEOUT)
        return;

    if (result != RADIOLIB_ERR_NONE)
    {
        debug("[RX] LoRa error: " + String(result));
        return;
    }

    debug("");
    debug("========== LORA RX ==========");

    debug("Payload: " + packet);
    debug("RSSI: " + String(radio.getRSSI()));
    debug("SNR: " + String(radio.getSNR()));

    if (packet.length() == 0 ||
        packet.length() > MAX_LORA_PACKET)
    {
        debug("[RX] Invalid packet size");
        return;
    }

    JsonDocument doc;

    DeserializationError error =
        deserializeJson(doc, packet);

    if (error)
    {
        debug("[RX] Invalid JSON");
        return;
    }

    const char* type = doc["type"];

    // ======================================================
    // ACK MESSAGES
    // ======================================================

    if (type != nullptr && strcmp(type, "ack") == 0)
    {
        processAck(doc, packet);
        return;
    }

    // ======================================================
    // HEARTBEAT MESSAGES
    // ======================================================

    if (type != nullptr && strcmp(type, "heartbeat") == 0)
    {
        const char* node = doc["node"];

        if (!validNodeName(node))
        {
            debug("[HEARTBEAT] Invalid node name");
            return;
        }

        const char* status = doc["status"];

        if (status == nullptr ||
            strcmp(status, "online") != 0)
        {
            debug("[HEARTBEAT] Invalid heartbeat status");
            return;
        }

        debug("[HEARTBEAT] Node online: " + String(node));

        String topic = String(TOPIC_RX_PREFIX) + node;

        if (mqtt.connected())
        {
            mqtt.publish(
                topic.c_str(),
                packet.c_str(),
                false
            );

            debug("[MQTT] Heartbeat published: " + topic);
        }
        else
        {
            debug("[MQTT] Disconnected - heartbeat not forwarded");
        }

        return;
    }

    // ======================================================
    // MESH COMMAND MESSAGES
    // ======================================================

    if (doc["cmd"].is<const char*>())
    {
        const char* destination = doc["to"];

        if (!validNodeName(destination))
        {
            debug("[MESH] Invalid command destination");
            return;
        }

        debug("[MESH] Command detected");
        debug("[MESH] Destination: " + String(destination));

        JsonArray path = doc["path"].as<JsonArray>();

        if (!path.isNull())
        {
            debug("[MESH] Forwarded command detected");

            String route = "";

            for (JsonVariant node : path)
            {
                if (route.length() > 0)
                    route += " -> ";

                route += node.as<String>();
            }

            debug("[MESH] Route: " + route);
        }

        // The bridge does not repeat commands.
        // Commands returning through the mesh are ignored.

        debug("[MESH] Command ignored by bridge");
        debug("=============================");

        return;
    }

    // ======================================================
    // ORDINARY TELEMETRY
    // ======================================================

    const char* node = doc["from"];

    if (!validNodeName(node))
    {
        debug("[RX] Missing or invalid sender");
        return;
    }

    debug("[RX] Telemetry from: " + String(node));

    String topic = String(TOPIC_RX_PREFIX) + node;

    debug("[MQTT] Publishing topic: " + topic);

    if (mqtt.connected())
    {
        bool published = mqtt.publish(
            topic.c_str(),
            packet.c_str(),
            false
        );

        if (published)
        {
            debug("[MQTT] Publish successful");
        }
        else
        {
            debug("[MQTT] Publish failed");
        }
    }
    else
    {
        debug("[MQTT] Disconnected - message not forwarded");
    }

    debug("=============================");
}


// ==========================================================
// SETUP
// ==========================================================

void setup()
{
  Serial.begin(115200);
  delay(1500);

  Serial.println();
  Serial.println("================================");
  Serial.println("       LoRaBridge");
  Serial.println(" ESP8266 + RFM95 + MQTT + OTA");
  Serial.println("================================");

  setupWiFi();

  setup_OTA();

  mqtt.setServer(MQTT_SERVER, MQTT_PORT);
  mqtt.setCallback(mqttCallback);
  mqtt.setBufferSize(512);
  mqtt.setKeepAlive(30);

  // LoRa configuration
  config.frequency = RADIOLIB_UNIT_KILO(868400);
  config.bandwidth = RADIOLIB_UNIT_KILO(125);
  config.spreadingFactor = 7;
  config.codingRate = 5;
  config.syncWord = 0x12;
  config.power = 14;
  config.preambleLength = 8;

  int16_t result = radio.begin(config);

  Serial.print("Radio begin: ");
  Serial.println(result);

  if (result == RADIOLIB_ERR_NONE)
  {
    radioReady = true;
    debug("LoRa radio ready");
  }
  else
  {
    debug("FATAL: LoRa initialization failed");

    while (true)
    {
      ArduinoOTA.handle();
      delay(10);
    }
  }

  debug("ACK retry system enabled");
  debug("Maximum attempts: " + String(MAX_TX_ATTEMPTS));
  debug("ACK timeout: " + String(ACK_TIMEOUT_MS / 1000.0, 1) + " seconds");

  debug("LoRaBridge initialization complete");
}

// ==========================================================
// MAIN LOOP
// ==========================================================
void loop()
{
  ArduinoOTA.handle();

  if (otaInProgress)
    return;

  maintainWiFi();

  connectMQTT();

  // Process incoming MQTT commands
  if (mqtt.connected())
  {
    mqtt.loop();
  }

  // Listen for ACKs and telemetry
  receiveLoRa();

  // Send or retry pending command
  processPendingCommand();

  // Service OTA again
  ArduinoOTA.handle();
}
