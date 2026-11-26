// TouchPass Haptics - Adafruit DRV2605L implementation
// Minimal register-level driver (no extra library needed), see haptics.h for the pattern format.

#include "haptics.h"
#include <Wire.h>
#include <Preferences.h>

// ===== DRV2605L registers =====
#define DRV_ADDR          0x5A
#define DRV_REG_STATUS    0x00
#define DRV_REG_MODE      0x01
#define DRV_REG_RTPIN     0x02
#define DRV_REG_LIBRARY   0x03
#define DRV_REG_WAVESEQ1  0x04
#define DRV_REG_WAVESEQ2  0x05
#define DRV_REG_GO        0x0C
#define DRV_REG_OVERDRIVE 0x0D
#define DRV_REG_SUSTAINP  0x0E
#define DRV_REG_SUSTAINN  0x0F
#define DRV_REG_BREAK     0x10
#define DRV_REG_AUDIOMAX  0x13
#define DRV_REG_CLAMPV    0x17
#define DRV_REG_FEEDBACK  0x1A
#define DRV_REG_CONTROL3  0x1D

#define DRV_MODE_INTTRIG  0x00
#define DRV_MODE_REALTIME 0x05
#define DRV_MODE_STANDBY  0x40

#define DRV_LIB_ERM       1     // TS2200 library A (good default for small ERM discs)
#define DRV_LIB_LRA       6

// OD_CLAMP full-scale at 100% intensity. 0x8C (~3.0 V open-loop) is the chip's power-on
// default and suits the common 3 V vibration mini motor discs.
#define DRV_CLAMP_FULL    0x8C

// ===== Pattern limits =====
#define HAPTIC_MAX_STEPS    8
#define HAPTIC_PATTERN_MAX  96
#define HAPTIC_MIN_MS       10
#define HAPTIC_MAX_MS       3000
#define HAPTIC_EFFECT_MAX   123
#define HAPTIC_MIN_INTENSITY 20

struct HapticStep {
    char type;        // 'e' effect, 'p' pause, 'b' buzz
    uint8_t value;    // effect id or buzz strength %
    uint16_t ms;      // pause / buzz duration
};

struct HapticEventInfo {
    const char* key;
    const char* name;
    const char* defaultPattern;
};

static const HapticEventInfo EVENT_INFO[HAPTIC_EVENT_COUNT] = {
    {"boot",     "Power on",                 "e7"},
    {"match",    "Finger recognized",        "e1"},
    {"nomatch",  "Unknown finger",           "e47,p120,e47"},
    {"nokbd",    "Recognized, no keyboard",  "e1,p250,e52"},
    {"capture",  "Enrollment scan captured", "e24"},
    {"enrolled", "Enrollment complete",      "e12"},
    {"error",    "Enrollment failed",        "e14"},
};

// ===== State =====
enum HapticReqKind : uint8_t { REQ_PLAY, REQ_STOP, REQ_APPLY };

struct HapticRequest {
    HapticReqKind kind;
    char pattern[HAPTIC_PATTERN_MAX];
};

static Preferences hapticPrefs;
static QueueHandle_t hapticQueue = nullptr;
static int sdaPin = -1, sclPin = -1;
static volatile bool present = false;
static volatile bool configDirty = true;

static bool enabled = true;
static bool useLra = false;
static uint8_t intensity = 100;
static String eventPatterns[HAPTIC_EVENT_COUNT];

// ===== Pattern parsing =====

