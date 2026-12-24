# Project: LoRaBridge V2 – ESP32 TTGO T-Beam + SX1276, MQTT, Wi-Fi, OTA, Web Monitor and Mailbox Integration

## 1. Project objective

Develop and maintain a complete, reliable PlatformIO firmware project for an **ESP32 TTGO T-Beam with an SX1276 LoRa radio**.

The supplied source code is the starting point and must be treated as the primary reference for the existing implementation.

The bridge connects:

1. **Home Assistant / MQTT:** Receives mailbox notifications and sends commands.
2. **Battery-powered mailbox:** An ATmega328P running at 8 MHz with an RFM96/RFM95 radio.
3. **Existing LoRa mesh nodes:** Including the Floor5 LoRa-E5 node.
4. **Web Monitor:** Provides a browser-based overview of LoRa traffic, routes, RSSI, SNR, MQTT status and bridge health.

The firmware must support:

- ESP32 Wi-Fi connectivity.
- WiFiManager configuration.
- MQTT communication.
- ArduinoOTA firmware updates.
- SX1276 LoRa transmission and reception.
- Existing MQTT-to-LoRa command queue and ACK handling.
- Mailbox notifications.
- Mailbox ACK generation.
- Mailbox duplicate detection.
- Mailbox heartbeat reception.
- Existing mesh telemetry and heartbeat forwarding.
- Web-based event monitoring.
- Circular event history containing the last 20 radio events.
- NTP synchronization and Amsterdam local time.
- Wi-Fi, MQTT, radio and system status reporting.

**Main priority:** Preserve existing working functionality and make the smallest necessary changes to achieve a correct and reliable implementation.

Do not redesign the architecture unnecessarily.

Do not remove existing functions simply to simplify the implementation.

Do not modify the existing Floor5 LoRa-E5 firmware unless explicitly authorized.

---

## 2. Source code and change-control requirements

The supplied ESP32 source code is the starting point.

Before changing anything:

1. Read the entire source.
2. Identify all existing globals, functions, callbacks and data structures.
3. Understand the current main-loop execution order.
4. Identify the existing MQTT command queue and ACK handling.
5. Identify the existing LoRa receive and transmit implementation.
6. Understand the web monitor and event-history implementation.
7. Identify mailbox framing and mailbox-specific behavior.
8. Check the source against the requirements in this document.

Do not assume the supplied source is entirely correct.

Identify and correct genuine implementation problems, API incompatibilities, unsafe buffer handling and protocol errors.

Preserve all working functionality.

Avoid replacing complete functions when a smaller correction is sufficient.

When a function must be rewritten, preserve its existing purpose and all unrelated behavior.

Do not silently remove features.

Do not introduce a new architecture without explaining why it is necessary.

---

## 3. Hardware and development environment

### Bridge hardware

| Component | Configuration |
|---|---|
| MCU | ESP32 |
| Board | TTGO T-Beam |
| LoRa radio | SX1276 |
| Radio library | RadioLib 8.0.0 |
| Framework | Arduino |
| Development environment | PlatformIO |
| Serial speed | 115200 baud |

GPS and PMU functionality are deliberately disabled.

Do not initialize or depend on GPS or PMU functionality.

### Exact LoRa pin configuration

Use these confirmed GPIO assignments:

```cpp
#define PIN_LORA_SCK  5
#define PIN_LORA_MISO 19
#define PIN_LORA_MOSI 27
#define PIN_LORA_CS   18
#define PIN_LORA_RST  23
#define PIN_LORA_DIO0 26
```

DIO1 is not connected.

Use the existing SPI object:

```cpp
SPIClass loraSPI(VSPI);
```

Initialize the SPI bus using the confirmed pins:

```cpp
loraSPI.begin(
    PIN_LORA_SCK,
    PIN_LORA_MISO,
    PIN_LORA_MOSI,
    PIN_LORA_CS
);
```

Initialize the SX1276 using the correct RadioLib 8.0.0 API.

Do not assume that a custom configuration structure such as `ConfigLoRa_t` is part of RadioLib. Verify the actual library API before using it.

### LoRa radio configuration

Use the following final project settings:

| Parameter | Value |
|---|---|
| Frequency | 868.4 MHz |
| Bandwidth | 125 kHz |
| Spreading factor | SF7 |
| Coding rate | 4/5 |
| Sync word | 0x12 |
| TX power | 14 dBm |
| Preamble length | 8 |
| Maximum application payload | 240 bytes |

Use the correct RadioLib 8.0.0 SX1276 initialization and transmission APIs.

The bridge must not use LoRaWAN.

The bridge must not act as a mesh repeater.

Do not change the radio pins.

Do not change the frequency or modulation settings without explicit justification.

**Important source discrepancy:** The supplied source currently sets `config.power = 20`. This conflicts with the final project requirement of 14 dBm. Correct this discrepancy and ensure that the actual radio configuration and Serial diagnostics both report the intended 14 dBm setting.

---

## 4. PlatformIO and library requirements

