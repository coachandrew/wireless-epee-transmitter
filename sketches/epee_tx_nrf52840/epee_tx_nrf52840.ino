/*
 * PHASE 1 (AMENDED): WIRELESS EPEE TRANSMITTER (Seeed XIAO nRF52840)
 * Uses Enhanced ShockBurst (ESB) via nrf_to_nrf for <1ms latency
 * Weapon Pin A (20mm outer) -> GND | Weapon Pin B (center) -> D0
 * Hardware: 470R external pull-up (3V3 -> D0) + 10nF cap (D0 -> GND)
 */
#if defined(USE_TINYUSB)
#include <Adafruit_TinyUSB.h>
#endif
#include <nrf_to_nrf.h>

// CHANGE THIS: 1 = Left Fencer, 2 = Right Fencer
#define FENCER_ID 1

const int PIN_EPEE_B = D0;

// Pipe addresses (share last 4 bytes "FNCE", differ in LSByte [0])
const uint8_t ADDR_LEFT[6]  = "1FNCE";
const uint8_t ADDR_RIGHT[6] = "2FNCE";

const uint8_t RF_CHANNEL = 76; // 2476 MHz: above Wi-Fi Ch 1-11, below BLE Ch 39

// FIE Epee Contact Timing
const unsigned long MIN_CONTACT_MICROS      = 2000; // 2.0 ms continuous press
const unsigned long RELEASE_DEBOUNCE_MICROS = 1000; // 1.0 ms release debounce
const unsigned long HEARTBEAT_INTERVAL_MS   = (FENCER_ID == 1) ? 250 : 267;
const unsigned long HIT_RETRY_WINDOW_MS     = 15;   // Software retry window if write() fails

nrf_to_nrf radio;

typedef struct __attribute__((packed)) {
  uint8_t fencerId;
  uint8_t hitSeq;       // 0 = idle after boot; 1..255 = hit counter
  bool tipPressed;
  bool guardOrGround;
} EpeePacket;

EpeePacket pkt = {FENCER_ID, 0, false, false};

bool hitActive = false;
bool timingPress = false;
bool timingRelease = false;
bool pendingHitAck = false;

unsigned long pressStartMicros = 0;
unsigned long releaseStartMicros = 0;
unsigned long hitTimestampMs = 0;
unsigned long lastHeartbeat = 0;

bool sendState() {
  return radio.write(&pkt, sizeof(pkt));
}

void nextHitSeq() {
  pkt.hitSeq = (pkt.hitSeq >= 255) ? 1 : (pkt.hitSeq + 1);
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_EPEE_B, INPUT_PULLUP);

  if (!radio.begin()) {
    while (1);
  }

  radio.setPALevel(NRF_PA_MAX);
  radio.setDataRate(NRF_1MBPS);
  radio.setChannel(RF_CHANNEL);
  radio.setRetries((FENCER_ID == 1) ? 1 : 3, 4); // 500us vs 1000us, max 4 retries
  radio.enableDynamicPayloads();

  if (FENCER_ID == 1) {
    radio.openWritingPipe(ADDR_LEFT);
  } else {
    radio.openWritingPipe(ADDR_RIGHT);
  }
  radio.stopListening();
}

void loop() {
  bool rawPressed = (digitalRead(PIN_EPEE_B) == LOW);
  unsigned long nowMicros = micros();
  bool sentThisPass = false;

  if (!hitActive) {
    if (rawPressed) {
      if (!timingPress) {
        timingPress = true;
        pressStartMicros = nowMicros;
      } else if (nowMicros - pressStartMicros >= MIN_CONTACT_MICROS) {
        hitActive = true;
        timingPress = false;
        nextHitSeq();
        pkt.tipPressed = true;
        pkt.guardOrGround = false; // Phase 1A
        pendingHitAck = true;
        hitTimestampMs = millis();
      }
    } else {
      timingPress = false;
    }
  } else {
    if (!rawPressed) {
      if (!timingRelease) {
        timingRelease = true;
        releaseStartMicros = nowMicros;
      } else if (nowMicros - releaseStartMicros >= RELEASE_DEBOUNCE_MICROS) {
        hitActive = false;
        timingRelease = false;
        pkt.tipPressed = false;
        sentThisPass = true;
        if (sendState()) {
          pendingHitAck = false; // Release packet also carries current hitSeq
          lastHeartbeat = millis();
        }
      }
    } else {
      timingRelease = false;
    }
  }

  // Immediate transmit + fast retry for up to 15ms if a hit packet wasn't ACKed
  if (pendingHitAck && !sentThisPass) {
    if (sendState()) {
      pendingHitAck = false;
      lastHeartbeat = millis();
    } else if (millis() - hitTimestampMs >= HIT_RETRY_WINDOW_MS) {
      pendingHitAck = false; // Give up until next heartbeat if RX is off/out of range
    } else {
      delayMicroseconds((FENCER_ID == 1) ? 150 : 370); // Break lockstep if both TXs retry
    }
  }

  // Heartbeat (never interrupt a 2.0ms press or 1.0ms release measurement)
  unsigned long nowMs = millis();
  if (!timingPress && !timingRelease && !pendingHitAck &&
      (nowMs - lastHeartbeat >= HEARTBEAT_INTERVAL_MS)) {
    lastHeartbeat = nowMs;
    sendState();
  }
}
