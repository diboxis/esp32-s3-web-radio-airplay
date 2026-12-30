#pragma once
#include <SD.h>
#include <vector>
extern bool sdReady;
extern uint64_t sdTotal, sdUsed;
void sdBegin();
void sdUpdateUsage();
bool safePath(const String& p);
bool isAudio(const String& name);
bool removeRecursive(const String& path, int depth = 0);
std::vector<String> audioInFolder(const String& dir);
