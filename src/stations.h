#pragma once
#include "state.h"
extern std::vector<Station> stations;
void stationsLoad();
bool stationsSave(JsonArrayConst arr);  // проверяет и сохраняет список
void stationsToJson(JsonArray arr);
