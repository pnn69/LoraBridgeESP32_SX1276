# LoRaBridge
## ESP32 TTGO T-Beam / SX1276 Wi-Fi, MQTT and LoRa Gateway

LoRaBridge is an ESP32-based wireless gateway that connects an MQTT-based home automation system to remote LoRa nodes.

The gateway uses a **TTGO T-Beam ESP32 development board with an SX1276 LoRa transceiver**. It receives commands over Wi-Fi and MQTT, transmits them over LoRa, receives acknowledgements and telemetry from remote nodes, and forwards messages to MQTT.

The remote nodes are based on the **Seeed LoRa-E5 Mini**, which uses the STM32WL platform and an integrated LoRa transceiver.

The system is designed to provide reliable communication with remote devices without requiring every node to have a Wi-Fi connection.

In addition to command transmission and acknowledgement handling, the gateway includes Wi-Fi provisioning, MQTT reconnection, OTA firmware updates, a web monitor, event history and mailbox message forwarding.

This document describes the current gateway hardware, software architecture, communication protocol, command processing, acknowledgement system, mailbox integration, monitoring functionality and planned mesh capabilities.

---

# 1. System overview

The system consists of three main components:

1. **LoRaBridge gateway** – an ESP32 TTGO T-Beam that connects to Wi-Fi and MQTT and communicates with LoRa nodes.
2. **LoRa relay nodes** – Seeed LoRa-E5 Mini devices that receive commands, operate relays and return acknowledgements or telemetry.
3. **MQTT broker** – the central message broker connecting the gateway to Home Assistant and other automation systems.

## 1.1 Communication architecture

```text
                  HOME AUTOMATION
                 (Home Assistant)
                         |
                         |
                      MQTT
                         |
                         v
                +------------------+
                |   MQTT BROKER    |
                |  192.168.1.11    |
                +------------------+
                         |
                      Wi-Fi
                         |
                         v
                +------------------+
                |    LoRaBridge    |
                | ESP32 TTGO T-Beam|
                |                  |
                |   Wi-Fi / MQTT   |
                |   RadioLib       |
                |   Web Monitor    |
                |   ArduinoOTA     |
                +------------------+
                         |
                         |
                    LoRa 868 MHz
                         |
             +-----------+-----------+
             |                       |
             v                       v
      +--------------+        +--------------+
      | LoRa-E5 Mini |        | LoRa-E5 Mini |
      |   floor5     |        |   floor1     |
      |              |        |              |
      | Relay output |        | Relay output |
      +--------------+        +--------------+
```

The gateway bridges two communication networks:

- MQTT over Wi-Fi on the local network.
- LoRa radio communication between the gateway and remote nodes.

The relay nodes do not require Wi-Fi or direct access to the MQTT broker.

## 1.2 Main gateway responsibilities

The ESP32 gateway is responsible for:

- Connecting to the configured Wi-Fi network.
- Providing Wi-FiManager setup when network credentials need to be configured.
- Connecting to the MQTT broker.
- Subscribing to the command topic.
- Validating incoming commands.
- Transmitting commands over LoRa.
- Waiting for acknowledgements.
- Retrying commands when acknowledgements are not received.
- Receiving and forwarding node telemetry.
- Processing mailbox messages.
- Publishing mailbox acknowledgements only after successful MQTT delivery.
- Maintaining gateway status and IP information.
- Providing a web monitor and message history.
- Maintaining ArduinoOTA for wireless firmware updates.

The remote nodes are responsible for:

- Receiving LoRa messages.
- Identifying commands addressed to them.
- Executing relay operations.
- Returning acknowledgements.
- Preventing duplicate command execution.
- Maintaining a message cache.
- Supporting repeater forwarding functionality in the node firmware.

---

# 2. Gateway hardware

## 2.1 ESP32 TTGO T-Beam

The gateway hardware consists of:

- ESP32 TTGO T-Beam development board.
- SX1276 LoRa transceiver.
- Wi-Fi connection.
- MQTT connection to the local broker.

The current implementation uses an external `SPIClass` instance configured for VSPI.

GPS and the T-Beam power-management functionality are not used by the current gateway firmware.

## 2.2 SX1276 wiring

The current radio pin configuration is:

| SX1276 signal | ESP32 GPIO |
|---|---:|
| SCK | GPIO5 |
| MISO | GPIO19 |
| MOSI | GPIO27 |
| CS / NSS | GPIO18 |
| RESET | GPIO23 |
| DIO0 | GPIO26 |
| DIO1 | Not connected |

The SPI interface is configured using the ESP32 VSPI peripheral.

The radio module definition uses the configured SPI interface and the SX1276 pin assignments.

The DIO1 interrupt pin is not connected.

The antenna must be connected before transmitting. The radio module must be powered according to the board and transceiver specifications.

## 2.3 Remote node hardware

The remote relay node uses:

- Seeed LoRa-E5 Mini.
- STM32WL microcontroller and integrated LoRa radio.
- Relay driver or relay module.
- Relay connected to pin D9.

The node firmware identifies each device using a unique node name.

Example:

```cpp
#define NODE_NAME "floor5"
#define RELAY_PIN D9

#define RELAY_ON_LEVEL HIGH
#define RELAY_OFF_LEVEL LOW
```

Example node names:

- `floor1`
- `floor2`
- `floor5`

Each node must have a unique name so that commands and acknowledgements can be associated with the correct device.

---

# 3. LoRa radio configuration

The gateway and remote nodes must use matching LoRa physical-layer parameters.

The current gateway configuration is:

| Parameter | Value |
|---|---|
| Frequency | 868.4 MHz |
| Bandwidth | 125 kHz |
| Spreading factor | SF7 |
| Coding rate | 4/5 |
| Sync word | 0x12 |
| TX power | 14 dBm |
| Preamble length | 8 symbols |

The gateway uses RadioLib with the SX1276 transceiver.

The remote nodes use RadioLib with the STM32WL radio.

Although the gateway and nodes use different radio hardware, they communicate using the same LoRa physical-layer settings.

## 3.1 Matching radio settings

LoRa communication requires the transmitting and receiving devices to agree on the relevant radio parameters.

If the frequency, bandwidth, spreading factor, coding rate or sync word does not match, communication may fail.

These parameters should therefore be treated as shared system configuration.

The configured transmit power is 14 dBm. Frequency, transmit power, duty cycle and channel use must comply with the applicable regional radio regulations.

---

# 4. Gateway software architecture

The gateway is developed using PlatformIO and the Arduino framework.

The main software components are:

| Component | Purpose |
|---|---|
| RadioLib 8.0.0 | SX1276 LoRa communication |
| ArduinoJson | JSON parsing and generation |
| PubSubClient | MQTT communication |
| WiFiManager | Wi-Fi configuration |
| ArduinoOTA | Wireless firmware updates |
| ESP32 Web Server functionality | Web monitor and API |
| SPI | Communication with the SX1276 |

The firmware combines these services in the main program loop.

The main loop is responsible for servicing OTA, Wi-Fi, MQTT, LoRa reception, command processing, mailbox handling and web-server activity.

## 4.1 Wi-Fi configuration

WiFiManager provides a configuration access point:

```text
LoRaBridge-Setup
```

When Wi-Fi credentials need to be configured, a user can connect to this access point and enter the network credentials.

The configured hostname is:

```text
LoraMqttBridgeA
```

After successful configuration, the gateway connects to the Wi-Fi network and continues operating normally.

## 4.2 MQTT connection

The gateway connects to the MQTT broker at:

```text
192.168.1.11
```

The current MQTT configuration includes:

| Setting | Value |
|---|---|
| Broker | 192.168.1.11 |
| Port | 1883 |
| Client ID | `LoRaBridgeA` |
| Keepalive | 30 seconds |
| MQTT buffer | 512 bytes |
| Reconnect interval | 5 seconds |

MQTT credentials are configured locally and should not be committed to a public repository.

Sensitive values should be kept in a separate configuration file such as:

```text
include/secrets.h
```

A template file can be provided in the repository without real credentials.

## 4.3 OTA updates

ArduinoOTA allows firmware to be uploaded over Wi-Fi without connecting a programming cable.

The OTA hostname is:

```text
LoraMqttBridgeA
```

OTA handling is called regularly from the main loop.

Normal gateway activity should be suspended or handled safely during an OTA update to avoid interfering with the firmware upload.

