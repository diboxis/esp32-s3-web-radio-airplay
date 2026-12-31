#include <Preferences.h>
#include "config.h"
#include "settings.h"

// Читаются пропатченной библиотекой ESP32-audioI2S (scripts/patch_audio.py)
size_t g_audioInBuf = 1024 * 1024;
size_t g_audioPrebuf = 64 * 1024;

static Config c;
struct Item {
    const char* key;
    int* value;
    int def, min, max;
};
// первые PINS элементов это пины
static const Item ITEMS[] = {
    {"bclk", &c.bclk, I2S_BCLK, 1, 48},   {"lrc", &c.lrc, I2S_LRC, 1, 48},   {"dout", &c.dout, I2S_DOUT, 1, 48},
    {"cs", &c.cs, SD_CS, 1, 48},          {"mosi", &c.mosi, SD_MOSI, 1, 48}, {"sck", &c.sck, SD_SCK, 1, 48},
    {"miso", &c.miso, SD_MISO, 1, 48},    {"ir", &c.ir, IR_PIN, 1, 48},      {"buf", &c.bufKb, 1024, 256, 4096},
    {"pre", &c.preKb, 64, 0, 512},        {"apms", &c.apMs, 2500, 500, 4000}, {"dma", &c.dmaMs, 120, 40, 300},
    {"core", &c.core, 1, 0, 1},           {"bass", &c.bass, 0, -12, 12},     {"treble", &c.treble, 0, -12, 12},
    {"auto", &c.autoplay, 0, 0, 1},
};
static const int PINS = 8;

static void publish() {
    g_audioInBuf = (size_t)c.bufKb * 1024;
    g_audioPrebuf = (size_t)min(c.preKb, c.bufKb / 2) * 1024;
}

// Свободные GPIO ESP32-S3 с OPI PSRAM (без USB, flash/PSRAM, UART и strapping-пинов)
static bool pinAllowed(int p) {
    return (p >= 1 && p <= 18 && p != 3) || p == 21 || (p >= 38 && p <= 42) || p == 47 || p == 48;
}

Config& cfg() {
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        Preferences p;
        p.begin("cfg");
        for (auto& i : ITEMS) *i.value = constrain(p.getInt(i.key, i.def), i.min, i.max);
        p.end();
        publish();
    }
    return c;
}

void cfgStore(const char* key, int value) {
    cfg();
    for (auto& i : ITEMS) {
        if (strcmp(i.key, key)) continue;
        *i.value = constrain(value, i.min, i.max);
        Preferences p;
        p.begin("cfg");
        p.putInt(key, *i.value);
        p.end();
    }
    publish();
}

String cfgApply(const String& list) {
    cfg();
    const int n = sizeof(ITEMS) / sizeof(ITEMS[0]);
    int v[n];
    for (int i = 0; i < n; i++) v[i] = *ITEMS[i].value;
    String s = ";" + list + ";";
    for (int i = 0; i < n; i++) {
        String tag = String(";") + ITEMS[i].key + "=";
        int at = s.indexOf(tag);
        if (at >= 0) v[i] = s.substring(at + tag.length()).toInt();
        if (v[i] < ITEMS[i].min || v[i] > ITEMS[i].max) return String("Значение вне диапазона: ") + ITEMS[i].key;
    }
    for (int i = 0; i < PINS; i++) {
        if (!pinAllowed(v[i])) return String("GPIO ") + v[i] + " нельзя использовать";
        for (int j = 0; j < i; j++)
            if (v[i] == v[j]) return String("GPIO ") + v[i] + " назначен дважды";
    }
    for (int i = 0; i < n; i++) cfgStore(ITEMS[i].key, v[i]);
    return "";
}

void cfgReset() {
    Preferences p;
    p.begin("cfg");
    p.clear();
}

void cfgToJson(JsonObject o) {
    cfg();
    for (auto& i : ITEMS) o[i.key] = *i.value;
}
