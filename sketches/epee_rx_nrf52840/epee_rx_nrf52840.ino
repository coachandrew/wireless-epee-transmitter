/*
 * PHASE 1 (AMENDED): WIRELESS EPEE RECEIVER (Seeed XIAO nRF52840)
 * Drives PhotoMOS SSRs (TLP241A / TLP222A) via 220R series resistors
 * on D0 (Left) and D1 (Right), wired across the FSM's 3-pin epee tip inputs.
 */
#if defined(USE_TINYUSB)
#include <Adafruit_TinyUSB.h>
#endif
#include <nrf_to_nrf.h>

const int PIN_L_EPEE_SSR = D0;
const int PIN_R_EPEE_SSR = D1;

const uint8_t ADDR_LEFT[6]  = "1FNCE";
const uint8_t ADDR_RIGHT[6] = "2FNCE";
const uint8_t RF_CHANNEL    = 76; // Must match Transmitters

// Leave FALSE so the normal scoring machine handles 40-50ms lockout & reset.
const bool ENABLE_INTERNAL_LOCKOUT = false;

const unsigned long MIN_SSR_PULSE_MS  = 20;
const unsigned long LOCKOUT_WINDOW_MS = 45;
const unsigned long POST_HIT_BLOCK_MS = 2000;

nrf_to_nrf radio;

typedef struct __attribute__((packed)) {
  uint8_t fencerId;
  uint8_t hitSeq;
  bool tipPressed;
  bool guardOrGround;
} EpeePacket;

bool leftSynced = false;
bool rightSynced = false;
uint8_t lastLeftSeq = 0;
uint8_t lastRightSeq = 0;

bool leftTipHeld = false;
bool rightTipHeld = false;
unsigned long lastLeftSeen = 0;
unsigned long lastRightSeen = 0;

enum LockoutState { IDLE, WINDOW_OPEN, BLOCKED };
LockoutState lockoutState = IDLE;
unsigned long firstHitMillis = 0;

bool leftHitAccepted = false;
bool rightHitAccepted = false;
unsigned long leftSsrHoldUntil = 0;
unsigned long rightSsrHoldUntil = 0;

static void enableHighDriveOutput(int arduinoPin) {
  pinMode(arduinoPin, OUTPUT);
  digitalWrite(arduinoPin, LOW);
#if defined(NRF_GPIO)
  // nRF52840 default OUTPUT is S0S1 (~2mA max), which under-drives PhotoMOS LEDs.
  // Enable H0H1 high-drive (~10mA) so TLP241A/TLP222A switches crisply.
  NRF_GPIO->PIN_CNF[g_ADigitalPinMap[arduinoPin]] =
      (GPIO_PIN_CNF_DIR_Output << GPIO_PIN_CNF_DIR_Pos) |
      (GPIO_PIN_CNF_DRIVE_H0H1 << GPIO_PIN_CNF_DRIVE_Pos);
#endif
}

void setup() {
  Serial.begin(115200);

  enableHighDriveOutput(PIN_L_EPEE_SSR);
  enableHighDriveOutput(PIN_R_EPEE_SSR);

  if (!radio.begin()) {
    while (1);
  }

  radio.setPALevel(NRF_PA_MAX);
  radio.setDataRate(NRF_1MBPS);
  radio.setChannel(RF_CHANNEL);
  radio.enableDynamicPayloads();

  radio.openReadingPipe(1, ADDR_LEFT);
  radio.openReadingPipe(2, ADDR_RIGHT);
  radio.startListening();
}

void loop() {
  unsigned long now = millis();
  bool lNew = false;
  bool rNew = false;

  while (radio.available()) {
    EpeePacket pkt;
    radio.read(&pkt, sizeof(pkt));
    bool validPress = (pkt.tipPressed && !pkt.guardOrGround);

    if (pkt.fencerId == 1) {
      if (!leftSynced) {
        leftSynced = true;
        lastLeftSeq = pkt.hitSeq;
        if (validPress) lNew = true;
      } else if (pkt.hitSeq == 0) {
        lastLeftSeq = 0; // TX rebooted idle; re-sync without phantom hit
      } else if (pkt.hitSeq != lastLeftSeq) {
        lastLeftSeq = pkt.hitSeq;
        if (!pkt.guardOrGround) lNew = true; // Catches ultra-brief hits if press packet dropped
      } else if (validPress && !leftTipHeld) {
        lNew = true;
      }
      leftTipHeld = validPress;
      lastLeftSeen = now;
    } else if (pkt.fencerId == 2) {
      if (!rightSynced) {
        rightSynced = true;
        lastRightSeq = pkt.hitSeq;
        if (validPress) rNew = true;
      } else if (pkt.hitSeq == 0) {
        lastRightSeq = 0;
      } else if (pkt.hitSeq != lastRightSeq) {
        lastRightSeq = pkt.hitSeq;
        if (!pkt.guardOrGround) rNew = true;
      } else if (validPress && !rightTipHeld) {
        rNew = true;
      }
      rightTipHeld = validPress;
      lastRightSeen = now;
    }
  }

  // Fail-safe timeout if a transmitter goes out of range while held
  if (leftTipHeld && (now - lastLeftSeen > 1000))   leftTipHeld = false;
  if (rightTipHeld && (now - lastRightSeen > 1000)) rightTipHeld = false;

  if (!ENABLE_INTERNAL_LOCKOUT) {
    if (!leftTipHeld)  leftHitAccepted = false;
    if (!rightTipHeld) rightHitAccepted = false;

    if (lNew) {
      leftHitAccepted = true;
      leftSsrHoldUntil = now + MIN_SSR_PULSE_MS;
    }
    if (rNew) {
      rightHitAccepted = true;
      rightSsrHoldUntil = now + MIN_SSR_PULSE_MS;
    }
  } else {
    if (lockoutState == IDLE) {
      if (lNew || rNew) {
        firstHitMillis = now;
        lockoutState = WINDOW_OPEN;
        if (lNew) {
          leftHitAccepted = true;
          leftSsrHoldUntil = now + MIN_SSR_PULSE_MS;
        }
        if (rNew) {
          rightHitAccepted = true;
          rightSsrHoldUntil = now + MIN_SSR_PULSE_MS;
        }
      }
    } else if (lockoutState == WINDOW_OPEN) {
      if (now - firstHitMillis <= LOCKOUT_WINDOW_MS) {
        if (lNew && !leftHitAccepted) {
          leftHitAccepted = true;
          leftSsrHoldUntil = now + MIN_SSR_PULSE_MS;
        }
        if (rNew && !rightHitAccepted) {
          rightHitAccepted = true;
          rightSsrHoldUntil = now + MIN_SSR_PULSE_MS;
        }
      } else {
        lockoutState = BLOCKED;
      }
    } else if (lockoutState == BLOCKED) {
      if ((now - firstHitMillis >= POST_HIT_BLOCK_MS) && !leftTipHeld && !rightTipHeld) {
        leftHitAccepted = false;
        rightHitAccepted = false;
        lockoutState = IDLE;
      }
    }
  }

  bool lOut = leftHitAccepted || ((long)(leftSsrHoldUntil - now) > 0);
  bool rOut = rightHitAccepted || ((long)(rightSsrHoldUntil - now) > 0);

  digitalWrite(PIN_L_EPEE_SSR, lOut ? HIGH : LOW);
  digitalWrite(PIN_R_EPEE_SSR, rOut ? HIGH : LOW);
}