// Parses a pattern string into steps. Returns false (and sets err) if invalid.
static bool parsePattern(const char* s, HapticStep* steps, uint8_t* count, String* err) {
    *count = 0;
    const char* p = s;
    while (*p == ' ') p++;
    if (*p == '\0') return true;   // empty = silent

    while (*p) {
        if (*count >= HAPTIC_MAX_STEPS) {
            if (err) *err = "Too many steps (max " + String(HAPTIC_MAX_STEPS) + ")";
            return false;
        }
        char type = tolower(*p++);
        char* end;
        long a = strtol(p, &end, 10);
        if (end == p) {
            if (err) *err = "Missing number after '" + String(type) + "'";
            return false;
        }
        p = end;
        HapticStep st = {type, 0, 0};

        if (type == 'e') {
            if (a < 1 || a > HAPTIC_EFFECT_MAX) {
                if (err) *err = "Effect must be 1-" + String(HAPTIC_EFFECT_MAX);
                return false;
            }
            st.value = (uint8_t)a;
        } else if (type == 'p') {
            if (a < HAPTIC_MIN_MS || a > HAPTIC_MAX_MS) {
                if (err) *err = "Pause must be " + String(HAPTIC_MIN_MS) + "-" + String(HAPTIC_MAX_MS) + " ms";
                return false;
            }
            st.ms = (uint16_t)a;
        } else if (type == 'b') {
            if (*p != ':') {
                if (err) *err = "Buzz must be b<strength>:<ms>";
                return false;
            }
            p++;
            long ms = strtol(p, &end, 10);
            if (end == p || a < 1 || a > 100 || ms < HAPTIC_MIN_MS || ms > HAPTIC_MAX_MS) {
                if (err) *err = "Buzz needs strength 1-100 and " + String(HAPTIC_MIN_MS) + "-" + String(HAPTIC_MAX_MS) + " ms";
                return false;
            }
            p = end;
            st.value = (uint8_t)a;
            st.ms = (uint16_t)ms;
        } else {
            if (err) *err = "Unknown step type '" + String(type) + "'";
            return false;
        }

        steps[(*count)++] = st;
        while (*p == ' ') p++;
        if (*p == ',') {
            p++;
            while (*p == ' ') p++;
        } else if (*p != '\0') {
            if (err) *err = "Expected ',' between steps";
            return false;
        }
    }
    return true;
}

static String formatPattern(const HapticStep* steps, uint8_t count) {
    String out;
    for (uint8_t i = 0; i < count; i++) {
        if (i) out += ',';
        out += steps[i].type;
        if (steps[i].type == 'e') out += String(steps[i].value);
        else if (steps[i].type == 'p') out += String(steps[i].ms);
        else out += String(steps[i].value) + ":" + String(steps[i].ms);
    }
    return out;
}

// Validates and normalises a pattern; returns false on error.
static bool normalizePattern(const String& in, String* out, String* err) {
    if (in.length() >= HAPTIC_PATTERN_MAX) {
        if (err) *err = "Pattern too long";
        return false;
    }
    HapticStep steps[HAPTIC_MAX_STEPS];
    uint8_t count;
    if (!parsePattern(in.c_str(), steps, &count, err)) return false;
    *out = formatPattern(steps, count);
    return true;
}

// Make an error message safe to embed in a JSON string
static String jsonSafe(String msg) {
    msg.replace("\\", "/");
    msg.replace("\"", "'");
    return msg;
}

static int eventIndex(const String& key) {
    for (int i = 0; i < HAPTIC_EVENT_COUNT; i++) {
        if (key == EVENT_INFO[i].key) return i;
    }
    return -1;
}

// ===== Low-level I2C =====

static void drvWrite(uint8_t reg, uint8_t val) {
    Wire.beginTransmission(DRV_ADDR);
    Wire.write(reg);
    Wire.write(val);
    Wire.endTransmission();
}

static uint8_t drvRead(uint8_t reg) {
    Wire.beginTransmission(DRV_ADDR);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return 0xFF;
    if (Wire.requestFrom((uint8_t)DRV_ADDR, (uint8_t)1) != 1) return 0xFF;
    return Wire.read();
}

static bool drvProbe() {
    Wire.beginTransmission(DRV_ADDR);
    if (Wire.endTransmission() != 0) return false;
    uint8_t id = drvRead(DRV_REG_STATUS) >> 5;   // 3 = DRV2605, 7 = DRV2605L
    return id == 3 || id == 7;
}