Generate a complete `platformio.ini`.

Use:

```ini
[env:ttgo-t-beam]
platform = espressif32
board = ttgo-t-beam
framework = arduino
monitor_speed = 115200

lib_deps =
    jgromes/RadioLib@8.0.0
    bblanchon/ArduinoJson@7.4.3
    knolleary/PubSubClient
    tzapu/WiFiManager
```

Verify that the selected PlatformIO board identifier is supported by the installed Espressif32 platform.

If it is not supported, select the correct documented TTGO T-Beam board identifier and explain the choice.

Use APIs compatible with the specified library versions.

Do not invent library methods.

Do not mix ESP8266 and ESP32 APIs.

Use ESP32-compatible networking, Wi-Fi, OTA, SPI and web-server libraries.

---

## 5. Wi-Fi and WiFiManager

Preserve the existing Wi-Fi configuration.

Use WiFiManager with:

```cpp
const char* WIFI_AP_NAME = "LoRaBridge-Setup";
const char* OTAhost = "LoraMqttBridgeA";
```

Requirements:

- ESP32 station mode.
- Set the hostname to `LoraMqttBridgeA`.
- Automatically connect using saved credentials.
- Start the configuration access point when required.
- Use `wifiManager.autoConnect()`.
- Enable automatic reconnect.
- Restart the ESP32 if initial Wi-Fi configuration fails.
- Retry Wi-Fi connectivity every 10,000 ms.
- Avoid repeatedly blocking the main loop while waiting for reconnection.

Log:

- Connection status.
- Assigned IP address.
- Reconnection attempts.
- Connection failures.

Preserve the current `maintainWiFi()` functionality where possible.

---

## 6. ArduinoOTA

Preserve ArduinoOTA functionality.

Use:

```cpp
LoraMqttBridgeA
```

as the OTA hostname.

During OTA:

1. Set `otaInProgress = true`.
2. Publish retained MQTT offline status if possible.
3. Disconnect MQTT.
4. Put the LoRa radio into sleep mode.
5. Display OTA progress through Serial.
6. Restart the ESP32 if OTA fails.
7. Service OTA regularly in the main loop.

Do not process normal LoRa or MQTT commands while an OTA operation is active.

Ensure OTA handling remains available if LoRa initialization fails.

Do not allow normal radio processing to continue during an OTA operation.

---

## 7. MQTT configuration

Use the existing MQTT broker:

| Setting | Value |
|---|---|
| Broker | 192.168.1.11 |
| Port | 1883 |
| Client ID | LoRaBridgeA |
| Keepalive | 30 seconds |
| Buffer size | 512 bytes |
| Reconnect interval | 5000 ms |

Keep MQTT credentials in `secrets.h` as placeholders:

```cpp
const char* MQTT_USER = "YOUR_MQTT_USERNAME";
const char* MQTT_PASSWORD = "YOUR_MQTT_PASSWORD";
```

Never reproduce real credentials from uploaded source files.

Do not expose credentials in Serial output, the web monitor, MQTT messages or generated documentation.

### MQTT topics

| Purpose | Topic |
|---|---|
| Incoming commands | `lorabridge/tx` |
| Node telemetry | `lorabridge/rx/<node>` |
| Node ACK and command status | `lorabridge/ack/<node>` |
| Bridge status | `lorabridge/status` |
| Bridge IP address | `lorabridge/ip` |

Preserve these topics exactly.

### MQTT status and Last Will

Configure the Last Will:

```text
Topic: lorabridge/status
Payload: offline
Retained: true
QoS: 0
```

On successful connection, publish retained:

```text
online
```

Publish the current bridge IP address to:

```text
lorabridge/ip
```

Subscribe to:

```text
lorabridge/tx
```

Preserve the current MQTT reconnect behavior.

---

## 8. Existing MQTT-to-LoRa command queue

The existing command queue must remain functionally unchanged.

Example MQTT command:

```json
{
  "to": "floor5",
  "id": 123,
  "cmd": "pulse",
  "relay": 1,
  "duration": 0.5
}
```

### Validation

Validate:

- Incoming JSON length.
- Destination node.
- Command ID as `uint32_t`.
- Node names between 1 and 32 characters.
- Allowed node-name characters: letters, digits, underscore and hyphen.

Use the existing `validNodeName()` function.

### Queue behavior

Only one command may be pending.

Preserve the existing state:

```cpp
bool commandPending;
String activePacket;
String activeDestination;
uint32_t activeCommandId;
uint8_t txAttempts;
unsigned long nextAttemptAt;
```

The MQTT callback must only validate and queue commands.

Never transmit LoRa packets directly from the MQTT callback.

Publish `queued` status when accepted:

```json
{
  "id": 123,
  "to": "floor5",
  "status": "queued",
  "attempts": 0
}
```

If the queue is occupied, publish:

```json
{
  "id": 123,
  "to": "floor5",
  "status": "busy",
  "attempts": 0
}
```

### Transmission and retries

