# Project: LoRaBridge V2 – ESP8266 LoRa, MQTT, Wi-Fi and OTA Bridge with Mailbox Integration

## 1. Project objective

Develop a complete, reliable PlatformIO firmware project for an ESP8266-based LoRa-to-MQTT bridge.

The bridge connects three systems:

1. **Home Assistant / MQTT:** Receives mailbox notifications and sends commands.
2. **Battery-powered mailbox:** An ATmega328P at 8 MHz with an RFM96/RFM95 radio.
3. **Existing LoRa mesh nodes:** Including the Floor5 LoRa-E5 node, which must retain its existing functionality.

The bridge must support:

- Wi-Fi connectivity.
- WiFiManager configuration.
- MQTT communication.
- ArduinoOTA firmware updates.
- LoRa transmission and reception.
- Existing MQTT-to-LoRa command queue and ACK handling.
- Mailbox notifications.
- Mailbox ACK generation.
- Mailbox duplicate detection.
- Mailbox heartbeat reception.
- Existing mesh telemetry and heartbeat forwarding.

**Priority:** Preserve the existing working LoRaBridge V2 firmware. Make only the smallest changes necessary to integrate the mailbox.

Do not redesign the existing architecture unnecessarily.

Do not modify the existing Floor5 LoRa-E5 firmware unless explicitly authorized.

---

## 2. Hardware and development environment

### Bridge hardware

- Microcontroller: ESP8266.
- LoRa radio: SX1276-compatible RFM95/RFM96.
- Radio library: RadioLib 8.0.0.
- Framework: Arduino.
- Development environment: PlatformIO.

### Exact LoRa pin configuration

Use this existing configuration:

```cpp
SX1276 radio = new Module(15, 5, 4, RADIOLIB_NC);
```

Pin assignments:

| Function | ESP8266 GPIO |
|---|---:|
| LoRa CS | 15 |
| LoRa DIO0 | 5 |
| LoRa RESET | 4 |
| LoRa DIO1 | Not connected |

Do not change these connections.

### LoRa radio configuration

Use the following settings:

| Parameter | Value |
|---|---|
| Frequency | 868.4 MHz |
| Bandwidth | 125 kHz |
| Spreading factor | SF7 |
| Coding rate | 4/5 |
| Sync word | 0x12 |
| TX power | 14 dBm |
| Preamble length | 8 |
| Maximum application packet | 240 bytes |

Use the existing working RadioLib configuration and the correct RadioLib 8.0.0 API.

The bridge must not use LoRaWAN.

The bridge must not act as a mesh repeater.

Do not change the bridge's 14 dBm transmit power.

---

## 3. Mailbox hardware and compatibility

The mailbox consists of:

- ATmega328P running at 8 MHz.
- Arduino Nano-compatible hardware.
- RFM96/RFM95 LoRa radio.
- RadioHead RH_RF95 for mailbox communication.
- Battery-powered operation.
- Physical button wake-up.
- Mail detection.
- Remote door-opening request generation.

The mailbox is normally completely powered down or in its lowest-power hardware state. It wakes following a physical activation, performs its work, communicates with the bridge, and returns to its low-power state.

The bridge remains powered and listening for mailbox transmissions.

### Important protocol compatibility

The mailbox uses the RadioHead RH_RF95 library, which automatically adds a four-byte RadioHead header.

The bridge uses RadioLib, so it must explicitly receive and interpret the binary packet.

The mailbox's current RadioHead header is:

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

Do not receive RadioHead packets into a null-terminated String buffer. Zero bytes in the RadioHead header can truncate the packet.

**Important:** Do not silently change the established mailbox framing. If the RadioHead address or header behavior requires adjustment, explain the compatibility issue before changing it.

---

## 4. Wi-Fi and WiFiManager

Preserve the existing Wi-Fi configuration.

Use WiFiManager with:

- Configuration AP name: `LoRaBridge-Setup`
- ESP8266 hostname: `LoraMqttBridgeA`
- Station mode.
- Automatic connection using saved credentials.
- Automatic reconnect.
- Initial connection through `wifiManager.autoConnect()`.

If initial Wi-Fi connection fails, restart the ESP8266.

Retry Wi-Fi connectivity every 10,000 ms.

Do not repeatedly block the main loop while waiting for Wi-Fi.

Log:

- Connection status.
- Assigned IP address.
- Reconnection attempts.
- Connection failures.

---

## 5. ArduinoOTA

Preserve existing ArduinoOTA functionality.

Use hostname:

```cpp
LoraMqttBridgeA
```

During OTA:

1. Set `otaInProgress = true`.
2. Disconnect MQTT.
3. Put the LoRa radio into sleep mode.
4. Display OTA progress through Serial.
5. Restart the ESP8266 if OTA fails.
6. Service OTA regularly in the main loop.

Do not process normal LoRa or MQTT commands while an OTA operation is active.

---

## 6. MQTT configuration

Use the existing broker:

| Setting | Value |
|---|---|
| Broker | 192.168.1.11 |
| Port | 1883 |
| Client ID | LoRaBridgeA |
| Keepalive | 30 seconds |
| Buffer size | 512 bytes |
| Reconnect interval | 5000 ms |

Keep MQTT credentials as placeholders:

```cpp
const char* MQTT_USER = "YOUR_MQTT_USERNAME";
const char* MQTT_PASSWORD = "YOUR_MQTT_PASSWORD";
```

Never reproduce real credentials from uploaded source files.

### MQTT Last Will and status

Use:

```text
lorabridge/status
```

On successful connection, publish retained:

```text
online
```

Configure the MQTT Last Will as retained:

```text
offline
```

### MQTT topics

| Purpose | Topic |
|---|---|
| Incoming commands | `lorabridge/tx` |
| Node telemetry | `lorabridge/rx/<node>` |
| Node ACK and command status | `lorabridge/ack/<node>` |
| Bridge status | `lorabridge/status` |

Preserve these topics exactly.

---

## 7. Existing MQTT-to-LoRa command queue

The existing command queue must remain functionally unchanged.

MQTT commands look like:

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

- JSON packet length.
- Destination node.
- Command ID as `uint32_t`.
- Node names between 1 and 32 characters.
- Allowed node-name characters: letters, digits, underscore and hyphen.

### Queue behavior

Only one command may be pending.

Maintain the existing state variables:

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
- Use `radio.transmit(activePacket)`.
- Maximum three attempts.
- Wait 5,000 ms for an ACK after each attempt.
- Use the same message ID and packet for every retry.
- Use `millis()` scheduling, not blocking `delay()`.
- After the third unsuccessful attempt, publish `timeout` and clear the queue.

Do not modify this existing behavior as part of mailbox integration.

---

## 8. Existing LoRa ACK processing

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

Do not publish the original LoRa ACK JSON directly to MQTT.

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

Preserve existing `queued`, `busy`, and `timeout` messages.

Do not break the existing Floor5 ACK processing.

---

## 9. Receiving existing LoRa packets

Preserve the existing packet handling.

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

For any JSON containing a string `cmd` that is not an addressed mailbox event:

1. Validate the destination.
2. Log the route to Serial.
3. Ignore the command.
4. Do not publish it to MQTT.
5. Do not forward it.

The bridge is not a mesh repeater.

### Mailbox exception

Mailbox events must be identified and processed before the generic mesh-command ignore logic.

Mailbox events must not be discarded as ordinary forwarded mesh commands.

---

## 10. Mailbox event protocol

The mailbox sends events to the bridge for Home Assistant.

The bridge must support:

- `mail`
- `open_door`
- `heartbeat`

The bridge must not automatically activate a relay when it receives `open_door`.

Home Assistant decides what action to take.

### Mail event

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

### Door-opening request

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

### Heartbeat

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

The bridge publishes the received mailbox JSON unchanged to:

```text
lorabridge/rx/mailbox
```

Do not translate `open_door` into a LoRa relay pulse.

Do not automatically send commands to another mesh node.

---

## 11. Mailbox message validation

Implement:

```cpp
void processMailboxMessage(JsonDocument& doc);
```

Call it before the generic mesh-command ignore logic.

Recognize a mailbox message when:

- `cmd` is a string.
- `to == "bridge"`.
- `origin == "mailbox"`.

Validate:

- `from == "mailbox"`.
- `origin == "mailbox"`.
- `to == "bridge"`.
- `cmd` is exactly `mail`, `open_door`, or `heartbeat`.
- `id` is a nonzero `uint32_t`.
- `count` is an integer.
- `battery_mv` is an integer.
- `path` is an array.
- The first path entry is `mailbox`.
- The path contains no more than six entries.
- Every path entry is a valid node name.
- `hops` is an integer.
- Route consistency is checked where practical.

