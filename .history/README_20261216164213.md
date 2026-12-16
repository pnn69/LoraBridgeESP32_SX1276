# LoRaBridge
## ESP8266 Wi-Fi / MQTT to LoRa Gateway

LoRaBridge is a wireless gateway that connects an MQTT-based home automation system to remote LoRa relay nodes. It uses an ESP8266 microcontroller with an RFM95/SX1276 LoRa radio to receive commands over Wi-Fi and MQTT, transmit them over LoRa, receive acknowledgements from remote nodes, and publish telemetry back to MQTT.

The remote nodes are based on the Seeed LoRa-E5 Mini, which uses the STM32WL platform and an integrated LoRa transceiver.

The system is designed to provide reliable communication with remote relay nodes without requiring each node to have a Wi-Fi connection.

This document describes the current implementation, communication protocol, hardware configuration, software architecture, command processing, acknowledgement system, retry mechanism, and planned mesh functionality.

---

# 1. System overview

The system consists of three main components:

1. **LoRaBridge gateway** – an ESP8266 that connects to Wi-Fi and MQTT and communicates with LoRa nodes.
2. **LoRa relay nodes** – Seeed LoRa-E5 Mini devices that receive commands, operate relays, and return acknowledgements.
3. **MQTT broker** – the central message broker that connects the gateway to Home Assistant or other automation systems.

### 1.1 Communication architecture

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
                |     ESP8266      |
                |                  |
                |   Wi-Fi / MQTT   |
                |   RadioLib       |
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

The gateway acts as the bridge between two different communication networks:

- MQTT over Wi-Fi on the local network.
- LoRa radio communication between the gateway and remote nodes.

The relay nodes do not need Wi-Fi or direct access to the MQTT broker.

### 1.2 Main responsibilities

The ESP8266 gateway is responsible for:

- Connecting to the configured Wi-Fi network.
- Providing Wi-FiManager setup when network credentials need to be configured.
- Connecting to the MQTT broker.
- Subscribing to the command topic.
- Validating incoming commands.
- Transmitting commands over LoRa.
- Waiting for acknowledgements.
- Retrying commands when acknowledgements are not received.
- Publishing acknowledgements and node telemetry to MQTT.
- Maintaining the ArduinoOTA service for wireless firmware updates.

The remote nodes are responsible for:

- Receiving LoRa messages.
- Identifying commands addressed to them.
- Executing relay operations.
- Returning acknowledgements.
- Preventing duplicate commands from being executed.
- Maintaining a message cache.
- Supporting repeater forwarding functionality in the node firmware.

---

# 2. Hardware

## 2.1 Gateway hardware

The gateway uses:

- ESP8266 development board, configured as `esp12e` in PlatformIO.
- RFM95 LoRa module.
- SX1276 LoRa transceiver.
- Wi-Fi connection.
- MQTT connection to the local broker.

### 2.1.1 RFM95 wiring

The existing wiring is:

| RFM95 / SX1276 | ESP8266 |
|---|---|
| CS / NSS | GPIO15 |
| DIO0 | GPIO5 |
| RESET | GPIO4 |
| DIO1 | Not connected |
| SPI MOSI | Hardware SPI |
| SPI MISO | Hardware SPI |
| SPI SCK | Hardware SPI |
| GND | GND |
| VCC | Compatible supply for the module |

The RadioLib module definition is:

```cpp
SX1276 radio = new Module(
    15,              // CS
    5,               // DIO0
    4,               // RESET
    RADIOLIB_NC      // DIO1
);
```

The radio module must be powered according to its hardware specifications. The antenna should be connected before transmitting.

## 2.2 Remote node hardware

The remote relay node uses:

- Seeed LoRa-E5 Mini.
- STM32WL microcontroller and integrated LoRa radio.
- Relay driver or relay module.
- Relay connected to pin D9.

The current node configuration is:

```cpp
#define NODE_NAME "floor5"
#define RELAY_PIN D9

#define RELAY_ON_LEVEL HIGH
#define RELAY_OFF_LEVEL LOW
```

The node is identified by its unique `NODE_NAME`.

For example:

- `floor1`
- `floor2`
- `floor5`

Each node should have a unique name so that commands can be addressed to the correct device.

---

# 3. LoRa radio configuration