- Send the original JSON unchanged.
- Do not add route fields.
- Use the correct RadioLib 8.0.0 transmission API.
- Maximum three attempts.
- Wait 5,000 ms for an ACK after each attempt.
- Use the same message ID and packet for every retry.
- Use `millis()` scheduling.
- Avoid blocking delays.
- After the third unsuccessful attempt, publish `timeout` and clear the queue.

Do not modify this existing behavior as part of mailbox integration.

---

## 9. Existing LoRa ACK processing

Preserve the existing Floor5 command ACK behavior.

Identify ACK packets by:

```json
{
  "type": "ack"
}
```

Validate:

- `from` is a valid node name.
- `id` is a valid `uint32_t`.
- `to` equals `bridge`.

A matching ACK must satisfy:

- A command is pending.
- ACK ID equals the active command ID.
- ACK sender equals the active destination.

On a matching ACK:

1. Cancel further retries.
2. Clear the pending command.
3. Publish a clean MQTT ACK.

Build a new JSON document containing only:

```json
{
  "type": "ack",
  "id": 123,
  "from": "floor5",
  "status": "accepted"
}
```

Publish to:

```text
lorabridge/ack/floor5
```

Do not include:

- `path`
- `ackPos`
- `origin`
- `hops`

Valid unmatched ACKs may still be published for monitoring.

Preserve existing `queued`, `busy` and `timeout` messages.

Do not break existing Floor5 ACK processing.

---

## 10. LoRa receive and forwarding behavior

Preserve existing packet handling.

### Heartbeats

Example:

```json
{
  "type": "heartbeat",
  "node": "floor5",
  "status": "online"
}
```

Validate node and status.

Publish the original JSON to:

```text
lorabridge/rx/floor5
```

### Ordinary telemetry

Validate the `from` field.

Publish the original JSON to:

```text
lorabridge/rx/<from>
```

### Forwarded mesh commands

For JSON containing a string `cmd` that is not an addressed mailbox event:

1. Validate the destination.
2. Log the destination and route information where available.
3. Ignore the command.
4. Do not publish it to MQTT.
5. Do not forward it.

The bridge is not a mesh repeater.

### Mailbox exception

Mailbox events must be identified and processed before the generic mesh-command ignore logic.

Mailbox events must not be discarded as ordinary forwarded mesh commands.

---

## 11. Mailbox hardware and compatibility

The mailbox consists of:

- ATmega328P running at 8 MHz.
- Arduino Nano-compatible hardware.
- RFM96/RFM95 LoRa radio.
- RadioHead RH_RF95.
- Battery-powered operation.
- Physical button wake-up.
- Mail detection.
- Remote door-opening request generation.

The mailbox is normally powered down or in its lowest-power hardware state.

It wakes following physical activation, performs its work, communicates with the bridge, and returns to low-power operation.

The bridge remains powered and listening for mailbox transmissions.

### RadioHead framing

The mailbox uses RadioHead RH_RF95, which automatically adds a four-byte RadioHead header.

The bridge uses RadioLib and must explicitly handle the binary packet.

The established mailbox header is:

```text
FF FF 00 00
```

The bridge must:

1. Receive the packet into a binary buffer.
2. Determine its actual received length.
3. Validate the four-byte RadioHead header.
4. Remove the header.
5. Extract the JSON payload.
6. Parse the JSON only after removing the header.

Do not construct a String from the raw packet before removing the header.

Do not use a null-terminated String as the raw receive buffer.

Do not assume the first zero byte is the end of the received packet.

Preserve the established mailbox framing.

If the actual RadioHead header behavior is incompatible with the supplied implementation, explain the exact reason before changing it.

### Important packet-length requirement

Check the actual RadioLib 8.0.0 receive API and its packet-length semantics.

Ensure that:

- The receive buffer cannot overflow.
- The reported packet length is validated against the buffer capacity.
- The four-byte header is included in the physical packet length.
- The application JSON length is calculated correctly.
- No out-of-bounds null terminator is written.
- The application payload does not exceed 240 bytes.

Do not assume that `radio.getPacketLength()` has the same semantics in every receive mode without checking the library API.

---

## 12. Mailbox event protocol

Support these commands:

- `mail`
- `open_door`
- `heartbeat`

Example mail event:

```json
{
  "from": "mailbox",
  "origin": "mailbox",
  "to": "bridge",
  "id": 12345,
  "cmd": "mail",
  "count": 1,
  "battery_mv": 3850,
  "hops": 0,
  "path": ["mailbox"]
}
```

Example door-opening request:

```json
{
  "from": "mailbox",
  "origin": "mailbox",
  "to": "bridge",
  "id": 12346,
  "cmd": "open_door",
  "count": 5,
  "battery_mv": 3850,
  "hops": 0,
  "path": ["mailbox"]
}
```

Example heartbeat:

```json
{
  "from": "mailbox",
  "origin": "mailbox",
  "to": "bridge",
  "id": 12347,
  "cmd": "heartbeat",
  "count": 0,
  "battery_mv": 3075,
  "hops": 0,
  "path": ["mailbox"]
}
```