---

# 5. MQTT communication

MQTT is the interface between the gateway and the home automation system.

The gateway uses separate topics for commands, node telemetry, acknowledgements and gateway status.

## 5.1 MQTT topics

| Topic | Direction | Purpose |
|---|---|---|
| `lorabridge/tx` | MQTT → Gateway | Commands for remote nodes |
| `lorabridge/rx/<node>` | Gateway → MQTT | Telemetry received from a node |
| `lorabridge/ack/<node>` | Gateway → MQTT | Acknowledgements and command status |
| `lorabridge/status` | Gateway → MQTT | Gateway connection and status |
| `lorabridge/ip` | Gateway → MQTT | Gateway IP information |

The `<node>` part is replaced by the actual node name.

For example:

```text
lorabridge/rx/floor5
lorabridge/ack/floor5
```

MQTT topics do not need to be manually created. They are used automatically when a client publishes or subscribes.

## 5.2 Sending a command

An MQTT client publishes a JSON message to:

```text
lorabridge/tx
```

Example:

```json
{
  "to": "floor5",
  "id": 123,
  "cmd": "pulse",
  "relay": 1,
  "duration": 0.5
}
```

The fields have the following meanings:

| Field | Description |
|---|---|
| `to` | Destination node name |
| `id` | Unique command identifier |
| `cmd` | Command type |
| `relay` | Relay number |
| `duration` | Relay activation time in seconds |

The gateway validates the incoming command and places it in its command-processing state.

The original command packet is preserved for LoRa transmission. The gateway does not unnecessarily reconstruct the JSON contents.

The maximum application payload is 240 bytes. Incoming data must be checked against the available packet and buffer sizes.

## 5.3 Command identifiers

Every command should have a unique ID.

The ID allows the gateway and node to identify which acknowledgement belongs to which command.

Example:

```json
{
  "to": "floor5",
  "id": 124,
  "cmd": "pulse",
  "relay": 1,
  "duration": 1.0
}
```

The next command uses a different ID.

IDs should not be reused while a previous command with the same ID could still be present in the node's duplicate-protection cache.

## 5.4 Node telemetry

Nodes can send JSON messages back to the gateway.

Example:

```json
{
  "from": "floor1",
  "type": "button",
  "button": 1,
  "count": 5
}
```

The gateway reads the `from` field to identify the sending node.

It publishes the original JSON payload to:

```text
lorabridge/rx/floor1
```

The gateway can forward telemetry without understanding every possible application-specific message.

---

# 6. LoRa packet format

The current gateway communicates with nodes using the RadioHead-compatible packet framing used by the node firmware.

The packet begins with a four-byte header:

```text
FF FF 00 00
```

The JSON application payload follows the header.

The gateway must distinguish between:

- The RadioHead framing bytes.
- The actual application payload.
- The received packet length.

The gateway validates the received length and removes the four-byte header before parsing the JSON payload.

This prevents framing bytes from being interpreted as part of the JSON message.

## 6.1 Binary packet handling

LoRa packets are binary data and should not be treated as null-terminated strings unless a terminator is explicitly added within a correctly sized buffer.

The receiver must:

1. Obtain the actual received packet length.
2. Verify that the packet is large enough to contain the header.
3. Verify that the application payload fits in the receive buffer.
4. Check the expected RadioHead header.
5. Extract the application payload.
6. Parse the JSON only after successful framing validation.

The maximum application payload is 240 bytes.

The transmit and receive implementations must use the correct RadioLib binary packet APIs and lengths.

---

# 7. Command transmission and processing

## 7.1 Command lifecycle

When a command arrives from MQTT, the gateway performs the following sequence:

1. Receives the MQTT message.
2. Parses and validates the JSON.
3. Extracts the destination node and command ID.
4. Checks whether another command is already pending.
5. Stores the command.
6. Transmits it over LoRa.
7. Starts the acknowledgement timeout.
8. Waits for an acknowledgement from the destination.
9. Cancels retries if a matching acknowledgement arrives.
10. Retransmits if the timeout expires without a matching acknowledgement.

## 7.2 Single outstanding command

The current gateway implementation supports one outstanding command at a time.

