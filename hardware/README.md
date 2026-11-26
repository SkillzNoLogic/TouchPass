# Hardware

## Components

| Component | Description | Quantity |
|-----------|-------------|----------|
| Seeed XIAO ESP32-S3 | Recommended - USB HID + BLE | 1 |
| Seeed XIAO ESP32-C6 | Alternative - BLE only | 1 |
| R502-A | Capacitive fingerprint sensor module | 1 |
| External WiFi Antenna | Required for ESP32-S3 | 1 |
| Adafruit DRV2605L | Haptic motor controller (I2C, optional) | 1 |
| Vibration mini motor disc | Small ERM haptic motor (LRA also supported) | 1 |

## Wiring Diagram

```
R502-A Fingerprint Sensor          XIAO ESP32-S3
┌──────────────────────┐          ┌──────────────┐
│                      │          │              │
│  Pin 1 (VCC)  Red   ─┼──────────┼─── 3V3       │
│  Pin 2 (GND)  Black ─┼──────────┼─── GND       │
│  Pin 3 (TXD)  Yellow┼──────────┼─── D5 (RX)   │
│  Pin 4 (RXD)  Green ─┼──────────┼─── D4 (TX)   │
│  Pin 5 (IRQ)  Blue  ─┼──────────┼─── (unused)  │
│  Pin 6 (VT)   White ─┼──────────┼─── 3V3       │
│                      │          │              │
└──────────────────────┘          └──────────────┘

Adafruit DRV2605L                  XIAO ESP32-S3
┌──────────────────────┐          ┌──────────────┐
│  VIN                ─┼──────────┼─── 3V3       │
│  GND                ─┼──────────┼─── GND       │
│  SDA                ─┼──────────┼─── D0        │
│  SCL                ─┼──────────┼─── D1        │
│  IN/TRIG            ─┼          │  (unused)    │
│  Motor +  ── motor red wire     └──────────────┘
│  Motor -  ── motor blue/black wire
└──────────────────────┘

Configuration Interface: USB cable (UART0 on GPIO43/44 @ 115200 baud)
Note: Arduino IDE must have "USB CDC On Boot: Disabled" to avoid USB HID conflicts
```

## Pin Mapping

The silkscreen labels map to different GPIOs on each chip:

**Note for ESP32-S3:** Using D4/D5 (GPIO5/6) for fingerprint sensor. USB CDC requires "USB CDC On Boot: Disabled" in Arduino IDE.

### ESP32-S3

| Pin/Function | Description | ESP32-S3 Pin | GPIO |
|--------------|-------------|--------------|------|
| **Fingerprint Sensor (UART1)** | | | |
| VCC (Red) | Power 3.3V | 3V3 | - |
| GND (Black) | Ground | GND | - |
| TXD (Yellow) | Sensor TX → ESP RX | D5 | GPIO6 |
| RXD (Green) | Sensor RX ← ESP TX | D4 | GPIO5 |
| IRQ (Blue) | Finger detect | - | (unused) |
| VT (White) | Touch power | 3V3 | - |
| **Configuration Interface** | | | |
| USB Serial | UART0 (USB CDC disabled) | USB-C Port | GPIO43/44 |
| USB HID Keyboard | Native USB | USB-C Port | GPIO19/20 |
| **Haptic Controller (I2C)** | | | |
| VIN | Power 3.3V | 3V3 | - |
| GND | Ground | GND | - |
| SDA | I2C data | D0 | GPIO1 |
| SCL | I2C clock | D1 | GPIO2 |

### ESP32-C6

| Pin/Function | Description | ESP32-C6 Pin | GPIO |
|--------------|-------------|--------------|------|
| **Fingerprint Sensor (UART1)** | | | |
| VCC (Red) | Power 3.3V | 3V3 | - |
| GND (Black) | Ground | GND | - |
| TXD (Yellow) | Sensor TX → ESP RX | D7 | GPIO17 |
| RXD (Green) | Sensor RX ← ESP TX | D6 | GPIO16 |
| IRQ (Blue) | Finger detect | - | (unused) |
| VT (White) | Touch power | 3V3 | - |
| **Configuration Interface** | | | |
| USB Serial | Native USB CDC | USB-C Port | GPIO19/20 |
| **Haptic Controller (I2C)** | | | |
| VIN | Power 3.3V | 3V3 | - |
| GND | Ground | GND | - |
| SDA | I2C data | D0 | GPIO0 |
| SCL | I2C clock | D1 | GPIO1 |

## R502-A Wire Colors

| Wire Color | Pin | Function |
|------------|-----|----------|
| Red | 1 | VCC (3.3V) |
| Black | 2 | GND |
| Yellow | 3 | TXD (sensor output) |
| Green | 4 | RXD (sensor input) |
| Blue | 5 | IRQ (touch interrupt) |
| White | 6 | VT (touch power) |

## DRV2605L Haptic Notes

> ⚠️ The current 3D-printed enclosure does **not** fit the DRV2605L board or the motor - see [enclosure/README.md](../enclosure/README.md).

- I2C address 0x5A, driven by `firmware/haptics.cpp` (no extra Arduino library required)
- Power VIN from **3V3**: the Adafruit breakout pulls SDA/SCL up to VIN, and the ESP32 is not 5V tolerant
- The XIAO's default I2C pins (D4/D5) are used by the fingerprint UART, so I2C is on D0/D1
- Default motor type is ERM (vibration disc / coin motor). Switch to LRA in the web UI if you use a linear resonant actuator
- Intensity scales the DRV2605L's open-loop drive clamp; 100% ≈ 3.0V, which suits common 3V mini motor discs
- Optional: if the controller isn't detected at boot, TouchPass works normally without vibration

## Platform Comparison

| Feature | ESP32-S3 | ESP32-C6 |
|---------|----------|----------|
| USB HID Keyboard | ✓ Native | ✗ |
| BLE Keyboard | ✓ | ✓ |
| WiFi | ✓ External antenna | ✓ Built-in |
| Price | ~$7 | ~$5 |
| Recommended | Yes | Budget option |

## ESP32-S3 Notes

### External Antenna Required

The XIAO ESP32-S3 has weak built-in WiFi. You **must** connect the external antenna to the U.FL connector on the bottom-left of the board for WiFi to work.

### USB Port Recovery

If the firmware crashes and USB port disappears:
1. Unplug USB
2. Hold BOOT button
3. Plug in USB while holding BOOT
4. Release BOOT
5. Flash new firmware

## R502-A Sensor Notes

- Operating voltage: 3.3V DC
- Operating current: ~30mA active, ~2μA touch detect
- Serial baud rate: 57600
- Storage capacity: 200 fingerprints
- Built-in RGB LED ring for status feedback
- Capacitive sensing (works through thin materials)

## Future

This folder will contain:
- KiCad schematics
- PCB designs
- Gerber files for manufacturing