The mailbox sends the same message ID and payload on retries.

The ID is a nonzero `uint32_t` and persists across mailbox power cycles using EEPROM.

The path begins with `mailbox`.

Repeaters may append their names and increment `hops`.

Publish the original mailbox JSON unchanged to:

```text
lorabridge/rx/mailbox
```

### Door-opening safety requirement

The bridge must not automatically activate a relay or execute a door-opening action.

An `open_door` event is a request for Home Assistant.

The bridge must:

1. Validate the event.
2. Publish the original event to MQTT.
3. Send the mailbox ACK after successful MQTT publication.
4. Avoid activating a relay.
5. Avoid publishing a hardcoded Domoticz door command.

**Important source discrepancy:** The supplied source currently publishes a hardcoded Domoticz command to `domoticz/out` when it receives `open_door`. Remove this behavior. The final implementation must not execute that action automatically.

---

## 13. Mailbox message validation

Implement or retain a clearly defined mailbox processing function:

```cpp
void processMailboxMessage(
    JsonDocument& doc,
    bool radioHeadMailbox,
    int rxEntry
);
```

Recognize a mailbox message when:

- `cmd` is a string.
- `to == "bridge"`.
- `origin == "mailbox"`.

Validate:

- `from == "mailbox"`.
- `origin == "mailbox"`.
- `to == "bridge"`.
- `cmd` is exactly `mail`, `open_door` or `heartbeat`.
- `id` is a nonzero `uint32_t`.
- `count` is an integer.
- `battery_mv` is an integer.
- `hops` is an integer.
- `path` is an array.
- Path length is between 1 and 6.
- First path entry is `mailbox`.
- Every path entry is a valid node name.
- Route consistency is checked where practical.

For route consistency, verify:

```text
hops == path.size() - 1
```

unless inspection of the existing repeater protocol establishes a different definition.

Use appropriate integer validation.

Do not accidentally reject valid heartbeat messages because `count` is zero or because their command differs from `mail`.

Reject malformed messages without MQTT publication or ACK.

Do not allow incorrectly addressed messages to trigger mailbox ACK generation.

---

## 14. Mailbox MQTT publication and acknowledgement

For a new valid mailbox message:

1. Require an active MQTT connection.
2. Publish the original received JSON unchanged to `lorabridge/rx/mailbox`.
3. Check the return value of `mqtt.publish()`.
4. Only after successful MQTT publication submission, remember the message ID.
5. Transmit an ACK to the mailbox.

If MQTT is disconnected or publication fails:

- Do not remember the ID.
- Do not ACK the message.
- Allow the mailbox to retry.

A successful `mqtt.publish()` return value confirms client-side submission. It does not prove that Home Assistant processed the message.

### Duplicate messages

If an ID is already in the duplicate cache:

1. Do not publish the message again.
2. Transmit the ACK again.

This permits a mailbox retry to succeed if the original ACK was lost.

Do not claim exactly-once delivery.

The duplicate cache is a limited RAM-based mechanism, not permanent storage.

### MQTT and ACK ordering

The ACK must not be sent before the MQTT publication has returned success.

The mailbox ACK must be transmitted immediately after successful MQTT publication.

A queued Floor5 command must not interrupt mailbox ACK generation.

---

## 15. Mailbox duplicate cache

Use a RAM-based ring buffer containing 16 recently published mailbox message IDs.

Provide:

```cpp
bool mailboxMessageSeen(uint32_t id);
void rememberMailboxMessage(uint32_t id);
```

Requirements:

- Remember only after successful MQTT publication submission.
- Do not remember rejected messages.
- Do not remember failed MQTT publications.
- Duplicate detection applies to `mail`, `open_door` and `heartbeat`.
- Do not publish duplicate messages again.
- ACK valid duplicates again.
- Cache resets after ESP32 restart.

Home Assistant should also deduplicate critical automation events using the mailbox message ID.

---

## 16. Mailbox ACK generation

After successful MQTT publication of a new mailbox event, generate:

```json
{
  "type": "ack",
  "id": 12345,
  "from": "bridge",
  "to": "mailbox",
  "origin": "mailbox",
  "status": "accepted",
  "path": ["mailbox"],
  "ackPos": 0
}
```

The ACK must:

- Use the original mailbox message ID.
- Set `from` to `bridge`.
- Set `to` to `mailbox`.
- Set `origin` to `mailbox`.
- Set `status` to `accepted`.
- Copy the received route path in its original order.
- Set `ackPos` to `path.size() - 1`.

Do not append `bridge` to the path.

### RadioHead ACK framing

Prepend the four-byte header:

```text
FF FF 00 00
```

Transmit the binary buffer using the correct RadioLib 8.0.0 API.

The JSON ACK must remain intact after the four-byte header.

Validate the complete binary packet length before transmission.

Log:

- Original mailbox message ID.
- ACK JSON.
- Binary packet length.
- RadioLib transmit result.
- RSSI and SNR of the received mailbox message.

