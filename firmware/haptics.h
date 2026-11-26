// TouchPass Haptics - Adafruit DRV2605L haptic motor controller
//
// The DRV2605L is driven over I2C (address 0x5A). Patterns are played from a
// background FreeRTOS task, so vibrating never delays fingerprint scanning or
// password typing. A new request preempts whatever is currently playing.
//
// Pattern format (stored in flash and sent over serial), up to 8 comma-separated steps:
//   eN      play built-in effect N (1-123, TI ERM/LRA effect library)
//   pN      pause N milliseconds (10-3000)
//   bS:N    custom buzz at S% strength (1-100) for N milliseconds (10-3000)
// e.g. "e1,p120,b80:250"  -> strong click, 120 ms gap, 250 ms buzz at 80%
// An empty pattern means "no vibration" for that event.

#ifndef TOUCHPASS_HAPTICS_H
#define TOUCHPASS_HAPTICS_H

#include <Arduino.h>
#include <ArduinoJson.h>

enum HapticEvent : uint8_t {
    HAPTIC_BOOT,         // Device powered on
    HAPTIC_MATCH,        // Enrolled finger recognised, password typed
    HAPTIC_NO_MATCH,     // Unknown finger
    HAPTIC_NO_KEYBOARD,  // Finger recognised, but no keyboard connected
    HAPTIC_CAPTURE,      // One enrollment scan captured
    HAPTIC_ENROLLED,     // Enrollment finished successfully
    HAPTIC_ERROR,        // Enrollment failed / timed out
    HAPTIC_EVENT_COUNT
};

// Initialise I2C + DRV2605L, load saved settings and start the playback task.
// Returns true if the controller was detected.
bool hapticsBegin(int sdaPin, int sclPin);

bool hapticsAvailable();

// Play the user's pattern for an event (no-op when haptics are disabled).
void hapticsPlayEvent(HapticEvent event);

// Serial command handlers (JSON fragments, see SerialCommandHandler.h)
String getHapticJson();
String setHapticJson(JsonObject params);
String hapticPlayJson(JsonObject params);
String hapticStopJson();
String hapticResetJson();

// Short JSON object for the diagnostics command
String hapticDiagnosticsJson();

#endif // TOUCHPASS_HAPTICS_H
