#pragma once
#include "state.h"

struct Config {
    int bclk, lrc, dout, cs, mosi, sck, miso, ir;  // пины
    int bufKb, preKb, apMs, dmaMs, core;           // аудиобуферы
    int bass, treble, autoplay;
};
Config& cfg();                                // загружается из NVS при первом вызове
void cfgStore(const char* key, int value);    // одна настройка
String cfgApply(const String& list);          // "ключ=значение;..." , возвращает текст ошибки
void cfgReset();
void cfgToJson(JsonObject o);
