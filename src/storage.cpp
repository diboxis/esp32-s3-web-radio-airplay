#include <SPI.h>
#include <algorithm>
#include "config.h"
#include "settings.h"
#include "storage.h"

static SPIClass spi(FSPI);
bool sdReady = false;
uint64_t sdTotal = 0, sdUsed = 0;

void sdUpdateUsage() {
    if (!sdReady) return;
    sdTotal = SD.totalBytes();
    sdUsed = SD.usedBytes();
}

void sdBegin() {
    Config& c = cfg();
    spi.begin(c.sck, c.miso, c.mosi, c.cs);
    sdReady = SD.begin(c.cs, spi, SD_FREQ, "/sd", 10);
    sdUpdateUsage();
}

bool safePath(const String& p) {
    return p.startsWith("/") && p.length() < 250 && p.indexOf("/../") < 0 && !p.endsWith("/..") && p.indexOf('\\') < 0;
}

bool isAudio(const String& n) {
    String s = n;
    s.toLowerCase();
    return s.endsWith(".mp3") || s.endsWith(".wav") || s.endsWith(".flac") || s.endsWith(".m4a") ||
           s.endsWith(".aac") || s.endsWith(".ogg") || s.endsWith(".opus");
}

bool removeRecursive(const String& path, int depth) {
    if (depth > 8) return false;
    File f = SD.open(path);
    if (!f) return false;
    if (!f.isDirectory()) {
        f.close();
        return SD.remove(path);
    }
    for (File c = f.openNextFile(); c; c = f.openNextFile()) {
        String child = c.path();
        c.close();
        if (!removeRecursive(child, depth + 1)) return false;
    }
    f.close();
    return SD.rmdir(path);
}

std::vector<String> audioInFolder(const String& dir) {
    std::vector<String> out;
    File d = SD.open(dir);
    if (!d || !d.isDirectory()) return out;
    for (File c = d.openNextFile(); c; c = d.openNextFile()) {
        if (!c.isDirectory() && isAudio(c.name()) && c.name()[0] != '.') out.push_back(c.path());
    }
    std::sort(out.begin(), out.end(), [](const String& a, const String& b) { return strcasecmp(a.c_str(), b.c_str()) < 0; });
    return out;
}
