#include "wled.h"
#include <stdint.h>
#include <string.h>

/*
 * AstraDimmer v0.2
 * WLED 0.16.1 / ESP32 classic
 *
 * Receiver with brightness control:
 * - Intercepts the AstraDimmer ESP-NOW packet.
 * - Validates magic, protocol version and voltage range.
 * - Tracks packet age, sender MAC, sequence and measured voltage.
 * - Maps the measured voltage to WLED brightness (configurable).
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

  // Brightness control. mvMin > mvMax inverts the dimmer direction.
  bool dimEnabled = true;
  uint16_t mvMin = 0;
  uint16_t mvMax = 12000;
  uint8_t briMin = 10;
  uint8_t briMax = 255;
  volatile bool pendingApply = false;  // set in callback, applied in loop()

  void applyBrightness() {
    if (!dimEnabled || mvMin == mvMax || bri == 0) return;  // bri 0: LEDs switched off by user
    const long lo = min(briMin, briMax);
    const long hi = max(briMin, briMax);
    long target = map((long)lastVoltage_mV, (long)mvMin, (long)mvMax, (long)briMin, (long)briMax);
    target = constrain(target, lo, hi);
    if (target < 1) target = 1;
    if (target == bri) return;
    bri = target;
    stateUpdated(CALL_MODE_NO_NOTIFY);
  }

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
    DEBUG_PRINTLN(F("[AstraDimmer] Usermod v0.2 ready; waiting for ESP-NOW packets."));
  }

  void loop() override {
    if (pendingApply) {
      pendingApply = false;
      applyBrightness();
    }

    if (linkActive && (uint32_t)(millis() - lastPacketMs) > timeoutMs) {
      linkActive = false;
      haveSequence = false;  // transmitter may have rebooted and restarted its counter
      DEBUG_PRINTLN(F("[AstraDimmer] ESP-NOW timeout; receiver marked offline."));
    }
  }

  bool onEspNowMessage(uint8_t* sender, uint8_t* payload, uint8_t len) override {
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

    pendingApply = true;
    return true; // Consume valid AstraDimmer packets.
  }

  void addToJsonInfo(JsonObject& root) override {
    JsonObject user = root["u"];
    if (user.isNull()) user = root.createNestedObject("u");

    // O painel Info do WLED espera um array por linha.
    user.createNestedArray(F("Dimmer status")).add(
        linkActive ? "connected" : (packetSeen ? "timeout" : "waiting"));
    user.createNestedArray(F("Dimmer mV")).add(lastVoltage_mV);
    user.createNestedArray(F("Dimmer pacotes")).add(validPackets);
    user.createNestedArray(F("Dimmer invalidos")).add(invalidPackets);
    user.createNestedArray(F("Dimmer brilho")).add(bri);
  }

  void addToConfig(JsonObject& root) override {
    JsonObject top = root.createNestedObject("AstraDimmer");
    top["timeoutMs"] = timeoutMs;
    top["dimEnabled"] = dimEnabled;
    top["mvMin"] = mvMin;
    top["mvMax"] = mvMax;
    top["briMin"] = briMin;
    top["briMax"] = briMax;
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

    bool complete = true;
    complete &= getJsonValue(top["dimEnabled"], dimEnabled, true);
    complete &= getJsonValue(top["mvMin"], mvMin, (uint16_t)0);
    complete &= getJsonValue(top["mvMax"], mvMax, (uint16_t)12000);
    complete &= getJsonValue(top["briMin"], briMin, (uint8_t)10);
    complete &= getJsonValue(top["briMax"], briMax, (uint8_t)255);
    return complete;
  }
};

static UsermodAstraDimmer astraDimmer;
REGISTER_USERMOD(astraDimmer);
