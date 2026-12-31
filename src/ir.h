#pragma once
#include "state.h"
void irBegin(int pin);
const char* irPoll();               // имя действия для нажатой кнопки или nullptr
void irLearn(const String& action);  // ждать следующую кнопку 15 секунд
void irClear(const String& action);
void irToJson(JsonDocument& d);
