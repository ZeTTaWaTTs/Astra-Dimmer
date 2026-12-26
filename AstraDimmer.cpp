#include "wled.h"
#include <stdint.h>
#include <string.h>

/*
 * AstraDimmer v0.1
 * WLED 0.16.1 / ESP32 classic
 *
 * Receiver-only diagnostic build:
 * - Intercepts the AstraDimmer ESP-NOW packet.
 * - Validates magic, protocol version and voltage range.
 * - Tracks packet age, sender MAC, sequence and measured voltage.
 * - Does NOT change WLED brightness yet.
 *
 * Packet layout must match the transmitter exactly.
 */
class UsermodAstraDimmer : public Usermod {
  // "ASTR" in little-endian byte order.
  static constexpr uint32_t PACKET_MAGIC = 0x52545341UL;
  static constexpr uint8_t PROTOCOL_VERSION = 1;
  static constexpr uint16_t MAX_VOLTAGE_MV = 16000;

  struct __attribute__((packed)) AstraDimmerPacket {
    uint32_t magic;
    uint8_t version;
    uint16_t voltage_mV;
    uint32_t sequence;
    uint8_t flags;
  };

  bool packetSeen = false;
  bool linkActive = false;
  uint16_t lastVoltage_mV = 0;
  uint32_t lastSequence = 0;
  uint32_t lastPacketMs = 0;
  uint32_t validPackets = 0;
  uint32_t invalidPackets = 0;
  uint32_t timeoutMs = 1000;
  uint8_t senderMac[6] = {0};

  bool haveSequence = false;

  static bool sequenceIsNewer(uint32_t candidate, uint32_t previous) {
    // Wrap-safe comparison for a monotonically increasing uint32_t counter.
    return (int32_t)(candidate - previous) > 0;
  }

  void copyMac(const uint8_t* mac) {
    if (mac) memcpy(senderMac, mac, sizeof(senderMac));
  }

public:
  void setup() override {
    packetSeen = false;
    linkActive = false;
    lastVoltage_mV = 0;
    lastSequence = 0;
    lastPacketMs = 0;
    validPackets = 0;
    invalidPackets = 0;
    haveSequence = false;
    DEBUG_PRINTLN(F("[AstraDimmer] Usermod v0.1 ready; waiting for ESP-NOW packets."));
  }

  void loop() override {
    if (linkActive && (uint32_t)(millis() - lastPacketMs) > timeoutMs) {
      linkActive = false;
      DEBUG_PRINTLN(F("[AstraDimmer] ESP-NOW timeout; receiver marked offline."));
    }
  }

  bool onEspNowMessage(uint8_t* sender, uint8_t* payload, size_t len) override {
    if (payload == nullptr || len != sizeof(AstraDimmerPacket)) {
      invalidPackets++;
      return false; // Not our packet; let WLED process it normally.
    }

    AstraDimmerPacket packet;
    memcpy(&packet, payload, sizeof(packet));

    if (packet.magic != PACKET_MAGIC ||
        packet.version != PROTOCOL_VERSION ||
        packet.voltage_mV > MAX_VOLTAGE_MV) {
      invalidPackets++;
      return false; // Not a valid AstraDimmer packet.
    }

    // Ignore duplicate or out-of-order packets after the first valid packet.
    if (haveSequence && !sequenceIsNewer(packet.sequence, lastSequence)) {
      invalidPackets++;
      return true; // It is ours, but stale; do not pass it to WLED sync.
    }

    copyMac(sender);
    lastVoltage_mV = packet.voltage_mV;
    lastSequence = packet.sequence;
    lastPacketMs = millis();
    packetSeen = true;
    linkActive = true;
    haveSequence = true;
    validPackets++;

    // This v0.1 deliberately does not touch WLED brightness.
    return true; // Consume valid AstraDimmer packets.
  }

  void addToJsonInfo(JsonObject& root) override {
    JsonObject user = root["u"];
    if (user.isNull()) user = root.createNestedObject("u");

    JsonObject info = user.createNestedObject("AstraDimmer");
    info["status"] = linkActive ? "connected" : (packetSeen ? "timeout" : "waiting");
    info["voltage_mV"] = lastVoltage_mV;
    info["sequence"] = lastSequence;
    info["validPackets"] = validPackets;
    info["invalidPackets"] = invalidPackets;
    info["timeout_ms"] = timeoutMs;

    char macText[18];
    snprintf(macText, sizeof(macText), "%02X:%02X:%02X:%02X:%02X:%02X",
             senderMac[0], senderMac[1], senderMac[2],
             senderMac[3], senderMac[4], senderMac[5]);
    info["sender"] = packetSeen ? macText : "not received";
  }

  void addToConfig(JsonObject& root) override {
    JsonObject top = root.createNestedObject("AstraDimmer");
    top["timeoutMs"] = timeoutMs;
  }

  bool readFromConfig(JsonObject& root) override {
    JsonObject top = root["AstraDimmer"];
    if (top.isNull()) return false;

    uint32_t configuredTimeout = timeoutMs;
    if (getJsonValue(top["timeoutMs"], configuredTimeout, 1000U)) {
      if (configuredTimeout < 250U) configuredTimeout = 250U;
      if (configuredTimeout > 10000U) configuredTimeout = 10000U;
      timeoutMs = configuredTimeout;
    }
    return true;
  }
};

static UsermodAstraDimmer astraDimmer;
REGISTER_USERMOD(astraDimmer);