Both the ESP8266 gateway and the LoRa-E5 nodes must use matching radio parameters.

The current configuration is:

| Parameter | Value |
|---|---|
| Frequency | 868.4 MHz |
| Bandwidth | 125 kHz |
| Spreading factor | SF7 |
| Coding rate | 4/5 |
| Sync word | 0x12 |
| TX power | 14 dBm |
| Preamble length | 8 symbols |

The gateway uses RadioLib with the SX1276 radio.

The node uses RadioLib with the STM32WL radio.

Although the two devices use different radio hardware, they communicate using the same LoRa physical-layer settings.

### 3.1 Why matching settings matter

LoRa communication requires the transmitting and receiving devices to agree on the relevant radio parameters.

If the frequency, bandwidth, spreading factor, coding rate, or sync word does not match, communication may fail.

For this reason, these settings should be treated as shared system configuration.

The frequency and transmit power must also comply with the applicable regional radio regulations and duty-cycle restrictions.

---

# 4. Software architecture

## 4.1 ESP8266 gateway software

The gateway is developed using PlatformIO and the Arduino framework.

The main libraries are:

| Library | Purpose |
|---|---|
| RadioLib | LoRa radio communication |
| ArduinoJson | JSON parsing and generation |
| PubSubClient | MQTT communication |
| WiFiManager | Wi-Fi configuration |
| ArduinoOTA | Wireless firmware updates |

The gateway firmware combines these services in its main program loop.

The main loop is responsible for servicing OTA, Wi-Fi, MQTT, LoRa reception, and pending command processing.

### 4.1.1 Wi-Fi configuration

WiFiManager provides a configuration access point:

```text
LoRaBridge-Setup
```

When the gateway needs Wi-Fi configuration, a user can connect to this access point and enter the network credentials.

Once configured, the gateway connects to the Wi-Fi network and continues operating normally.

### 4.1.2 MQTT connection

The gateway connects to the MQTT broker using its configured IP address:

```text
192.168.1.11
```

The MQTT username and password are configured locally in the firmware.

They should not be committed to a public repository or included in this README.

The MQTT client ID is:

```text
LoRaBridgeA
```

### 4.1.3 OTA updates

ArduinoOTA allows firmware to be uploaded over Wi-Fi without connecting a programming cable.

The OTA hostname is:

```text
LoraMqttBridgeA
```

OTA handling is called regularly from the main loop.

During an OTA update, normal MQTT and LoRa operations are suspended to avoid interference with the firmware update.

---

# 5. MQTT communication

MQTT is the interface between the gateway and the home automation system.

The gateway uses separate topics for commands, node telemetry, acknowledgements, and gateway status.

## 5.1 MQTT topics

| Topic | Direction | Purpose |
|---|---|---|
| `lorabridge/tx` | MQTT → Gateway | Commands for remote nodes |
| `lorabridge/rx/<node>` | Gateway → MQTT | Telemetry received from a node |
| `lorabridge/ack/<node>` | Gateway → MQTT | Acknowledgements and command status |
| `lorabridge/status` | Gateway → MQTT | Gateway connection and status information |

The `<node>` part is replaced by the actual node name.

For example:

```text
lorabridge/rx/floor5
lorabridge/ack/floor5
```

MQTT topics do not need to be manually created. They are used automatically when a client publishes or subscribes to them.

## 5.2 Sending a command

To control a relay, an MQTT client publishes a JSON message to:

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

The gateway validates the incoming command and stores it for transmission.

The original JSON packet is forwarded over LoRa without reconstructing its contents.

This keeps the command format consistent between MQTT and the remote node.

### 5.2.1 Command identifiers

Every command should have a unique ID.

The ID allows the gateway to identify which acknowledgement belongs to which command.

For example:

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

The ID should not be reused while a previous command with the same ID could still be present in the node's duplicate-protection cache.

## 5.3 Node telemetry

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

It then publishes the original JSON payload to:

```text
lorabridge/rx/floor1
```

This allows Home Assistant and other MQTT clients to subscribe to individual node telemetry.

The gateway does not need to understand every possible telemetry message. It can forward the original JSON payload.

---

# 6. Command transmission and processing

## 6.1 Command lifecycle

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

### 6.1.1 Single outstanding command

