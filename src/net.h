#pragma once
bool netBegin();   // true = подключены к роутеру, false = режим точки доступа
void netLoop();
bool netIsAp();
void netSaveAndRestart(const char* ssid, const char* pass);