A successful RadioLib transmit result means that the bridge's transmission operation succeeded. It does not prove the mailbox received the ACK.

### Transmission implementation

Inspect the actual RadioLib API.

Use the correct overload for binary transmission, including any required buffer length.

Do not assume `radio.transmit(raw, length)` is supported without verifying the installed version.

---

## 17. Multi-hop mailbox routing

The mailbox may communicate directly with the bridge or through an existing mesh repeater.

Example received path:

```json
["mailbox", "floor5"]
```

The bridge constructs the reverse ACK:

```json
{
  "path": ["mailbox", "floor5"],
  "ackPos": 1
}
```

The existing Floor5 repeater should:

1. Recognize its own name at `path[ackPos]`.
2. Decrement `ackPos`.
3. Forward the ACK toward the mailbox.

The mailbox accepts only an ACK matching:

- `type == "ack"`.
- `from == "bridge"`.
- `to == "mailbox"`.
- Original message ID.
- `status == "accepted"`.

### Critical compatibility warning

Inspect the actual Floor5 LoRa-E5 `processAck()` implementation and routing cache before claiming multi-hop mailbox ACK support.

Do not assume the current Floor5 firmware supports the proposed reverse ACK format.

Do not modify Floor5 firmware without authorization.

If the current implementation cannot route the ACK correctly:

- Explain the exact incompatibility.
- Identify the smallest required change.
- Separate direct communication from multi-hop communication.
- Do not claim multi-hop functionality has been verified.

---

## 18. Mailbox retry behavior

The mailbox firmware is responsible for retries.

The bridge must not initiate additional retries for mailbox events.

Expected mailbox behavior:

- Three total attempts.
- 5,000 ms ACK timeout per attempt.
- Same ID and payload on every retry.
- Sleep after successful ACK.
- Sleep after all attempts fail.

The bridge must handle repeated copies of the same event using its duplicate cache.

---

## 19. Web Monitor

Preserve the existing browser-based Web Monitor.

The web monitor is an important existing feature and must not be removed or replaced by a simplified page.

Use the ESP32 `WebServer` implementation.

HTTP server:

```cpp
WebServer server(80);
```

Keep the existing monitor page design and functionality unless a correction is necessary.

### Main monitor page

Serve the monitor page at:

```text
/
```

The page must display:

- Bridge Wi-Fi status.
- Bridge IP address.
- MQTT connection status.
- LoRa radio status.
- Amsterdam local time.
- Uptime.
- Free heap.
- Total LoRa RX count.
- Total LoRa TX count.

### Event history

Maintain the existing circular history:

```cpp
const uint8_t LOG_SIZE = 20;
```

Display the last 20 radio events, newest first.

Include:

- Time.
- Direction.
- From.
- To.
- Command.
- Message ID.
- Last hop.
- Hops.
- Route.
- RSSI.
- SNR.
- MQTT status.
- ACK status.
- Details.
- Original JSON payload.

Keep the existing `RadioEvent` structure and event-history functionality where practical.

### API endpoint

Preserve:

```text
/api/messages
```

Return JSON containing:

- Wi-Fi status.
- IP address.
- MQTT status.
- Radio readiness.
- Local time.
- Uptime.
- Free heap.
- RX and TX counters.
- Event history.

### Browser behavior

- Refresh every 2 seconds.
- Do not cache API responses.
- Display the newest event first.
- Show full JSON in expandable details.
- Use `textContent` for received values.
- Do not insert received LoRa or MQTT content using unsafe HTML injection.

### Web monitor corrections

Review:

- JSON document capacity.
- Response buffer size.
- Event-history memory use.
- String allocations.
- JSON serialization.
- HTTP response handling.
- Browser refresh behavior.

The web monitor must not interfere with LoRa reception, mailbox ACK priority, MQTT processing or OTA.

Do not expose MQTT credentials or other secrets through the monitor.

---

## 20. Event logging and diagnostics

Use Serial:

```cpp
Serial.begin(115200);
```

Preserve the existing event-history structure and logging functions:

```cpp
struct RadioEvent;
int logRadioEvent(...);
void setMqttStatus(...);
void setAckStatus(...);
void setDetail(...);
```

Preserve the existing event counters:

```cpp
uint32_t totalRx;
uint32_t totalTx;
```

Record:

- Event timestamp in milliseconds.
- Unix epoch when NTP is available.
- Direction.
- From.
- To.
- Command.
- Last hop.
- Route.
- Hops.
- ACK position.
- Message ID.
- RSSI.
- SNR.
- MQTT status.
- ACK status.
- Details.
- Payload.

Ensure event logging does not corrupt older entries or write outside fixed-size character arrays.

Use safe string-copying methods.

Do not store secrets in the event history.

### Serial diagnostics

Log:

- Wi-Fi connection and IP.
- OTA start, progress and errors.
- MQTT connection and reconnection.
- LoRa initialization and configuration.
- LoRa receive and transmit results.
- Raw packet length.
- RadioHead header detection.
- RSSI and SNR.
- Heartbeats.
- ACK reception.
- Command queue state.
- Retry attempts.
- Timeouts.
- Mesh route information.
- Mailbox event validation.
- Mailbox message IDs.
- MQTT publication success or failure.
- Duplicate detection.
- Mailbox ACK JSON.
- Binary ACK packet length.
- ACK transmit result.
- Web monitor initialization.

Example:

```text
[RX] Raw length: 137
[MAILBOX] RadioHead header removed
[MAILBOX] JSON parsed
[MAILBOX] Message ID: 17
[MAILBOX] Command: heartbeat
[MAILBOX] MQTT publish: success
[MAILBOX] ACK TX: {"type":"ack",...}
[MAILBOX] Binary length: 96
[MAILBOX] ACK result: 0
```

Do not claim remote ACK reception based only on the bridge transmit result.

---

## 21. NTP and Amsterdam local time

Preserve the existing NTP functionality.

Use:

```cpp
const char* TIME_ZONE = "CET-1CEST,M3.5.0/2,M10.5.0/3";
const char* NTP_SERVER_1 = "nl.pool.ntp.org";
const char* NTP_SERVER_2 = "pool.ntp.org";
```

Configure time using the ESP32-compatible API:

```cpp
configTzTime(
    TIME_ZONE,
    NTP_SERVER_1,
    NTP_SERVER_2
);
```

Preserve the existing:

```cpp
String amsterdamTime(time_t epoch);
void setupNTP();
```

Use Amsterdam local time for the event monitor when NTP is available.

If time is unavailable, use uptime-based timestamps.

Do not block LoRa reception waiting for NTP.

---

## 22. Main loop and scheduling

Preserve the existing main-loop functionality.

The current implementation includes:

```cpp
void loop() {
    ArduinoOTA.handle();

    if (otaInProgress) return;

    maintainWiFi();
    connectMQTT();

    if (mqtt.connected()) {
        mqtt.loop();
    }

    server.handleClient();

    receiveLoRa();

    processPendingCommand();

    server.handleClient();

    ArduinoOTA.handle();
}
```

Retain:

- OTA handling.
- Wi-Fi maintenance.
- MQTT connection management.
- MQTT callback processing.
- Web server processing.
- LoRa reception.
- Pending command processing.

### Mailbox ACK priority

A mailbox ACK is time-sensitive.

Ensure that:

1. A mailbox ACK is transmitted immediately after successful MQTT publication.
2. The MQTT callback never transmits LoRa packets.
3. A queued Floor5 command cannot interrupt mailbox ACK generation.
4. No other LoRa transmission starts before the mailbox ACK transmission has completed.
5. The existing Floor5 command retry behavior remains unchanged.

Mailbox ACK generation must occur synchronously within mailbox receive processing, after MQTT publication succeeds.

If necessary, introduce a small scheduling or priority mechanism without redesigning the existing queue.

Avoid unnecessary blocking delays.

Use bounded LoRa receive operations.

Check whether the chosen RadioLib receive implementation blocks for the full timeout and assess the impact on MQTT, web-server and OTA responsiveness.

---

## 23. Memory, buffers and reliability

The target is ESP32, not ESP8266.

Nevertheless, memory usage and packet handling must be reviewed carefully.

Check:

- LoRa receive buffer size.
- Maximum application payload.
- RadioHead header overhead.
- MQTT buffer size.
- ArduinoJson document capacity.
- Web monitor response size.
- Event-history storage.
- String allocations.
- Fixed-size character arrays.
- Stack usage.
- Buffer boundaries.
- JSON serialization.
- MQTT publication limits.

The maximum application JSON payload is 240 bytes.

The four-byte RadioHead header is additional framing overhead.

Do not truncate received JSON.

Do not parse invalid or incomplete packets.

Do not use an unsafe conversion from arbitrary binary data to String.

Ensure the implementation does not overflow a buffer when appending a null terminator.

---

## 24. Existing functionality that must remain unchanged

Preserve all of the following:

- TTGO T-Beam ESP32 target.
- Confirmed SX1276 GPIO configuration.
- WiFiManager configuration.
- Wi-Fi reconnection.
- ArduinoOTA.
- MQTT broker settings and topics.
- MQTT Last Will.
- Bridge status publication.
- Bridge IP publication.
- LoRa frequency and modulation settings.
- Bridge TX power of 14 dBm.
- Existing Floor5 MQTT-to-LoRa command queue.
- Three command transmission attempts.
- Five-second command ACK timeout.
- Matching Floor5 ACK recognition.
- Clean MQTT ACK publication.
- Heartbeat forwarding.
- Ordinary telemetry forwarding.
- Mesh command logging and ignoring.
- No mesh repeating by the bridge.
- Mailbox binary RadioHead packet handling.
- Mailbox message validation.
- Mailbox MQTT publication.
- Mailbox duplicate detection.
- Mailbox ACK generation.
- Web Monitor.
- Twenty-entry event history.
- RSSI and SNR logging.
- Amsterdam local time.
- NTP synchronization.
- Free heap reporting.
- Uptime reporting.