The current gateway implementation supports one outstanding command at a time.

This is intentional because the LoRa radio is shared between transmitting and receiving.

If a new MQTT command arrives while another command is awaiting acknowledgement, the gateway rejects the new command with a busy status.

This prevents two commands from interfering with the active retry process.

The current implementation does not maintain a persistent command queue.

A gateway restart also loses any command that was pending in RAM.

## 6.2 LoRa transmission

The gateway transmits the stored JSON packet using RadioLib.

A successful RadioLib transmission result indicates that the radio successfully transmitted the packet.

It does not prove that the remote node received or executed the command.

That is why the acknowledgement system is important.

---

# 7. Acknowledgement system

The acknowledgement system provides confirmation that the destination node received and accepted a command.

The ACK is transmitted directly over LoRa from the remote node to the gateway.

The gateway then publishes the ACK to MQTT.

There is no separate MQTT acknowledgement required from the node.

## 7.1 ACK format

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

The ACK ID must match the ID of the original command.

The gateway also checks that the ACK is intended for the bridge and that the sending node matches the command destination.

This prevents an unrelated acknowledgement from cancelling the active command.

## 7.2 When does the node send an ACK?

The current implementation uses an acceptance acknowledgement.

The node sends its ACK immediately after accepting the command and starting the relay operation.

For a pulse command, the sequence is:

1. Node receives the command.
2. Node validates the command.
3. Node checks whether the command ID has already been processed.
4. Node activates the relay.
5. Node transmits the ACK.

This means:

**An `accepted` ACK confirms that the node accepted and started the operation. It does not confirm that the relay pulse has finished or that an external load physically operated.**

If confirmation of completed operations is needed in the future, a separate completion message can be added.

## 7.3 Gateway ACK processing

When an ACK arrives over LoRa, the gateway:

1. Parses the JSON.
2. Checks the packet type.
3. Extracts the node name and command ID.
4. Checks the ACK destination.
5. Compares the ACK against the pending command.
6. Cancels retries if the ACK matches.
7. Publishes the ACK to the appropriate MQTT topic.

For example:

```text
lorabridge/ack/floor5
```

A matching ACK cancels all remaining retransmissions.

An ACK that does not match the current pending command does not cancel that command. It can still be published for monitoring.

---

# 8. Automatic retry mechanism

LoRa communication can occasionally fail because of interference, signal conditions, or packet collisions.

The gateway therefore retransmits commands when it does not receive a matching ACK.

The current configuration is:

```cpp
const uint8_t MAX_TX_ATTEMPTS = 3;
const uint32_t ACK_TIMEOUT_MS = 2000;
```

The timeout is configurable using `ACK_TIMEOUT_MS`.

The debug output uses the same constant so the displayed timeout always reflects the actual configuration.

For example:

```cpp
debug(
    "[ACK] Waiting " +
    String(ACK_TIMEOUT_MS / 1000.0, 1) +
    " seconds for ACK"
);
```

Changing `ACK_TIMEOUT_MS` changes the actual retry interval and the displayed value.

## 8.1 Retry sequence

With the current settings, the gateway attempts to transmit a command up to three times.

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

If no matching ACK is received after all three attempts, it publishes a timeout status.

## 8.2 Why retransmissions are safe

Retransmissions mean that the same command packet can arrive at a node more than once.

For example, the node might execute a relay command and transmit its ACK, but the ACK might be lost.

The gateway would then retransmit the original command.

Without duplicate protection, the relay could operate twice.

The node therefore maintains a cache of processed message IDs.

When a duplicate command arrives, the node does not execute it again. Instead, it resends the previously saved ACK.

This allows the gateway to recover from a lost acknowledgement without repeating the physical operation.

## 8.3 Timing considerations

The current ACK timeout is 2 seconds.

The gateway uses a bounded LoRa receive operation with a receive timeout of approximately 1 second.

Because the receive operation can block the main loop, actual retry timing may be slightly longer than the configured timeout.

This is normal for the current implementation.

If communication becomes unreliable, the ACK timeout can be increased to provide additional time for the response.

---

# 9. Duplicate command protection

Duplicate protection is implemented on the remote nodes.

The current settings are:

```cpp
#define MESSAGE_CACHE_SIZE 32
#define MESSAGE_CACHE_TIMEOUT 15000UL
#define CACHE_CLEANUP_INTERVAL 5000UL
```

The node remembers recently processed message IDs.

The cache:

- Holds up to 32 entries.
- Expires entries after 15 seconds.
- Performs cleanup periodically.
- Stores the original ACK so it can be retransmitted.

## 9.1 Example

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

The node receives the command and activates the relay.

It stores the command ID and generated ACK.

If the same command arrives again:

```json
{
  "to": "floor5",
  "id": 123,
  "cmd": "pulse",
  "relay": 1,
  "duration": 0.5
}
```

The node recognises ID `123`.

Instead of activating the relay again, it sends the saved ACK.

This protects against duplicate execution caused by lost ACKs and gateway retries.

## 9.2 Cache expiry

The cache is temporary rather than permanent.

After 15 seconds, an entry expires and its ID can be processed again.

Therefore, the gateway should generate unique IDs and avoid reusing them within the cache expiry period.

The cache also has a finite capacity, so its replacement policy must be considered when designing high-volume command traffic.

Duplicate protection is not permanent across all possible restarts or cache evictions.

---

# 10. Relay operation

The current relay node uses a hardware timer to control pulse duration.

The relay is connected to:

```cpp
#define RELAY_PIN D9
```

The relay logic is:

```cpp
#define RELAY_ON_LEVEL HIGH
#define RELAY_OFF_LEVEL LOW
```

The maximum pulse duration is:

```cpp
#define MAX_PULSE_SECONDS 60.0f
```

## 10.1 Pulse command

A pulse command specifies the duration in seconds.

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

The node converts the duration into microseconds:

```cpp
uint32_t durationUs =
    (uint32_t)(durationSeconds * 1000000.0f + 0.5f);
```

This allows fractional-second durations.

Examples:

| Duration | Approximate activation |
|---|---|
| 0.1 | 100 ms |
| 0.25 | 250 ms |
| 0.5 | 500 ms |
| 1.0 | 1 second |
| 5.0 | 5 seconds |

## 10.2 Hardware timer

The relay pulse uses STM32 hardware timer TIM2.

The timer switches the relay off when the configured duration expires.

This avoids relying on a long blocking delay in the main program loop.

The timer interrupt is responsible for:

- Switching the relay off.
- Clearing the active relay state.
- Setting the timer-expired flag.
- Pausing the timer.

The hardware timer implementation has been tested with several pulse durations.

The relay timer configuration should remain unchanged unless there is a specific reason to modify it.

---

# 11. LoRa reception and packet handling

The gateway listens for LoRa packets from remote nodes.

The current receive call uses:

```cpp
int16_t result = radio.receive(
    packet,
    0,
    LORA_RX_TIMEOUT_MS
);
```

The zero length requests automatic packet-length handling, while the timeout sets the maximum receive wait in milliseconds.

This avoids reading a fixed-length buffer and accidentally including trailing characters after a JSON packet.

The receive timeout is bounded, meaning the call can block for up to the configured duration.

It is not a fully asynchronous or nonblocking receive implementation.

## 11.1 Packet types

The gateway currently handles two main packet categories:

**Acknowledgements**

Packets with:

```json
{
  "type": "ack"
}
```

These are passed to the ACK processing function.

**Node telemetry**

Other valid node JSON messages are treated as telemetry and published to:

```text
lorabridge/rx/<node>
```

This separation allows the gateway to handle command acknowledgements without publishing them as ordinary telemetry.

---

# 12. Repeater and mesh functionality

The node firmware includes repeater functionality intended to allow messages to travel through intermediate LoRa nodes.

The relevant configuration is:

```cpp
#define ENABLE_REPEATER true
#define REPEATER_WAIT_MS 2000UL
#define MAX_HOPS 5
```

The intended design allows nodes to forward commands that are not addressed to them when they have not heard an acknowledgement from the destination.

## 12.1 Intended repeater operation

For example:

```text
        LoRaBridge
             |
             |
          floor1
          /    \
         /      \
      floor2   floor5
                 |
               Relay
```

Suppose the gateway wants to communicate with `floor5`, but `floor5` is outside direct radio range.

The intended sequence is:

1. The gateway transmits a command addressed to `floor5`.
2. `floor1` receives the command.
3. `floor1` identifies that the command is not addressed to itself.
4. It waits for the configured repeater period.
5. If no acknowledgement is heard, it can forward the original command.
6. `floor5` receives the forwarded command.
7. `floor5` operates its relay and sends an ACK.
8. Intermediate nodes can forward the ACK along the reverse route.
9. The gateway receives the ACK and cancels retries.

## 12.2 Hop limit

The current maximum hop count is:

```cpp
#define MAX_HOPS 5
```

This prevents messages from circulating indefinitely.

Each forwarding operation must respect the hop limit.

## 12.3 Reverse ACK routing

The ACK contains route information:

```json
{
  "path": [
    "bridge",
    "floor1",
    "floor5"
  ],
  "ackPos": 0
}
```

This information is intended to help intermediate nodes forward the ACK towards the original sender.

The mesh design also needs to account for duplicate messages, collisions, and forwarding delays.

**Important:** The repeater and reverse ACK functionality has not yet been verified end-to-end with multiple physical nodes. The current single-node tests establish direct gateway-to-node communication, but do not prove that multi-hop forwarding works in a real installation.

---

# 13. MQTT and Home Assistant integration

Home Assistant can publish commands and listen for responses using MQTT.

## 13.1 Example command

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

## 13.2 Example ACK subscription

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

The actual ACK may also include route information such as `origin`, `path`, and `ackPos`.

## 13.3 Example telemetry subscription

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

## 13.4 MQTT publishing recommendations

For commands:

- QoS 1 is recommended between Home Assistant and the gateway.
- Retain should be disabled.

For telemetry and ACKs:

- The current gateway publishes with QoS 0 by default.
- Retain should generally be disabled for transient messages.

MQTT QoS does not replace the application-level LoRa ACK mechanism. The LoRa ACK is what confirms that the destination node accepted the command.

---

# 14. PlatformIO configuration

## 14.1 ESP8266 gateway

The gateway uses PlatformIO with the ESP8266 Arduino framework.

Example dependencies:

```ini
lib_deps =
    jgromes/RadioLib
    bblanchon/ArduinoJson
    knolleary/PubSubClient
    tzapu/WiFiManager
```

The board environment is:

```ini
[env:esp12e]
platform = espressif8266
board = esp12e
framework = arduino
```

## 14.2 LoRa-E5 Mini node

The node uses the STM32 Arduino framework.

Example configuration:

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

---

# 15. Current implementation status

The following table distinguishes functionality that has been tested from functionality that still needs additional hardware testing.

| Feature | Status |
|---|---|
| ESP8266 Wi-Fi connection | Tested |
| MQTT connection | Tested |
| MQTT command reception | Tested |
| LoRa transmission from gateway | Tested |
| LoRa reception at node | Tested |
| Relay activation | Tested |
| Fractional-second pulse timing | Tested |
| Node ACK transmission | Tested |
| Gateway ACK reception | Tested |
| ACK matching by ID and destination | Tested |
| Retry mechanism | Implemented and tested |
| Duplicate command protection | Tested |
| Duplicate ACK response | Tested |
| Message cache expiry | Tested |
| MQTT telemetry forwarding | Tested |
| OTA support | Implemented |
| Repeater forwarding | Implemented in node firmware; multi-node test pending |
| Multi-hop ACK routing | Implemented in node design; physical test pending |
| Multi-node collision behaviour | Not yet fully tested |

The current setup has one LoRa-E5 Mini node available for testing.

This is sufficient to verify direct gateway-to-node communication and the command/ACK retry mechanism.

It is not sufficient to validate actual repeater forwarding or multi-hop ACK routing.

---

# 16. Known limitations

The current implementation has several limitations that should be understood before deploying it as a larger network.

### 16.1 One outstanding command

The gateway processes one command at a time.

Commands arriving while another command is pending are rejected as busy.

A future version could introduce a command queue.

### 16.2 RAM-only pending command

The gateway stores the active command in RAM.

If the ESP8266 restarts while a command is pending, the command and retry state are lost.

### 16.3 Bounded blocking LoRa reception

The LoRa receive operation can block for up to the configured timeout.

This may delay MQTT processing and OTA handling slightly.