Reject malformed messages without MQTT publication or ACK.

Do not allow malformed or incorrectly addressed messages to trigger mailbox ACK generation.

### Heartbeat-specific validation

Heartbeat messages must be accepted and published.

They must not be rejected simply because their command is not `mail` or `open_door`.

Heartbeat messages must also receive an ACK if they pass validation and are successfully published to MQTT.

---

## 12. Mailbox MQTT publication and acknowledgement

For a new, valid mailbox message:

1. Require an active MQTT connection.
2. Publish the original received JSON unchanged to `lorabridge/rx/mailbox`.
3. Check the return value of `mqtt.publish()`.
4. Only after successful MQTT publication submission, remember the message ID.
5. Transmit an ACK to the mailbox.

If MQTT is disconnected or publication fails:

- Do not remember the ID.
- Do not ACK the message.
- Allow the mailbox to retry.

This ensures that the mailbox is not told its message was accepted when the bridge could not submit it to MQTT.

### Duplicate messages

If a message ID is already in the duplicate cache:

1. Do not publish the message again.
2. Transmit the ACK again.

This allows a mailbox retry to succeed if the original ACK was lost.

Do not claim exactly-once delivery.

`mqtt.publish()` returning true confirms client-side submission, not that Home Assistant has processed the message.

---

## 13. Mailbox duplicate cache

Implement a RAM-based ring buffer containing 16 recently published mailbox message IDs.

Provide functions such as:

```cpp
bool mailboxMessageSeen(uint32_t id);
void rememberMailboxMessage(uint32_t id);
```

Requirements:

- Remember only after successful MQTT publication submission.
- Do not remember rejected or failed messages.
- Duplicate detection must work for `mail`, `open_door`, and `heartbeat`.
- Do not publish duplicates again.
- ACK valid duplicates again.

The cache resets when the ESP8266 restarts.

Home Assistant should also deduplicate critical automation events using the mailbox message ID.

---

## 14. Mailbox ACK generation

After a valid new mailbox message has been successfully submitted to MQTT, generate an ACK.

Example direct ACK:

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
- Have `from` set to `bridge`.
- Have `to` set to `mailbox`.
- Have `origin` set to `mailbox`.
- Have `status` set to `accepted`.
- Copy the received route path in its original order.
- Set `ackPos` to `path.size() - 1`.

Do not append `bridge` to the path.

### ACK transmission

The mailbox uses RadioHead framing.

The bridge must prepend the four-byte RadioHead header:

```text
FF FF 00 00
```

Then transmit the binary buffer using the correct RadioLib 8.0.0 API.

The JSON ACK must remain intact after the four-byte header.

Log:

- Mailbox message ID.
- ACK JSON.
- Binary packet length.
- RadioLib transmit result.
- RSSI and SNR of the received mailbox message.

A successful RadioLib transmit result means the bridge transmission operation succeeded. It does not by itself prove the mailbox received the ACK.

---

## 15. Multi-hop mailbox routing

The mailbox may communicate directly with the bridge or through an existing mesh repeater.

Example received path:

```json
["mailbox", "floor5"]
```

The bridge must construct the reverse ACK using:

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
- The original message ID.
- `status == "accepted"`.

### Critical compatibility warning

The existing LoRa-E5 firmware's `processAck()` implementation and routing cache must be checked before claiming multi-hop mailbox ACK support.

Do not modify the Floor5 firmware without authorization.

If the current implementation cannot route this ACK correctly, explain the exact incompatibility and identify the smallest required change.

Direct mailbox-to-bridge ACK operation and multi-hop ACK operation must be treated as separate test cases.

---

## 16. Mailbox retry behavior

The mailbox firmware is responsible for retries.

The bridge must not initiate additional retries for mailbox events.

Expected mailbox behavior:

- Three total attempts.
- 5,000 ms ACK timeout per attempt.
- Same ID and payload on every retry.
- Sleep after successful ACK.
- Sleep after all attempts fail.

The bridge must handle repeated copies of the same mailbox event using its duplicate cache.

---

## 17. Main loop requirements

Preserve the existing main-loop order:

```cpp
void loop() {
    ArduinoOTA.handle();

    if (otaInProgress) {
        return;
    }

    maintainWiFi();
    connectMQTT();

    if (mqtt.connected()) {
        mqtt.loop();
    }

    receiveLoRa();
    processPendingCommand();

    ArduinoOTA.handle();
}
```

Maintain bounded LoRa reception.

Avoid unnecessary blocking delays.

Do not transmit a queued Floor5 command inside the MQTT callback.

### ACK priority

A mailbox ACK is time-sensitive because the mailbox is waiting for it.

Ensure that:

- A mailbox ACK is transmitted immediately after successful MQTT publication.
- A queued Floor5 command cannot interrupt mailbox ACK generation.
- The bridge does not start another LoRa transmission before the mailbox ACK has completed.

If needed, introduce a small scheduling or priority mechanism without changing the existing Floor5 retry behavior.

---

## 18. Diagnostics and Serial output

Serial speed:

```cpp
115200
```

Serial is for debugging only.

Log:

- Wi-Fi connection and IP.
- OTA start, progress and errors.
- MQTT connection and reconnection.
- LoRa initialization.
- LoRa receive and transmit results.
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
- Mailbox ACK JSON and transmit result.

Example successful mailbox operation:

```text
[RX] Raw length: 137
[MAILBOX] RadioHead header removed
[MAILBOX] JSON parsed
[MAILBOX] Message ID: 17
[MAILBOX] Command: heartbeat
[MAILBOX] MQTT publish: success
[MAILBOX] ACK TX: {"type":"ack",...}
[MAILBOX] ACK result: 0
```

Do not claim mailbox ACK reception based only on the bridge transmit result.

---

## 19. Existing functionality that must remain unchanged

Preserve:

- WiFiManager configuration.
- Wi-Fi reconnection.
- ArduinoOTA.
- MQTT broker settings and topics.
- MQTT Last Will.
- Bridge status publication.
- LoRa configuration.
- Bridge TX power of 14 dBm.
- Existing Floor5 MQTT-to-LoRa command queue.
- Three command transmission attempts.
- Five-second command ACK timeout.
- Matching Floor5 ACK recognition.
- Clean MQTT ACK publication.
- Heartbeat forwarding.
- Ordinary telemetry forwarding.
- Mesh command logging and ignoring.
- Existing Floor5 relay behavior.
- Existing Floor5 firmware.
- No mesh repeating by the bridge.

Do not silently remove, simplify, or rewrite existing working functions.

---

## 20. PlatformIO configuration

Generate a complete `platformio.ini`.

Use the existing working project's board configuration if its source is provided.

Otherwise, use `esp12e` as an explicit assumption:

```ini
[env:esp12e]
platform = espressif8266
board = esp12e
framework = arduino
monitor_speed = 115200

lib_deps =
    jgromes/RadioLib@8.0.0
    bblanchon/ArduinoJson@7.4.3
    knolleary/PubSubClient
    tzapu/WiFiManager
```

`ESP8266WiFi` and `ArduinoOTA` are supplied by the ESP8266 Arduino framework.

Use APIs compatible with the specified versions.

Do not invent library methods.

---

## 21. Required deliverables

Generate a complete PlatformIO project containing:

```text
LoRaBridge/
├── platformio.ini
└── src/
    └── main.cpp
```

The deliverables must include:

1. Complete `platformio.ini`.
2. Complete `src/main.cpp`.
3. All global variables and required declarations.
4. All required functions.
5. Wi-Fi and MQTT management.
6. OTA handling.
7. LoRa initialization and reception.
8. Correct binary RadioHead mailbox packet handling.
9. Mailbox message validation.
10. MQTT mailbox event publication.
11. Mailbox duplicate detection.
12. Mailbox ACK generation and transmission.
13. Existing Floor5 command queue.
14. Existing ACK processing.
15. Existing heartbeat and telemetry forwarding.
16. Complete `setup()` and `loop()`.

No pseudocode.

No omitted functions.

No unexplained placeholders except MQTT credentials.

Do not put a second firmware copy inside `src/`.

The code must be copy-paste ready.

---

## 22. Source inspection and change control

If I provide the current working bridge source:

1. Read the entire source file.
2. Identify existing functions and behavior.
3. Preserve working code.
4. Make the smallest necessary changes.
5. Add mailbox support without replacing unrelated functionality.
6. Check for duplicate globals and functions.
7. Check that there is exactly one `setup()` and one `loop()`.
8. Review the final source for missing braces, incomplete functions and incorrect declarations.
9. Review the changes against the original source.
10. Explain every significant modification.

Do not generate a replacement based on assumptions when the actual source is available.

Do not modify the existing LoRa-E5 mesh-node firmware unless explicitly authorized.

---

## 23. Required validation

Check the code for:

- RadioLib 8.0.0 API compatibility.
- ArduinoJson 7.4.3 API compatibility.
- Binary packet handling.
- Four-byte RadioHead header handling.
- Maximum packet length.
- JSON buffer capacity.
- Correct message validation.
- Correct `uint32_t` message IDs.
- Correct MQTT publication behavior.
- Duplicate cache behavior.
- ACK packet framing.
- ACK route construction.
- Existing Floor5 ACK matching.
- MQTT reconnect behavior.
- OTA behavior.
- Memory use on ESP8266.
- Blocking operations and timing.

Do not claim compilation or physical hardware testing unless actually performed.

Clearly distinguish:

- Code reviewed.
- Compilation verified.
- Direct mailbox communication tested.
- Multi-hop mailbox communication tested.
- MQTT/Home Assistant integration tested.

---

## 24. Required test sequence

Test in this order:

### Test 1 – Existing Floor5 command

Send a Floor5 MQTT pulse command.

Verify:

- Command enters queue.
- LoRa transmission succeeds.
- Floor5 receives the command.
- Floor5 returns an ACK.
- Bridge recognizes the ACK.
- Clean MQTT ACK is published.
- Existing relay behavior remains unchanged.

### Test 2 – Direct mailbox mail event

Send a mailbox `mail` event.

Verify:

- Binary RadioHead packet received.
- Four-byte header removed.
- JSON parsed correctly.
- Message validated.
- Original JSON published to `lorabridge/rx/mailbox`.

### Test 3 – Direct mailbox ACK

Verify:

- Bridge creates the correct ACK.
- RadioHead header is prepended.
- RadioLib transmits successfully.
- Mailbox receives and accepts the ACK.

### Test 4 – Missing ACK and retries

Simulate a lost ACK.

Verify:

- Mailbox retries with the same ID.
- Bridge detects duplicate messages.
- MQTT event is not published repeatedly.
- Bridge sends another ACK.
- Mailbox eventually receives the ACK or exhausts its retries.

### Test 5 – Door-opening request

Send an `open_door` event generated after five mailbox activations.

Verify:

- Bridge validates the event.
- MQTT event is published.
- Bridge sends an ACK.
- Bridge does not directly activate a relay.
- Home Assistant receives the request.

### Test 6 – Mailbox heartbeat

Verify:

- Heartbeat is accepted.
- Battery voltage is published.
- Heartbeat receives an ACK.
- Heartbeat is not rejected by the mailbox command filter.

### Test 7 – Multi-hop mailbox event

Test:

```text
Mailbox → Floor5 → Bridge
```

Verify:

- Message path is correct.
- Original JSON is published.
- Reverse ACK path is constructed correctly.

### Test 8 – Multi-hop reverse ACK

Test:

```text
Bridge → Floor5 → Mailbox
```

Verify that Floor5 processes `ackPos` correctly and forwards the ACK.

Do not claim this test passes without actual verification.

### Test 9 – Regression test

Verify:

- Existing Floor5 commands still work.
- Existing Floor5 ACKs still work.
- MQTT retry behavior is unchanged.
- Wi-Fi reconnection works.
- OTA works.
- The bridge does not become a mesh repeater.

---

## 25. Final design requirements

The ESP8266 bridge is the always-powered communication gateway between Home Assistant/MQTT and the LoRa devices.

The mailbox is an ultra-low-power battery-powered device that wakes on physical activation, reports mail or door-opening requests, waits for an ACK, and returns to its low-power state.

The bridge must reliably receive these events, publish them to MQTT, and acknowledge them.

The bridge must preserve existing Floor5 functionality and must not automatically execute mailbox door-opening requests.

**Final instruction: Deliver a complete, compilable LoRaBridge V2 PlatformIO project with mailbox integration. Preserve all working features, use the existing protocol, make the smallest necessary changes, and clearly identify anything that cannot be verified without the actual hardware or existing Floor5 firmware.**