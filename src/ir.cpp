#include <IRremote.hpp>
#include <Preferences.h>
#include "ir.h"

static const char* ACTIONS[] = {"toggle", "stop", "prev", "next", "volup", "voldown", "mute", "bassup", "bassdown",
                                "trebup", "trebdown", "st1", "st2", "st3", "st4", "st5", "st6", "st7", "st8", "st9"};
static const int COUNT = sizeof(ACTIONS) / sizeof(ACTIONS[0]);
static String codes[COUNT];
static String learning, lastCode;
static uint32_t learnUntil = 0, lastAt = 0;
static Preferences prefs;

static int indexOf(const String& a) {
    for (int i = 0; i < COUNT; i++)
        if (a == ACTIONS[i]) return i;
    return -1;
}

void irBegin(int pin) {
    prefs.begin("ir");
    for (int i = 0; i < COUNT; i++) codes[i] = prefs.getString(ACTIONS[i], "");
    IrReceiver.begin(pin, DISABLE_LED_FEEDBACK);
}

void irLearn(const String& action) {
    if (indexOf(action) < 0) return;
    learning = action;
    learnUntil = millis() + 15000;
}

void irClear(const String& action) {
    int i = indexOf(action);
    if (i < 0) return;
    codes[i] = "";
    prefs.remove(ACTIONS[i]);
    learning = "";
}

const char* irPoll() {
    if (learning.length() && millis() > learnUntil) learning = "";
    if (!IrReceiver.decode()) return nullptr;
    auto& d = IrReceiver.decodedIRData;
    bool repeat = d.flags & IRDATA_FLAGS_IS_REPEAT;
    String code;
    if (d.protocol == UNKNOWN) {
        if (d.decodedRawData) code = "H:" + String((uint32_t)d.decodedRawData, HEX);  // неизвестный протокол: хеш
    } else {
        code = String((int)d.protocol) + ":" + String(d.address, HEX) + ":" + String(d.command, HEX);
    }
    IrReceiver.resume();
    if (!code.length()) return nullptr;
    // многие старые пульты повторяют посылку без флага повтора
    if (code == lastCode && millis() - lastAt < 250) repeat = true;
    lastCode = code;
    lastAt = millis();
    if (learning.length()) {
        if (repeat) return nullptr;
        int i = indexOf(learning);
        for (int j = 0; j < COUNT; j++)
            if (codes[j] == code) {
                codes[j] = "";
                prefs.remove(ACTIONS[j]);
            }
        if (i >= 0) {
            codes[i] = code;
            prefs.putString(ACTIONS[i], code);
        }
        learning = "";
        return nullptr;
    }
    for (int i = 0; i < COUNT; i++) {
        if (codes[i] != code) continue;
        // при удержании повторяются только громкость и тембр
        bool holdable = i == 4 || i == 5 || (i >= 7 && i <= 10);
        return (!repeat || holdable) ? ACTIONS[i] : nullptr;
    }
    return nullptr;
}

void irToJson(JsonDocument& d) {
    d["learn"] = learning;
    JsonObject o = d["ir"].to<JsonObject>();
    for (int i = 0; i < COUNT; i++) o[ACTIONS[i]] = codes[i];
}