This is intentional because the LoRa radio is shared between transmitting and receiving.

A new command received while another command is awaiting acknowledgement must not overwrite the active command.

The gateway should report a busy or rejected status for commands that cannot be accepted.

The current implementation uses an in-memory command state rather than a persistent command queue.

A gateway restart can therefore lose an active command and its retry state.

## 7.3 LoRa transmission

The gateway transmits the stored JSON application packet using RadioLib.

A successful RadioLib transmission result indicates that the radio successfully transmitted the packet.

It does not prove that the remote node received or executed the command.

The application-level acknowledgement system provides that additional confirmation.

---

# 8. Acknowledgement system

The acknowledgement system provides confirmation that the destination node received and accepted a command.

The ACK is transmitted over LoRa from the remote node to the gateway.

The gateway then publishes the ACK to MQTT.

## 8.1 ACK format

A typical acknowledgement is:

```json
{
  "type": "ack",
  "id": 123,
  "from": "floor5",
  "to": "bridge",
  "origin": "bridge",
  "status": "accepted",
  "path": [
    "bridge",
    "floor5"
  ],
  "ackPos": 0
}
```

The fields are:

| Field | Description |
|---|---|
| `type` | Identifies the packet as an ACK |
| `id` | Original command ID |
| `from` | Node sending the ACK |
| `to` | ACK destination |
| `origin` | Original command origin |
| `status` | Command acceptance status |
| `path` | Recorded route |
| `ackPos` | Position used by the mesh ACK routing logic |

The ACK ID must match the original command ID.

The gateway also checks that the ACK is intended for the bridge and that the sending node matches the command destination.

This prevents unrelated acknowledgements from cancelling the active command.

## 8.2 Acceptance acknowledgement

The current node acknowledgement represents acceptance of the command.

For a pulse command, the intended sequence is:

1. Node receives the command.
2. Node validates the command.
3. Node checks whether the command ID has already been processed.
4. Node starts the relay operation.
5. Node transmits the ACK.

An `accepted` ACK confirms that the node accepted and started the operation.

It does not confirm that the relay pulse has finished or that an external load physically operated.

A separate completion message could be introduced in a future version if confirmation of completed operations is required.

## 8.3 Gateway ACK processing

When an ACK arrives over LoRa, the gateway:

1. Validates the packet framing and length.
2. Removes the RadioHead header.
3. Parses the JSON.
4. Checks the packet type.
5. Extracts the node name and command ID.
6. Checks the ACK destination.
7. Compares the ACK against the pending command.
8. Cancels retries if the ACK matches.
9. Publishes the ACK to the appropriate MQTT topic.

For example:

```text
lorabridge/ack/floor5
```

An ACK that does not match the current pending command must not cancel that command.

Unmatched ACKs may still be useful for monitoring and diagnostics.

---

# 9. Automatic retry mechanism

LoRa communication can occasionally fail because of interference, signal conditions or packet collisions.

The gateway therefore retransmits commands when it does not receive a matching ACK.

The current gateway configuration is:

```cpp
const uint8_t MAX_TX_ATTEMPTS = 3;
const uint32_t ACK_TIMEOUT_MS = 5000;
```

The retry interval is based on the configured ACK timeout.

The current implementation allows up to three transmission attempts.

## 9.1 Retry sequence

```text
             MQTT COMMAND
                  |
                  v
            TRANSMIT #1
                  |
                  v
            WAIT FOR ACK
                  |
          +-------+-------+
          |               |
       ACK RX           TIMEOUT
          |               |
          v               v
      SUCCESS         TRANSMIT #2
                          |
                          v
                     WAIT FOR ACK
                          |
                  +-------+-------+
                  |               |
                ACK RX          TIMEOUT
                  |               |
                  v               v
              SUCCESS         TRANSMIT #3
                                  |
                                  v
                             WAIT FOR ACK
                                  |
                          +-------+-------+
                          |               |
                        ACK RX          TIMEOUT
                          |               |
                          v               v
                      SUCCESS         FAILURE
```

The gateway stops retransmitting as soon as it receives a matching ACK.

If no matching ACK is received after all attempts, the command is considered to have timed out and the gateway reports the failure through its status or monitoring mechanisms.

## 9.2 Why retransmissions are safe

