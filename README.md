# AstraDimmer Usermod v0.2

Target: WLED 0.16.1, ESP32 classic.

## What's new in v0.2

- Controls WLED brightness from the received voltage (`dimEnabled`, `mvMin`, `mvMax`, `briMin`, `briMax` in the Usermod settings).
- Accepts a restarted sequence counter after a timeout.
- `flags` bit 0 = simulated value.

## What this version does

- Intercepts ESP-NOW messages through the WLED Usermod hook.
- Validates the packet signature, protocol version and voltage range.
- Tracks the sender MAC, voltage, sequence number and packet timeout.
- Exposes diagnostics in WLED `/json/info` under `u.AstraDimmer`.
- Persists the communication timeout in WLED configuration.

## ESP-NOW packet contract

The transmitter must send this packed structure (same field order and widths):

```cpp
struct __attribute__((packed)) AstraDimmerPacket {
  uint32_t magic;       // 0x52545341 (bytes on air: 'A','S','T','R')
  uint8_t  version;     // 1
  uint16_t voltage_mV;  // INA226-derived input voltage in millivolts
  uint32_t sequence;    // increment for each packet
  uint8_t  flags;       // reserved; send 0 for now
};
```

Packet size: 12 bytes. Send every 100 ms as planned.

## Add to a WLED 0.16.1 build

Place this folder in the WLED source tree as:

`WLED/usermods/AstraDimmer/`

Then add `AstraDimmer` to `custom_usermods` in the PlatformIO environment override used for the ESP32 classic build. WLED 0.16+ uses `REGISTER_USERMOD()` and `library.json`.

Example environment override (the exact environment name must match the target selected for the DOM-WLE-ACLE):

```ini
[env:your_esp32_environment]
extends = env:esp32dev
custom_usermods =
  ${env:esp32dev.custom_usermods}
  AstraDimmer
```

## Diagnostics

After flashing, query:

`http://<wled-ip>/json/info`

Look under:

```json
{
  "u": {
    "AstraDimmer": {
      "status": "waiting | connected | timeout",
      "voltage_mV": 0,
      "sequence": 0,
      "validPackets": 0,
      "invalidPackets": 0,
      "timeout_ms": 1000,
      "sender": "..."
    }
  }
}
```

## Important validation notes

- ESP-NOW must already be enabled in WLED's build/configuration and initialized by WLED.
- The transmitter and receiver must use the same Wi-Fi channel.
- The receiver consumes only valid AstraDimmer packets; unrelated ESP-NOW packets are left to WLED.
- This source has not yet been compiled against the exact DOM-WLE-ACLE board environment. Verify the PlatformIO environment and compile before flashing.
