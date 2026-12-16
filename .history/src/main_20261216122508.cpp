#include <Arduino.h>
#include <RadioLib.h>
#include <ArduinoJson.h>

// Pins retained from the existing ESP8266/RFM95 bridge wiring.
// RadioLib Module arguments: CS, DIO0, RESET, DIO1.
SX1276 radio = new Module(15, 5, 4, RADIOLIB_NC);
String line;

void sendLine(const String& text) {
  JsonDocument doc;
  if (deserializeJson(doc, text)) { Serial.println("Invalid JSON"); return; }
  String packet = text;
  int16_t result = radio.transmit(packet);
  Serial.print("TX result: "); Serial.println(result);
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("ESP8266 RFM95 JSON P2P");
  ConfigLoRa_t config;
  config.frequency = RADIOLIB_UNIT_KILO(868400);
  config.bandwidth = RADIOLIB_UNIT_KILO(125);
  config.spreadingFactor = 7;
  config.codingRate = 5;
  config.syncWord = 0x12;
  config.power = 14;
  config.preambleLength = 8;
  int16_t result = radio.begin(config);
  Serial.print("Radio begin: "); Serial.println(result);
  if (result != RADIOLIB_ERR_NONE) while (true) delay(1000);
  Serial.println("Ready: enter one JSON object per line");
}

void loop() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n') { line.trim(); if (line.length()) sendLine(line); line = ""; }
    else if (c != '\r' && line.length() < 240) line += c;
  }
  String packet;
  int16_t result = radio.receive(packet, 50);
  if (result == RADIOLIB_ERR_NONE) {
    Serial.print("RX: "); Serial.println(packet);
    JsonDocument doc;
    Serial.println(deserializeJson(doc, packet) ? "Invalid received JSON" : "Valid JSON");
    Serial.print("RSSI: "); Serial.println(radio.getRSSI());
    Serial.print("SNR: "); Serial.println(radio.getSNR());
  } else if (result != RADIOLIB_ERR_RX_TIMEOUT) {
    Serial.print("RX error: "); Serial.println(result);
  }
}