The same command packet can arrive at a node more than once.

For example, the node might execute a relay command and transmit its ACK, but the ACK might be lost.

The gateway then retransmits the original command.

Without duplicate protection, the relay could operate twice.

The node therefore maintains a cache of processed message IDs.

When a duplicate command arrives, the node should not execute it again. Instead, it resends the previously saved ACK.

This allows the gateway to recover from a lost acknowledgement without repeating the physical operation.

## 9.3 Timing considerations

The current ACK timeout is 5 seconds.

The timeout should allow sufficient time for the node to receive the command, process it and return an acknowledgement.

Actual timing can also depend on radio reception, packet processing and any repeater forwarding delays.

The timeout should be reviewed if multi-hop communication is enabled.

---

# 10. Duplicate command protection

Duplicate protection is implemented on the remote nodes.

The node firmware maintains a cache of recently processed message IDs and their corresponding acknowledgements.

The cache prevents a retransmitted command from executing the same operation multiple times while its entry remains valid.

The previously used cache configuration was:

```cpp
#define MESSAGE_CACHE_SIZE 32
#define MESSAGE_CACHE_TIMEOUT 15000UL
#define CACHE_CLEANUP_INTERVAL 5000UL
```

These values describe the node-side cache configuration and should be checked against the currently deployed node firmware before being treated as definitive.

## 10.1 Example

Suppose the gateway sends:

```json
{
  "to": "floor5",
  "id": 123,
  "cmd": "pulse",
  "relay": 1,
  "duration": 0.5
}
```

The node receives the command, activates the relay and stores the command ID and generated ACK.

If the same command arrives again, the node recognises ID `123`.

Instead of activating the relay again, it sends the saved ACK.

## 10.2 Cache expiry

The duplicate cache is temporary rather than permanent.

After an entry expires, its ID may be processed again.

Message IDs should therefore be generated carefully and should not be reused within the cache lifetime.

Duplicate protection is not guaranteed permanently across node restarts, cache eviction or cache expiry.

---

# 11. Mailbox integration

The gateway supports mailbox-related messages received over LoRa.

Mailbox messages are intended to be forwarded to the MQTT-based home automation system.

The gateway validates mailbox messages before publishing them.

The mailbox handling is separate from ordinary relay command processing.

## 11.1 Supported mailbox message types

The current mailbox-related message types include:

- `mail`
- `open_door`
- `heartbeat`

These messages are application-level messages originating from remote nodes.

The gateway must validate the message type and required fields before forwarding.

## 11.2 Mailbox message validation

The current mailbox validation requirements include:

- A valid source and destination.
- A non-zero unsigned 32-bit message ID.
- A valid message count.
- A valid battery voltage field where required.
- A valid hop count.
- A route path containing between one and six entries.
- A route path that starts with the mailbox node.
- Valid node names in the route.
- Route information that is consistent with the message addressing.

Malformed or inconsistent messages must not be forwarded as valid mailbox messages.

Numeric fields should be checked for their expected type and range rather than accepted through unsafe implicit conversion.

## 11.3 MQTT delivery and acknowledgement

Mailbox delivery follows an important ordering rule:

1. Receive the LoRa message.
2. Validate the packet framing and JSON.
3. Validate the mailbox message fields.
4. Check whether the message ID has already been processed.
5. Publish the message to MQTT.
6. Confirm that the MQTT publish operation succeeded.
7. Cache the message ID.
8. Send the LoRa acknowledgement.

The gateway must not acknowledge a new mailbox message before successful MQTT publication.

This ensures that a mailbox node can retry delivery if the gateway cannot forward the message to MQTT.

## 11.4 Duplicate mailbox messages

If a previously processed mailbox message arrives again, the gateway recognises the cached message ID.

The gateway does not publish the same message again.

It sends the acknowledgement again so that the mailbox node can stop retransmitting.

The duplicate cache must only be updated after successful MQTT publication.

If MQTT is disconnected or publishing fails:

- The gateway must not acknowledge the message.
- The message ID must not be marked as successfully delivered.
- The node should be able to retry later.

## 11.5 Door-related messages

The gateway may receive an `open_door` message as part of the mailbox protocol.

