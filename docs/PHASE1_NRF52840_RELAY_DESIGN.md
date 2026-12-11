# Phase 1: XIAO nRF52840 ESB + PhotoMOS 3-Pin Relay Design

## Overview

Instead of receiving wireless weapon packets directly on the FSM ESP32 (whose
single 2.4 GHz radio is busy running `AP + STA` Wi-Fi and cloud MQTT-over-TLS),
Phase 1 uses a **dedicated 3rd MCU (`Seeed XIAO nRF52840`)** as an internal
hit-relay receiver connected across the FSM's existing 3-pin epee inputs via
**PhotoMOS solid-state relays**.

- **Zero FSM firmware changes**: `3WeaponSensor`, `FencingStateMachine`,
  `AutoRef` (including `LongHitDetector` blade-hold gestures), `Opp2Handler`,
  16x16 hit lights, and the S3 matrix UART path all operate unchanged.
- **Sub-millisecond RF link & multi-week guard battery life**: Nordic Enhanced
  ShockBurst (`nrf_to_nrf` at 1 Mbps on 2476 MHz, Channel 76) avoids Wi-Fi
  CSMA contention and keeps weapon battery draw microamp-low between touches.
- **Dual wired/wireless compatibility**: Wiring the PhotoMOS SSR outputs in
  parallel with the FSM's 3-pin banana jacks allows standard wired body cords
  to work anytime the wireless transmitters are switched off.

---

## Bill of Materials

### Weapon Transmitters (Quantities for 2 Weapons)
- **2x Seeed Studio XIAO nRF52840**
- **2x `470 Ohm` resistors** ? external pull-up (`3V3 -> D0`) to reject sweat/humidity leakage (`RC = 4.7 us` with `10 nF`)
- **2x `10 nF` (`103`) ceramic capacitors** ? ESD/RF noise filter (`D0 -> GND`)
- **2x `3.7 V` 1S LiPo batteries (`150-250 mAh`, e.g. `401230` / `501525`)** ? soldered to XIAO `BAT+` / `BAT-` pads (charges over XIAO USB-C)
- **2x Mini SPDT slide switches (`SS12D00`)** ? inline on `BAT+`
- **2x Epee guard plugs / `4 mm` banana leads** ? `20 mm outer (Pin A) -> GND`, `center (Pin B) -> D0`
- **Heat-shrink + `4-5 mm` EVA foam / TPU holder** ? insulates the PCB inside the steel bell guard and spaces the ceramic antenna off the metal surface

### Receiver + Hit-Relay Board (x1, at FSM)
- **1x Seeed Studio XIAO nRF52840** ? powered from FSM `5V` & `GND` (or USB-C)
- **2x DIP-4 PhotoMOS SSRs**: **`TLP222A`** (`~0.2 ms` turn-on, `< 2 Ohm` `R_on`) or **`TLP241A`** (driven in nRF52840 `H0H1` high-drive mode at `~9 mA`)
- **2x `220 Ohm` (or `270 Ohm`) resistors** ? series LED current limiters (`D0` / `D1` -> SSR Pin 1)
- **1x Small perfboard (`~3 x 4 cm`)** + hookup leads to FSM Left/Right 3-pin inputs

---

## Wiring Diagram

```text
WEAPON TX (x2, inside bell guard):
  3V3 ??[ 470R ]????? D0 ????? Epee Socket Pin B (Center)
                  ? 10nF
  GND ???????????????????????? Epee Socket Pin A (20mm outer)


RECEIVER (x1, at FSM):
  XIAO D0 (H0H1) ??[ 220R ]??? Pin 1 [ TLP241A / TLP222A #1 ] Pin 4 ??? FSM Left  20mm outer
  XIAO GND ??????????????????? Pin 2 [     (Left Epee)      ] Pin 3 ??? FSM Left  center pin

  XIAO D1 (H0H1) ??[ 220R ]??? Pin 1 [ TLP241A / TLP222A #2 ] Pin 4 ??? FSM Right 20mm outer
  XIAO GND ??????????????????? Pin 2 [    (Right Epee)      ] Pin 3 ??? FSM Right center pin
```

*(Never use mechanical relays or wire raw MCU GPIOs directly to the FSM's 3-pin
inputs: `3WeaponSensor` dynamically reverses pin direction and polarity at
`6.6 kHz` / `150 us`.)*

---

## Firmware Sketches

- Transmitter: [`sketches/epee_tx_nrf52840/epee_tx_nrf52840.ino`](../sketches/epee_tx_nrf52840/epee_tx_nrf52840.ino) (`FENCER_ID = 1` for Left, `2` for Right)
- Receiver: [`sketches/epee_rx_nrf52840/epee_rx_nrf52840.ino`](../sketches/epee_rx_nrf52840/epee_rx_nrf52840.ino)