// Push motor type + intensity to the chip. Only called from the haptic task (or before it starts).
static void drvApplyConfig() {
    drvWrite(DRV_REG_MODE, DRV_MODE_INTTRIG);   // leave standby
    drvWrite(DRV_REG_RTPIN, 0x00);
    drvWrite(DRV_REG_WAVESEQ1, 0);
    drvWrite(DRV_REG_OVERDRIVE, 0);
    drvWrite(DRV_REG_SUSTAINP, 0);
    drvWrite(DRV_REG_SUSTAINN, 0);
    drvWrite(DRV_REG_BREAK, 0);
    drvWrite(DRV_REG_AUDIOMAX, 0x64);

    uint8_t feedback = drvRead(DRV_REG_FEEDBACK);
    uint8_t control3 = drvRead(DRV_REG_CONTROL3);
    control3 &= ~0x08;                           // signed RTP data (0x7F = full scale)
    if (useLra) {
        drvWrite(DRV_REG_FEEDBACK, feedback | 0x80);          // N_ERM_LRA = LRA
        drvWrite(DRV_REG_CONTROL3, control3 | 0x01);          // LRA open loop (no auto-cal needed)
        drvWrite(DRV_REG_LIBRARY, DRV_LIB_LRA);
    } else {
        drvWrite(DRV_REG_FEEDBACK, feedback & 0x7F);          // N_ERM_LRA = ERM
        drvWrite(DRV_REG_CONTROL3, control3 | 0x20);          // ERM open loop
        drvWrite(DRV_REG_LIBRARY, DRV_LIB_ERM);
    }

    // In open-loop mode OD_CLAMP sets full-scale drive, so scaling it scales every effect.
    uint16_t clamp = (uint16_t)DRV_CLAMP_FULL * intensity / 100;
    drvWrite(DRV_REG_CLAMPV, (uint8_t)clamp);

    drvWrite(DRV_REG_MODE, DRV_MODE_STANDBY);    // idle in low-power standby
    configDirty = false;
}

static void drvStop() {
    drvWrite(DRV_REG_GO, 0);
    drvWrite(DRV_REG_RTPIN, 0);
    drvWrite(DRV_REG_MODE, DRV_MODE_STANDBY);
}

// ===== Playback task =====

static inline bool preempted() {
    return uxQueueMessagesWaiting(hapticQueue) > 0;
}