### 16.4 ACK means accepted, not completed

The node ACK indicates that the command was accepted and the relay operation started.

It does not confirm that the relay completed its pulse or that the connected electrical equipment operated correctly.

### 16.5 Temporary duplicate protection

The node's duplicate cache expires after 15 seconds.

Message IDs should be generated carefully to avoid accidental reuse.

### 16.6 Mesh functionality needs physical validation

Repeater forwarding and reverse ACK routing still need testing with multiple nodes.

Radio collisions, forwarding delays, routing loops, and lost ACKs should be evaluated before relying on mesh communication in a larger installation.

### 16.7 LoRa radio regulations

The 868 MHz band is subject to regional regulations, including restrictions that can apply to transmit power, duty cycle, and channel use.

The deployment must comply with the applicable rules.

---

# 17. Recommended testing procedure

When testing a new gateway or node, use the following order.

## Step 1 – Gateway startup

Confirm that the ESP8266:

- Connects to Wi-Fi.
- Starts the LoRa radio successfully.
- Connects to MQTT.
- Subscribes to `lorabridge/tx`.
- Starts ArduinoOTA.

## Step 2 – Node startup

Confirm that the node:

- Starts successfully.
- Initialises its LoRa radio.
- Configures the relay output.
- Starts the TIM2 hardware timer.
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

- Receives it.
- Matches the command ID.
- Matches the destination.
- Cancels the remaining retry attempts.
- Publishes the ACK to MQTT.

## Step 5 – Retry test

Temporarily prevent the gateway from receiving the ACK.

Confirm that it retransmits the same command up to the configured maximum number of attempts.

Be careful not to cause repeated physical relay activation when testing this scenario.

## Step 6 – Duplicate command test

Send the same command ID again within the cache expiry period.

Confirm that the node does not operate the relay again and instead resends the saved ACK.

## Step 7 – Cache expiry test

After the configured 15-second cache expiry, test the behaviour of the same ID again.

Only do this in a controlled environment because the command may execute again after the cache entry expires.

## Step 8 – Multi-node test

When a second LoRa-E5 Mini becomes available:

- Test direct communication with both nodes.
- Test forwarding through an intermediate node.
- Test reverse ACK forwarding.
- Test duplicate handling through the repeater.
- Test hop-limit enforcement.
- Test simultaneous or closely spaced transmissions.
- Check signal strength and packet reliability at each location.

---

# 18. Future development

The current implementation provides a working foundation for a small LoRa-based relay network.

Potential improvements include:

1. **Command queue:** Allow multiple MQTT commands to wait instead of rejecting commands while one is pending.
2. **Persistent command state:** Preserve pending commands across gateway restarts if required.
3. **Completed-operation reporting:** Allow nodes to send a separate message when a relay pulse finishes.
4. **Node discovery:** Allow nodes to announce themselves and report their status.
5. **Signal monitoring:** Collect RSSI and SNR information to assess link quality.
6. **Improved mesh routing:** Add route discovery, route maintenance, and more robust forwarding behaviour.
7. **Collision avoidance:** Introduce randomised forwarding delays and suitable scheduling.
8. **Security:** Add message authentication to prevent unauthorised devices from issuing commands.
9. **Node health reporting:** Add periodic heartbeat messages and battery or supply monitoring where supported.
10. **Gateway diagnostics:** Publish radio, Wi-Fi, MQTT, and command statistics through MQTT.

---

# 19. Conclusion

LoRaBridge provides a connection between an MQTT-based home automation system and remote LoRa relay nodes.

The ESP8266 gateway handles the Wi-Fi and MQTT connection, while the LoRa radio provides communication with remote devices.

The remote STM32WL nodes receive commands, control their relays, and return acknowledgements.

The application-level ACK and retry mechanism provides a way to detect missing responses and retransmit commands. Duplicate protection at the node prevents normal gateway retries from causing the same command to execute repeatedly within the cache lifetime.

The current single-node implementation has been tested for direct command transmission, relay activation, acknowledgement handling, retry behaviour, and duplicate protection.

The next major development step is validating the repeater and multi-hop ACK functionality with additional physical nodes.

**The goal of LoRaBridge is to provide a modular, expandable, and reliable LoRa communication layer for remote home automation and relay control.**