Receiving this message does not mean that the gateway should automatically operate a door or publish a hardcoded Domoticz action.

The gateway acts as a communication bridge. Any actual door-control decision belongs to the configured home automation logic.

---

# 12. Gateway web monitor

The ESP32 gateway includes a web monitor for observing gateway activity.

The monitor provides a browser-based view of received messages and gateway events.

## 12.1 Web interface

The main web page is served at:

```text
/
```

The message API is available at:

```text
/api/messages
```

The web interface refreshes its message data approximately every two seconds.

## 12.2 Message history

The gateway maintains an in-memory event history using a ring buffer.

The current history capacity is 20 entries.

The event history is intended for recent diagnostics rather than permanent logging.

Older entries are replaced as new events arrive.

## 12.3 Displayed information

The monitor can be used to inspect:

- Received LoRa messages.
- MQTT-related events.
- Command and ACK activity.
- Node information.
- RSSI and SNR values where available.
- Gateway connection and operational status.
- Event timestamps.

The monitor is useful for diagnosing radio communication, MQTT forwarding and command processing.

The event history is stored in RAM and is not persistent across gateway restarts.

---

# 13. Gateway time and timestamps

The gateway uses NTP to obtain the current time.

The configured local time zone is:

```text
Europe/Amsterdam
```

The NTP time is used for displaying event timestamps in the web monitor.

If valid network time is not available, the gateway should use an uptime-based fallback for event ordering and diagnostics.

The fallback must not be presented as an accurate calendar timestamp.

---

# 14. MQTT and Home Assistant integration

Home Assistant can publish commands and listen for responses using MQTT.

## 14.1 Example command

Publish the following JSON to:

```text
lorabridge/tx
```

```json
{
  "to": "floor5",
  "id": 1001,
  "cmd": "pulse",
  "relay": 1,
  "duration": 0.5
}
```

## 14.2 Example ACK subscription

Subscribe to:

```text
lorabridge/ack/floor5
```

A successful command should produce an ACK similar to:

```json
{
  "type": "ack",
  "id": 1001,
  "from": "floor5",
  "to": "bridge",
  "status": "accepted"
}
```

The actual ACK may also include route information such as `origin`, `path` and `ackPos`.

## 14.3 Example telemetry subscription

Subscribe to:

```text
lorabridge/rx/#
```

The wildcard allows a client to receive messages from all node telemetry topics.

For example:

```text
lorabridge/rx/floor1
lorabridge/rx/floor5
```

## 14.4 MQTT publishing considerations

For commands:

- QoS 1 is recommended between Home Assistant and the gateway where supported.
- Retain should be disabled for transient commands.

For telemetry and ACKs:

- The current PubSubClient implementation publishes using QoS 0.
- Retain should generally be disabled for transient messages.

MQTT QoS does not replace the application-level LoRa ACK mechanism.

The LoRa ACK is what confirms that the destination node accepted the command.

---

# 15. PlatformIO configuration

## 15.1 ESP32 gateway

The gateway uses PlatformIO with the ESP32 Arduino framework.

The target hardware is the TTGO T-Beam.

The expected PlatformIO environment is based on:

```ini
[env:ttgo-t-beam]
platform = espressif32
board = ttgo-t-beam
framework = arduino
```

The exact board identifier should be verified against the installed PlatformIO platform and board definitions.

The gateway uses the following main dependencies:

```ini
lib_deps =
    jgromes/RadioLib@^8.0.0
    bblanchon/ArduinoJson
    knolleary/PubSubClient
    tzapu/WiFiManager
```

The gateway source layout is expected to include:

```text
LoRaBridge/
├── include/
│   └── secrets.h
├── src/
│   └── main.cpp
├── platformio.ini
└── README.md
```

Sensitive Wi-Fi and MQTT credentials should be stored in `secrets.h` and excluded from version control.

## 15.2 LoRa-E5 Mini node

The remote node uses the STM32 Arduino framework.

An example PlatformIO configuration is:

```ini
[env:lora_e5_mini]
platform = ststm32
board = lora_e5_mini
framework = arduino

upload_protocol = stlink

monitor_speed = 115200

lib_deps =
    jgromes/RadioLib
    bblanchon/ArduinoJson@^7.0.0
```

