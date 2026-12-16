
/************************************************************
   LoRaBridge
   ESP8266 + RFM95 + MQTT + WiFi + OTA

   MQTT -> LoRa:
     lorabridge/tx

   LoRa -> MQTT:
     lorabridge/rx/<node>

   Bridge status:
     lorabridge/status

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

// Optional OTA password:
// ArduinoOTA.setPassword("your_ota_password");

// MQTT
const char* MQTT_SERVER = "192.168.1.11";
const uint16_t MQTT_PORT = 1883;

const char* MQTT_USER = "alibabba";
const char* MQTT_PASSWORD = "sesamopenu";

const char* MQTT_CLIENT_ID = "LoRaBridgeA";

// MQTT topics
const char* TOPIC_TX = "lorabridge/tx";
const char* TOPIC_RX_PREFIX = "lorabridge/rx/";
const char* TOPIC_STATUS = "lorabridge/status";

// WiFiManager access point
const char* WIFI_AP_NAME = "LoRaBridge-Setup";

// ==========================================================
// LORA CONFIGURATION
// Existing ESP8266 / RFM95 wiring
// Module arguments: CS, DIO0, RESET, DIO1
// ==========================================================

SX1276 radio = new Module(15, 5, 4, RADIOLIB_NC);

ConfigLoRa_t config;

const size_t MAX_LORA_PACKET = 240;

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

// ==========================================================
// DEBUG
// ==========================================================

void debug(const String& message)
{
  Serial.println(message);
}

// ==========================================================
// JSON VALIDATION
// ==========================================================

bool validJSON(const String& packet)
{
  JsonDocument doc;

  DeserializationError error = deserializeJson(doc, packet);

  if (error)
  {
    debug("JSON error: " + String(error.c_str()));
    return false;
  }

  return true;
}

// ==========================================================
// NODE NAME VALIDATION
// Prevent invalid MQTT topic names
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

  // Optional password:
  // ArduinoOTA.setPassword("your_ota_password");

  ArduinoOTA.onStart([]()
  {
    debug("OTA update starting");

    otaInProgress = true;

    // Disconnect MQTT
    mqtt.disconnect();

    // Stop LoRa radio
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

  // Support brokers with or without authentication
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
// MQTT -> LORA
// ==========================================================

void mqttCallback(char* topic,
                  byte* payload,
                  unsigned int length)
{
  if (otaInProgress)
    return;

  debug("");
  debug("========== MQTT RX ==========");

  debug("Topic: " + String(topic));

  if (String(topic) != TOPIC_TX)
    return;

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

  if (!validJSON(packet))
  {
    debug("Invalid JSON - transmission cancelled");
    return;
  }

  // Check destination
  JsonDocument doc;

  if (deserializeJson(doc, packet))
    return;

  const char* destination = doc["to"];

  if (!validNodeName(destination))
  {
    debug("Missing or invalid destination");
    return;
  }

  debug("Destination: " + String(destination));
  debug("Transmitting LoRa...");

  int16_t result = radio.transmit(packet);

  debug("LoRa TX result: " + String(result));

  if (result == RADIOLIB_ERR_NONE)
  {
    debug("LoRa transmission successful");
  }
  else
  {
    debug("LoRa transmission failed");
  }

  debug("=============================");
}

// ==========================================================
// LORA RECEIVE
// LORA -> MQTT
// ==========================================================

void receiveLoRa()
{
  if (otaInProgress || !radioReady)
    return;

  String packet;

  String packet;

  int16_t result = radio.receive(packet, MAX_LORA_PACKET);

  if (result == RADIOLIB_ERR_NONE)
  {
    debug("");
    debug("========== LORA RX ==========");

    debug("Payload: " + packet);

    debug("RSSI: " + String(radio.getRSSI()));
    debug("SNR: " + String(radio.getSNR()));

    if (packet.length() == 0 ||
        packet.length() > MAX_LORA_PACKET)
    {
      debug("Invalid LoRa packet size");
      return;
    }

    // Validate JSON
    JsonDocument doc;

    DeserializationError error =
      deserializeJson(doc, packet);

    if (error)
    {
      debug("Invalid received JSON");
      return;
    }

    // Extract node name
    const char* node = doc["from"];

    if (!validNodeName(node))
    {
      debug("Missing or invalid node name");
      return;
    }

    // Build node-specific MQTT topic
    String topic = String(TOPIC_RX_PREFIX) + node;

    debug("Publishing MQTT topic: " + topic);

    if (mqtt.connected())
    {
      bool published = mqtt.publish(
        topic.c_str(),
        packet.c_str(),
        false
      );

      if (published)
      {
        debug("MQTT publish successful");
      }
      else
      {
        debug("MQTT publish failed");
      }
    }
    else
    {
      debug("MQTT disconnected - message not forwarded");
    }

    debug("=============================");
  }
  else if (result != RADIOLIB_ERR_RX_TIMEOUT)
  {
    debug("LoRa RX error: " + String(result));
  }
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

  // WiFi
  setupWiFi();

  // OTA
  setup_OTA();

  // MQTT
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

  debug("LoRaBridge initialization complete");
}

// ==========================================================
// MAIN LOOP
// ==========================================================

void loop()
{
  // OTA must always be serviced
  ArduinoOTA.handle();

  if (otaInProgress)
    return;

  // Maintain WiFi
  maintainWiFi();

  // Maintain MQTT
  connectMQTT();

  // Process MQTT messages
  if (mqtt.connected())
  {
    mqtt.loop();
  }

  // Receive LoRa messages
  receiveLoRa();

  // Service OTA again
  ArduinoOTA.handle();
}