Do not silently remove, simplify or rewrite existing working features.

---

## 25. Required deliverables

Generate a complete PlatformIO project:

```text
LoRaBridge/
├── platformio.ini
├── include/
│   └── secrets.h
└── src/
    └── main.cpp
```

`secrets.h` must contain MQTT credential placeholders only.

The deliverables must include:

1. Complete `platformio.ini`.
2. Complete `src/main.cpp`.
3. Complete `include/secrets.h` template.
4. All global variables and required declarations.
5. Wi-Fi and MQTT management.
6. OTA handling.
7. NTP configuration.
8. LoRa initialization and reception.
9. Correct binary RadioHead mailbox packet handling.
10. Mailbox message validation.
11. MQTT mailbox event publication.
12. Mailbox duplicate detection.
13. Mailbox ACK generation and transmission.
14. Existing Floor5 command queue.
15. Existing ACK processing.
16. Existing heartbeat and telemetry forwarding.
17. Complete Web Monitor HTML and JavaScript.
18. Complete event-history functionality.
19. Complete `setup()`.
20. Complete `loop()`.

No pseudocode.

No omitted functions.

No unexplained placeholders except credentials and genuinely environment-specific values.

Do not put a second firmware copy inside `src/`.

The project must be copy-paste ready.

---

## 26. Source inspection and code review

Before generating the final project:

1. Read the supplied source completely.
2. Compare the implementation with every requirement.
3. Identify existing defects.
4. Identify API incompatibilities.
5. Identify protocol incompatibilities.
6. Identify unsafe memory operations.
7. Identify incorrect validation.
8. Identify scheduling and timing problems.
9. Identify conflicting behavior.
10. Make the smallest necessary corrections.
11. Check for duplicate globals and functions.
12. Check for exactly one `setup()` and one `loop()`.
13. Check all function declarations and definitions.
14. Check all required library includes.
15. Check all buffer sizes.
16. Check the final MQTT topics and payloads.
17. Check the final LoRa configuration.
18. Review the final source for missing braces and incomplete functions.
19. Explain every significant modification.

Pay particular attention to these known source discrepancies:

### A. Radio power

The supplied source sets 20 dBm.

The final project requires 14 dBm.

Correct it.

### B. RadioLib API

The supplied source uses `ConfigLoRa_t` and `radio.begin(config)`.

Verify whether this is supported by the actual installed RadioLib 8.0.0 version.

If not, replace it with the documented SX1276 initialization API.

### C. Mailbox door action

The supplied source publishes a hardcoded Domoticz command for `open_door`.

Remove this behavior.

The bridge must publish the request to MQTT and ACK it, without executing the door action.

### D. Mailbox integer validation

Review `count`, `battery_mv`, `hops` and `id` validation.

Ensure that the selected ArduinoJson checks accept the intended values and reject invalid types and out-of-range values.

### E. Radio receive buffer

Review the use of `radio.receive()`, `radio.getPacketLength()` and the raw binary buffer.

Ensure that the actual packet length and null termination are handled safely.

### F. RadioHead ACK transmission

Verify that the selected RadioLib binary transmit API supports the exact buffer and length used.

### G. Mailbox route validation

Verify `hops` and `path` consistency.

Do not silently accept malformed routes.

### H. Web Monitor event logging

Ensure that RX/TX event indexing remains correct when the circular history wraps.

Ensure that status updates refer to the correct event entry.

### I. ACK status matching

Ensure that an ACK only cancels the command queue when its ID, sender and destination match the active command.

### J. MQTT publication

Distinguish between MQTT being connected and `mqtt.publish()` successfully submitting a message.

Do not ACK mailbox events after a failed MQTT publication.

---

## 27. Required validation

Review the final implementation for:

- RadioLib 8.0.0 API compatibility.
- ArduinoJson 7.4.3 API compatibility.
- ESP32 Arduino framework compatibility.
- PlatformIO board compatibility.
- Binary packet handling.
- Four-byte RadioHead header handling.
- Maximum packet length.
- JSON document capacity.
- Correct `uint32_t` message IDs.
- Correct mailbox validation.
- Correct MQTT publication behavior.
- Duplicate cache behavior.
- ACK packet framing.
- ACK route construction.
- Existing Floor5 ACK matching.
- MQTT reconnect behavior.
- OTA behavior.
- Web Monitor behavior.
- NTP behavior.
- Memory usage.
- Blocking operations and timing.
- Radio TX power.
- Main-loop scheduling.
- Mailbox ACK priority.

Clearly distinguish:

- Code reviewed.
- Compilation verified.
- Direct mailbox communication tested.
- Multi-hop mailbox communication tested.
- MQTT/Home Assistant integration tested.
- Web Monitor tested.
- OTA tested.

Do not claim compilation or physical hardware testing unless actually performed.

Do not claim multi-hop ACK functionality without inspecting and testing the actual Floor5 implementation.