The node firmware uses the STM32WL radio interface provided by RadioLib.

The node configuration is maintained separately from the gateway configuration.

---

# 16. Current implementation status

The following table describes the current gateway implementation and identifies functionality that still needs verification.

| Feature | Status |
|---|---|
| ESP32 TTGO T-Beam target | Current gateway hardware |
| SX1276 radio | Implemented |
| VSPI radio configuration | Implemented |
| Wi-FiManager provisioning | Implemented |
| MQTT connection | Implemented |
| MQTT command subscription | Implemented |
| LoRa command transmission | Implemented |
| RadioHead-compatible packet framing | Implemented |
| Binary receive and header validation | Implemented |
| ACK matching | Implemented |
| Command retry mechanism | Implemented |
| Single outstanding command | Implemented |
| Node telemetry forwarding | Implemented |
| Gateway status and IP topics | Implemented |
| ArduinoOTA | Implemented |
| Web monitor | Implemented |
| Message history ring buffer | Implemented |
| RSSI/SNR monitoring | Implemented where available |
| NTP time handling | Implemented |
| Mailbox message validation | Implemented |
| Mailbox MQTT forwarding | Implemented |
| Mailbox duplicate handling | Implemented |
| Mailbox ACK after successful MQTT publish | Implemented |
| Door operation directly from gateway | Not intended |
| Multi-hop repeater forwarding | Requires end-to-end verification |
| Multi-hop ACK routing | Requires end-to-end verification |
| Multi-node collision behaviour | Requires additional testing |

Implementation status does not automatically mean that every feature has been validated under all operating conditions.

In particular, multi-node routing and mailbox delivery should be tested with the actual remote node firmware and hardware.

---

# 17. Known limitations

## 17.1 One outstanding command

The gateway processes one command at a time.

Commands arriving while another command is pending cannot replace the active command.

A future version could introduce a command queue.

## 17.2 RAM-only pending command

The gateway stores the active command and retry state in RAM.

If the ESP32 restarts while a command is pending, the command and retry state are lost.

## 17.3 Bounded radio operations

Radio operations may occupy the main loop while waiting for reception or transmission to complete.

This can delay MQTT processing, web-monitor updates and OTA servicing.

The configured timeouts should be kept as short as practical while allowing reliable communication.

## 17.4 MQTT delivery dependency

Mailbox delivery depends on successful MQTT publication.

If the MQTT broker is unavailable, the gateway must not acknowledge a new mailbox message as successfully delivered.

The mailbox node should retry delivery.

## 17.5 Acceptance ACK versus completion

A command ACK confirms acceptance, not necessarily completion of the requested physical operation.

If confirmation of completed relay operations is required, the node protocol needs a separate completion message.

## 17.6 Temporary duplicate protection

Duplicate caches are temporary and have finite capacity.

An entry can expire or be evicted.

Message IDs must be generated carefully to avoid accidental reuse.

## 17.7 Mesh functionality needs physical validation

Repeater forwarding and reverse ACK routing still need testing with multiple physical nodes.

Radio collisions, forwarding delays, routing loops, duplicate messages and lost acknowledgements should be evaluated before relying on mesh communication in a larger installation.

## 17.8 Radio regulations

The 868 MHz band is subject to regional regulations, including restrictions on transmit power, duty cycle and channel use.

The deployment must comply with the applicable rules.

---

# 18. Recommended testing procedure

When testing a new gateway or remote node, use the following order.

## Step 1 – Gateway startup

Confirm that the ESP32:

- Starts successfully.
- Initialises the SX1276 radio.
- Connects to Wi-Fi.
- Connects to MQTT.
- Subscribes to `lorabridge/tx`.
- Starts ArduinoOTA.
- Serves the web monitor.

## Step 2 – Node startup

Confirm that the node:

- Starts successfully.
- Initialises its LoRa radio.
- Configures the relay output.
- Starts its hardware timer.
- Enters its receive loop.

## Step 3 – Direct command test

Send a command with a new ID:

```json
{
  "to": "floor5",
  "id": 2001,
  "cmd": "pulse",
  "relay": 1,
  "duration": 0.5
}
```

Confirm that the relay activates for approximately half a second.

## Step 4 – ACK test

Confirm that the node sends an ACK and that the gateway:

- Receives the packet.
- Validates the RadioHead header.
- Extracts the JSON payload.
- Matches the command ID.
- Matches the destination.
- Cancels the remaining retry attempts.
- Publishes the ACK to MQTT.

## Step 5 – Retry test

Temporarily prevent the gateway from receiving the ACK.

Confirm that it retransmits the same command up to the configured maximum number of attempts.

Be careful not to cause repeated physical relay activation when testing this scenario.

## Step 6 – Duplicate command test

Send the same command ID again within the node cache expiry period.

Confirm that the node does not operate the relay again and instead resends the saved ACK.

## Step 7 – Mailbox forwarding test

Send a valid mailbox message.

Confirm that the gateway:

- Validates the message.
- Publishes it to MQTT.
- Caches the message ID only after successful publication.
- Sends an ACK only after successful publication.

## Step 8 – Mailbox duplicate test

Send the same mailbox message again.

Confirm that the gateway does not publish it a second time and re-sends the ACK.

## Step 9 – MQTT failure test

Temporarily disconnect the MQTT broker.

Send a new mailbox message.

Confirm that the gateway does not acknowledge the message or mark it as successfully delivered.

Restore MQTT and verify that the node can retry delivery.

## Step 10 – Web monitor test

Open the gateway web interface.

Confirm that:

- The main page loads.
- The message API returns recent events.
- The event history updates.
- RSSI and SNR values are displayed when available.
- The timestamps use NTP time or an uptime fallback.

## Step 11 – OTA test

Upload a firmware update over Wi-Fi.

Confirm that the gateway restarts and reconnects to Wi-Fi and MQTT.

## Step 12 – Multi-node test

When additional LoRa-E5 Mini nodes are available:

- Test direct communication with each node.
- Test forwarding through an intermediate node.
- Test reverse ACK forwarding.
- Test duplicate handling through a repeater.
- Test hop-limit enforcement.
- Test simultaneous or closely spaced transmissions.
- Check signal strength and packet reliability at each location.

---

# 19. Future development

The current implementation provides a foundation for a small LoRa-based home automation network.

Potential improvements include:

1. **Command queue:** Allow multiple MQTT commands to wait instead of rejecting commands while one is pending.
2. **Persistent command state:** Preserve pending commands across gateway restarts if required.
3. **Completed-operation reporting:** Allow nodes to send a separate message when a relay operation finishes.
4. **Node discovery:** Allow nodes to announce themselves and report their status.
5. **Signal monitoring:** Collect RSSI and SNR information to assess link quality.
6. **Improved mesh routing:** Add route discovery, route maintenance and more robust forwarding.
7. **Collision avoidance:** Introduce randomised forwarding delays and suitable scheduling.
8. **Security:** Add message authentication to prevent unauthorised devices from issuing commands.
9. **Node health reporting:** Add periodic heartbeat messages and battery or supply monitoring where supported.
10. **Gateway diagnostics:** Publish radio, Wi-Fi, MQTT and command statistics through MQTT.
11. **Persistent mailbox delivery:** Add durable message storage if mailbox messages must survive gateway restarts.
12. **Improved web monitoring:** Add node status, command history and delivery statistics.

---

# 20. Conclusion

LoRaBridge connects an MQTT-based home automation system to remote LoRa relay nodes.

The ESP32 TTGO T-Beam gateway handles Wi-Fi, MQTT, LoRa communication, OTA updates and web monitoring.

The remote STM32WL nodes receive commands, control their relays and return acknowledgements or telemetry.

The application-level ACK and retry mechanism provides a way to detect missing responses and retransmit commands. Duplicate protection at the node prevents normal gateway retries from causing the same command to execute repeatedly while the cache entry remains valid.

The mailbox integration adds reliable forwarding of mailbox messages to MQTT. A mailbox message is acknowledged only after successful MQTT publication, allowing the remote node to retry delivery when the broker is unavailable.

The gateway also provides a web monitor with recent event history and radio diagnostics.

The next major development step is validating repeater forwarding and multi-hop ACK routing with additional physical nodes.

**The goal of LoRaBridge is to provide a modular, expandable and reliable LoRa communication layer for remote home automation, relay control and mailbox integration.**