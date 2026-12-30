#pragma once
#include "state.h"
void playerBegin();
void playerLoop();
void playerCommand(const Command& c);
void playerStatus(JsonDocument& doc);
void playerAirplayActive(bool active);  // отдать/забрать I2S
