#pragma once
#include <Arduino.h>

void airplayBegin();             // вызывать после подключения к Wi-Fi и MDNS.begin()
bool airplayWanted();            // есть активная сессия
void airplayOutput(bool enable); // занять/освободить I2S
void airplayDisconnect();
void airplayVolume(int percent);
void airplayTone(int bassDb, int trebleDb);
int airplayTakeVolume();         // громкость, присланная отправителем, или -1
void airplayInfo(String& title, String& subtitle, bool& playing);
