# Prompt: ESP8266 LoRa MQTT Bridge Firmware

## Task
Generate a complete PlatformIO Arduino project (`platformio.ini` and `src/main.cpp`) reproducing the **current LoRaBridge** firmware: ESP8266 + RFM95/SX1276 + MQTT + Wi-Fi + OTA. Use **RadioLib 8.0.0**, **ArduinoJson 7.4.3**, `ESP8266WiFi`, `WiFiManager`, `ArduinoOTA`, and `PubSubClient`. Serial is debug-only.

## Radio and hardware
- `SX1276 radio = new Module(15, 5, 4, RADIOLIB_NC);` (CS GPIO15, DIO0 GPIO5, RESET GPIO4, DIO1 NC).
- `ConfigLoRa_t`: frequency `RADIOLIB_UNIT_KILO(868400)`, bandwidth `RADIOLIB_UNIT_KILO(125)`, SF7, codingRate 5, syncWord `0x12`, TX power 14 dBm, preambleLength 8.
- Maximum LoRa packet **240 bytes**; receive with `radio.receive(packet,0,1000)`, bounded blocking.

## Wi-Fi, OTA, MQTT
- WiFiManager AP `LoRaBridge-Setup`; STA mode, hostname `LoraMqttBridgeA`, auto-reconnect; initial connection via `wifiManager.autoConnect`, restart on failure; retry Wi-Fi every **10000 ms**.
- ArduinoOTA hostname `LoraMqttBridgeA`; on start set `otaInProgress`, disconnect MQTT, sleep radio; print progress; restart on OTA error; service OTA in main loop.
- MQTT broker `192.168.1.11:1883`, client ID `LoRaBridgeA`, username/password configurable **placeholders only** (never reproduce secrets), keepalive **30 s**, PubSubClient buffer **512**, reconnect every **5000 ms**.
- Retained `lorabridge/status` = `online` on connect, MQTT Last Will `offline` retained.
- Topics: subscribe `lorabridge/tx`; publish telemetry/heartbeats to `lorabridge/rx/<node>`; ACK and command status to `lorabridge/ack/<node>`.

## MQTT command queue and retries
- Parse incoming JSON such as `{"to":"floor5","id":123,"cmd":"pulse","relay":1,"duration":0.25}`; validate packet length, destination, `uint32_t` ID. Node names 1–32 characters, letters/digits/underscore/hyphen.
- Only **one pending command**. MQTT callback queues it; never transmit LoRa inside callback. State: `commandPending`, `activePacket`, `activeDestination`, `activeCommandId`, `txAttempts`, `nextAttemptAt`.
- Publish `queued` status, or `busy` if occupied, e.g. `{"id":123,"to":"floor5","status":"queued","attempts":0}`.
- Send original JSON unchanged with `radio.transmit(activePacket)`; do not add route fields.
- Maximum **3 attempts**, **5000 ms** ACK timeout after each, same packet and ID for every retry. After third unanswered attempt publish `timeout`, clear pending. Use `millis()` scheduling, not `delay()`.

## ACK processing and clean MQTT output
- Identify LoRa ACK by `type="ack"`; validate sender (`from`), `uint32_t id`, and `to="bridge"`.
- Matching ACK requires pending command, same ID, and `from == activeDestination`. Cancel retries and clear state on match; valid unmatched ACKs are still published for monitoring.
- LoRa ACK retains mesh fields, e.g. `{"type":"ack","id":123,"from":"floor5","to":"bridge","origin":"bridge","status":"accepted","path":["bridge","floor5"],"ackPos":0}`.
- **Do not publish the original LoRa ACK to MQTT.** Build a new JSON document with only `type`, `id`, `from`, `status` (default `accepted`), e.g. `{"type":"ack","id":123,"from":"floor5","status":"accepted"}`. Topic `lorabridge/ack/floor5`. Do not include `path`, `ackPos`, `origin`, or `hops`.
- Keep `queued`, `busy`, `timeout` status messages on the same ACK topic with their existing fields.

## Receiving other LoRa packets
- Heartbeat: `{"type":"heartbeat","node":"floor5","status":"online"}`; validate node/status; publish original JSON to `lorabridge/rx/floor5`.
- Forwarded mesh command: any JSON with string `cmd`, e.g. `{"to":"floor1","id":123,"cmd":"pulse","relay":1,"duration":0.25,"path":["bridge","floor5"],"hops":1}`. Validate destination, log route to **serial only**, then ignore. Do **not** forward it, publish it to MQTT, or report missing sender.
- Other telemetry: validate `from`, publish original JSON to `lorabridge/rx/<from>`.

## Main loop and diagnostics
Loop order: `ArduinoOTA.handle()`; stop normal processing if OTA in progress; maintain Wi-Fi; reconnect MQTT; `mqtt.loop()`; receive LoRa; process queued TX/retries; `ArduinoOTA.handle()` again. Serial **115200**, log Wi-Fi/IP, OTA, MQTT, LoRa, RSSI/SNR, ACKs, retries, timeout, mesh route and heartbeat.

## Deliverables and constraints
Produce complete, compilable `platformio.ini` and `src/main.cpp`, no pseudocode or omitted functions. Preserve wiring, radio settings, topics, blocking RX, retry behavior, clean MQTT ACK, and OTA. No LoRaWAN and no mesh repeating on the bridge. Existing logs verify direct Floor5 command/ACK, clean MQTT ACK, three retries, repeated Floor5 forwarding for nonexistent Floor1, and timeout. Multi-hop ACK is **not yet verified**. Original `platformio.ini` was not provided; flag board/build assumptions for comparison with the working project.