// Wait ms, returning false early if a new request arrived.
static bool waitMs(uint32_t ms) {
    uint32_t start = millis();
    while (millis() - start < ms) {
        if (preempted()) return false;
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    return true;
}

static void playPattern(const char* pattern) {
    HapticStep steps[HAPTIC_MAX_STEPS];
    uint8_t count;
    if (!parsePattern(pattern, steps, &count, nullptr) || count == 0) return;

    for (uint8_t i = 0; i < count; i++) {
        const HapticStep& st = steps[i];
        bool ok = true;

        if (st.type == 'e') {
            drvWrite(DRV_REG_MODE, DRV_MODE_INTTRIG);
            drvWrite(DRV_REG_WAVESEQ1, st.value);
            drvWrite(DRV_REG_WAVESEQ2, 0);
            drvWrite(DRV_REG_GO, 1);
            // Wait for the effect to finish (GO bit self-clears), max 3 s
            uint32_t start = millis();
            while ((drvRead(DRV_REG_GO) & 0x01) && millis() - start < 3000) {
                if (preempted()) { ok = false; break; }
                vTaskDelay(pdMS_TO_TICKS(5));
            }
        } else if (st.type == 'p') {
            drvWrite(DRV_REG_MODE, DRV_MODE_INTTRIG);
            ok = waitMs(st.ms);
        } else if (st.type == 'b') {
            drvWrite(DRV_REG_RTPIN, (uint8_t)((uint16_t)st.value * 127 / 100));
            drvWrite(DRV_REG_MODE, DRV_MODE_REALTIME);
            ok = waitMs(st.ms);
            drvWrite(DRV_REG_RTPIN, 0);
            drvWrite(DRV_REG_MODE, DRV_MODE_INTTRIG);
        }

        if (!ok) break;
    }
    drvStop();
}

static void hapticTask(void*) {
    HapticRequest req;
    for (;;) {
        if (xQueueReceive(hapticQueue, &req, portMAX_DELAY) != pdTRUE) continue;
        if (!present) continue;
        if (configDirty) drvApplyConfig();
        if (req.kind == REQ_PLAY) {
            playPattern(req.pattern);
        } else if (req.kind == REQ_STOP) {
            drvStop();
        }
    }
}

static void sendRequest(HapticReqKind kind, const char* pattern) {
    if (!hapticQueue) return;
    HapticRequest req;
    req.kind = kind;
    strlcpy(req.pattern, pattern ? pattern : "", sizeof(req.pattern));
    xQueueOverwrite(hapticQueue, &req);   // newest request wins and preempts playback
}

// ===== Settings =====

static void loadSettings() {
    hapticPrefs.begin("haptic", true);
    enabled = hapticPrefs.getBool("en", true);
    useLra = hapticPrefs.getBool("lra", false);
    intensity = constrain(hapticPrefs.getUChar("pwr", 100), HAPTIC_MIN_INTENSITY, 100);
    for (int i = 0; i < HAPTIC_EVENT_COUNT; i++) {
        String saved = hapticPrefs.getString(EVENT_INFO[i].key, EVENT_INFO[i].defaultPattern);
        String norm;
        eventPatterns[i] = normalizePattern(saved, &norm, nullptr) ? norm : String(EVENT_INFO[i].defaultPattern);
    }
    hapticPrefs.end();
}

// ===== Public API =====

bool hapticsBegin(int sda, int scl) {
    sdaPin = sda;
    sclPin = scl;
    loadSettings();

    Wire.begin(sdaPin, sclPin, 400000);
    present = drvProbe();
    if (present) drvApplyConfig();

    if (!hapticQueue) {
        hapticQueue = xQueueCreate(1, sizeof(HapticRequest));
        xTaskCreate(hapticTask, "haptics", 4096, nullptr, 1, nullptr);
    }
    return present;
}

bool hapticsAvailable() {
    return present;
}

void hapticsPlayEvent(HapticEvent event) {
    if (!enabled || !present || event >= HAPTIC_EVENT_COUNT) return;
    if (eventPatterns[event].length() == 0) return;
    sendRequest(REQ_PLAY, eventPatterns[event].c_str());
}

String getHapticJson() {
    // Re-probe if the controller wasn't found (e.g. wiring fixed while powered)
    if (!present && hapticQueue) {
        present = drvProbe();
        if (present) {
            configDirty = true;
            sendRequest(REQ_APPLY, "");
        }
    }

    String json = "{\"available\":" + String(present ? "true" : "false") +
                  ",\"enabled\":" + String(enabled ? "true" : "false") +
                  ",\"motor\":\"" + String(useLra ? "lra" : "erm") + "\"" +
                  ",\"intensity\":" + String(intensity) +
                  ",\"sda\":" + String(sdaPin) +
                  ",\"scl\":" + String(sclPin) +
                  ",\"maxSteps\":" + String(HAPTIC_MAX_STEPS) +
                  ",\"events\":[";
    for (int i = 0; i < HAPTIC_EVENT_COUNT; i++) {
        if (i) json += ",";
        json += "{\"key\":\"" + String(EVENT_INFO[i].key) + "\"" +
                ",\"name\":\"" + String(EVENT_INFO[i].name) + "\"" +
                ",\"pattern\":\"" + eventPatterns[i] + "\"" +
                ",\"default\":\"" + String(EVENT_INFO[i].defaultPattern) + "\"}";
    }
    json += "]}";
    return json;
}

String setHapticJson(JsonObject params) {
    // Validate everything first so a bad pattern doesn't leave a half-applied update
    JsonObject events = params["events"];
    String normalized[HAPTIC_EVENT_COUNT];
    bool changed[HAPTIC_EVENT_COUNT] = {false};
    if (!events.isNull()) {
        for (JsonPair kv : events) {
            int idx = eventIndex(kv.key().c_str());
            if (idx < 0) {
                return "{\"ok\":false,\"status\":\"Unknown event " + jsonSafe(kv.key().c_str()) + "\"}";
            }
            String err;
            if (!normalizePattern(kv.value().as<String>(), &normalized[idx], &err)) {
                return "{\"ok\":false,\"status\":\"" + String(EVENT_INFO[idx].name) + ": " + jsonSafe(err) + "\"}";
            }
            changed[idx] = true;
        }
    }
    if (!params["motor"].isNull()) {
        String m = params["motor"].as<String>();
        if (m != "erm" && m != "lra") return "{\"ok\":false,\"status\":\"Motor must be erm or lra\"}";
    }

    hapticPrefs.begin("haptic", false);
    if (!params["enabled"].isNull()) {
        enabled = params["enabled"].as<bool>();
        hapticPrefs.putBool("en", enabled);
    }
    if (!params["motor"].isNull()) {
        useLra = params["motor"].as<String>() == "lra";
        hapticPrefs.putBool("lra", useLra);
        configDirty = true;
    }
    if (!params["intensity"].isNull()) {
        intensity = constrain(params["intensity"].as<int>(), HAPTIC_MIN_INTENSITY, 100);
        hapticPrefs.putUChar("pwr", intensity);
        configDirty = true;
    }
    for (int i = 0; i < HAPTIC_EVENT_COUNT; i++) {
        if (changed[i]) {
            eventPatterns[i] = normalized[i];
            hapticPrefs.putString(EVENT_INFO[i].key, eventPatterns[i]);
        }
    }
    hapticPrefs.end();

    if (configDirty) sendRequest(REQ_APPLY, "");
    return "{\"ok\":true,\"status\":\"Haptics saved\"}";
}

String hapticPlayJson(JsonObject params) {
    if (!present) return "{\"ok\":false,\"status\":\"Haptic controller not detected\"}";

    String pattern;
    if (!params["pattern"].isNull()) {
        String err;
        if (!normalizePattern(params["pattern"].as<String>(), &pattern, &err)) {
            return "{\"ok\":false,\"status\":\"" + jsonSafe(err) + "\"}";
        }
    } else if (!params["event"].isNull()) {
        int idx = eventIndex(params["event"].as<String>());
        if (idx < 0) return "{\"ok\":false,\"status\":\"Unknown event\"}";
        pattern = eventPatterns[idx];
    } else {
        return "{\"ok\":false,\"status\":\"Missing pattern or event\"}";
    }

    // Test playback ignores the enabled switch so patterns can be previewed
    sendRequest(REQ_PLAY, pattern.c_str());
    return "{\"ok\":true}";
}

String hapticStopJson() {
    sendRequest(REQ_STOP, "");
    return "{\"ok\":true}";
}

String hapticResetJson() {
    hapticPrefs.begin("haptic", false);
    hapticPrefs.clear();
    hapticPrefs.end();
    loadSettings();
    configDirty = true;
    sendRequest(REQ_APPLY, "");
    return "{\"ok\":true,\"status\":\"Haptics reset to defaults\"}";
}

String hapticDiagnosticsJson() {
    return "{\"present\":" + String(present ? "true" : "false") +
           ",\"sda\":" + String(sdaPin) +
           ",\"scl\":" + String(sclPin) +
           ",\"motor\":\"" + String(useLra ? "lra" : "erm") + "\"" +
           ",\"intensity\":" + String(intensity) +
           ",\"enabled\":" + String(enabled ? "true" : "false") + "}";
}
