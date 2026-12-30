#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <vector>

enum class Source : uint8_t { RADIO, SD_CARD, AIRPLAY };

// Команды из веб-сервера выполняются только в loop(), чтобы не трогать плеер из чужих задач.
struct Command {
    char name[12];
    int value;
    char arg[256];
};
bool postCommand(const char* name, int value = 0, const char* arg = "");

struct Station {
    String name, url;
};

// Recursive mutex для общих строк и списка станций
struct Lock {
    Lock();
    ~Lock();
};
