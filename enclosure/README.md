# Enclosure

3D-printable case for TouchPass (`touchpass enclosure.f3d` - Fusion 360 source, `touchpass enclosure.f3d.stl` - print-ready).

## ⚠️ Does not fit the haptic hardware

This enclosure was designed for the original build (XIAO ESP32 + R502-A fingerprint sensor). It **does not have room for the Adafruit DRV2605L haptic controller or the vibration motor** added in v1.1.0.

Options until an updated case is available:

- Modify the Fusion 360 source to add space for the DRV2605L breakout (~18 x 25 mm) and the motor (e.g. a 10 mm vibration disc, ideally glued against an inside wall so the vibration carries to the user's finger)
- Build without haptics - the firmware detects the missing controller and runs normally

Contributions of an updated enclosure are welcome.
