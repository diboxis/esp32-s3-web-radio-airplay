#include <LittleFS.h>
#include "stations.h"

std::vector<Station> stations;
static const char* FILE_PATH = "/stations.json";

static const char* DEFAULTS[][2] = {
    {"SomaFM Groove Salad", "https://ice1.somafm.com/groovesalad-128-mp3"},
    {"SomaFM Drone Zone", "https://ice1.somafm.com/dronezone-128-mp3"},
    {"Radio Paradise", "http://stream.radioparadise.com/mp3-128"},
    {"Radio Paradise FLAC", "http://stream.radioparadise.com/flacm"},
    {"Radio Swiss Jazz", "http://stream.srg-ssr.ch/m/rsj/mp3_128"},
    {"Radio Swiss Classic", "http://stream.srg-ssr.ch/m/rsc_de/mp3_128"},
    {"FIP", "http://icecast.radiofrance.fr/fip-midfi.mp3"},
    {"KEXP Seattle", "https://kexp.streamguys1.com/kexp160.aac"},
};

static bool fill(JsonArrayConst arr) {
    std::vector<Station> tmp;
    for (JsonObjectConst o : arr) {
        String name = o["name"] | "", url = o["url"] | "";
        if (!url.startsWith("http://") && !url.startsWith("https://")) continue;
        if (url.length() > 250 || tmp.size() >= 100) continue;
        tmp.push_back({name.length() ? name : url, url});
    }
    if (tmp.empty() && arr.size()) return false;
    Lock l;
    stations = tmp;
    return true;
}

void stationsToJson(JsonArray arr) {
    Lock l;
    for (auto& s : stations) {
        JsonObject o = arr.add<JsonObject>();
        o["name"] = s.name;
        o["url"] = s.url;
    }
}

bool stationsSave(JsonArrayConst arr) {
    if (!fill(arr)) return false;
    File f = LittleFS.open(FILE_PATH, "w");
    if (!f) return false;
    JsonDocument doc;
    stationsToJson(doc.to<JsonArray>());
    serializeJson(doc, f);
    return true;
}

void stationsLoad() {
    File f = LittleFS.open(FILE_PATH, "r");
    JsonDocument doc;
    if (f && !deserializeJson(doc, f) && fill(doc.as<JsonArrayConst>())) return;
    for (auto& d : DEFAULTS) stations.push_back({d[0], d[1]});
}