---

## 28. Required test sequence

### Test 1 – ESP32 and SX1276 initialization

Verify:

- Correct board selection.
- Correct SPI pins.
- RadioLib initialization succeeds.
- Frequency is 868.4 MHz.
- Bandwidth is 125 kHz.
- Spreading factor is 7.
- Coding rate is 4/5.
- Sync word is 0x12.
- TX power is 14 dBm.

### Test 2 – Wi-Fi and MQTT

Verify:

- WiFiManager starts.
- Configuration AP is available.
- ESP32 connects to Wi-Fi.
- IP address is assigned.
- MQTT connects.
- Last Will is configured.
- Online status is published.
- IP address is published.
- MQTT reconnect works.

### Test 3 – Existing Floor5 command

Send a Floor5 MQTT pulse command.

Verify:

- Command enters queue.
- LoRa transmission succeeds.
- Floor5 receives the command.
- Floor5 returns an ACK.
- Bridge recognizes the ACK.
- Clean MQTT ACK is published.
- Existing relay behavior remains unchanged.

### Test 4 – Direct mailbox mail event

Send a mailbox `mail` event.

Verify:

- Binary RadioHead packet is received.
- Four-byte header is detected and removed.
- JSON is parsed correctly.
- Message is validated.
- Original JSON is published to `lorabridge/rx/mailbox`.

### Test 5 – Direct mailbox ACK

Verify:

- Bridge creates the correct ACK.
- Original message ID is retained.
- Original path is copied.
- Correct `ackPos` is set.
- RadioHead header is prepended.
- Binary length is correct.
- RadioLib transmits successfully.
- Mailbox receives and accepts the ACK.

### Test 6 – Missing ACK and retries

Simulate a lost ACK.

Verify:

- Mailbox retries with the same ID.
- Bridge detects duplicate messages.
- MQTT event is not published repeatedly.
- Bridge sends another ACK.
- Mailbox eventually receives the ACK or exhausts its retries.

### Test 7 – Door-opening request

Send an `open_door` event.

Verify:

- Bridge validates the event.
- MQTT event is published.
- Bridge sends an ACK.
- Bridge does not activate a relay.
- Bridge does not publish a hardcoded Domoticz action.
- Home Assistant receives the request.

### Test 8 – Mailbox heartbeat

Verify:

- Heartbeat is accepted.
- Battery voltage is included in the MQTT payload.
- Heartbeat receives an ACK.
- Heartbeat is not rejected by the mailbox command filter.

### Test 9 – Multi-hop mailbox event

Test:

```text
Mailbox → Floor5 → Bridge
```

Verify:

- Message path is correct.
- Original JSON is published.
- Reverse ACK path is constructed correctly.

### Test 10 – Multi-hop reverse ACK

Test:

```text
Bridge → Floor5 → Mailbox
```

Verify that Floor5 processes `ackPos` correctly and forwards the ACK.

Do not claim this test passes without actual verification.

### Test 11 – Web Monitor

Verify:

- Web page loads.
- API returns valid JSON.
- Wi-Fi status is correct.
- MQTT status is correct.
- Radio status is correct.
- Amsterdam time is displayed when available.
- Uptime and free heap are displayed.
- RX/TX counters are correct.
- Event history displays the newest event first.
- Event history wraps correctly after 20 entries.
- JSON payloads can be expanded.
- Page refreshes every two seconds.

### Test 12 – OTA

Verify:

- OTA hostname is correct.
- OTA starts successfully.
- MQTT is disconnected.
- Radio enters sleep mode.
- Progress is displayed.
- Successful OTA completes.
- OTA errors trigger restart.

### Test 13 – Regression test

Verify:

- Existing Floor5 commands still work.
- Existing Floor5 ACKs still work.
- MQTT retry behavior is unchanged.
- Wi-Fi reconnection works.
- OTA works.
- Web Monitor works.
- Mailbox events work.
- The bridge does not become a mesh repeater.

---

## 29. Final design requirements

The ESP32 TTGO T-Beam is the always-powered communication gateway between Home Assistant/MQTT and the LoRa devices.

The mailbox is an ultra-low-power battery-powered device that wakes on physical activation, reports mail or door-opening requests, waits for an ACK and returns to its low-power state.

The bridge must reliably receive these events, publish them to MQTT and acknowledge them.

The bridge must preserve existing Floor5 functionality.

The bridge must not automatically execute mailbox door-opening requests.

The Web Monitor must remain available and provide useful diagnostics without interfering with normal bridge operation.

### Final instruction

Deliver a complete, compilable **LoRaBridge V2 PlatformIO project for ESP32 TTGO T-Beam + SX1276**.

Use the supplied source code as the starting point.

Preserve all working features, correct identified defects, use the existing mailbox protocol, make the smallest necessary changes and clearly identify anything that cannot be verified without actual hardware or the existing Floor5 firmware.

Do not provide pseudocode or partial source files.

Do not claim tests or compilation that have not actually been performed.

tada!