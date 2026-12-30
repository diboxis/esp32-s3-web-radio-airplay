#include <AsyncJson.h>
#include <ESPAsyncWebServer.h>
#include <WiFi.h>
#include "net.h"
#include "player.h"
#include "stations.h"
#include "storage.h"
#include "web_assets.h"

static AsyncWebServer server(80);
static AsyncWebSocket ws("/ws");
static volatile bool usageDirty = false, pushNow = false;

static String param(AsyncWebServerRequest* r, const char* name) {
    if (r->hasParam(name, true)) return r->getParam(name, true)->value();
    return r->hasParam(name) ? r->getParam(name)->value() : String();
}

static void reply(AsyncWebServerRequest* r, bool ok, const char* err = "Операция не выполнена") {
    r->send(ok ? 200 : 400, "text/plain; charset=utf-8", ok ? "OK" : err);
}

// Простая защита от запросов со сторонних сайтов: наш UI всегда шлёт этот заголовок
static bool fromUi(AsyncWebServerRequest* r) {
    if (r->hasHeader("X-Radio")) return true;
    reply(r, false, "Запрос отклонён");
    return false;
}

static void onWs(AsyncWebSocket*, AsyncWebSocketClient*, AwsEventType type, void* arg, uint8_t* data, size_t len) {
    if (type == WS_EVT_CONNECT) pushNow = true;
    if (type != WS_EVT_DATA) return;
    AwsFrameInfo* info = (AwsFrameInfo*)arg;
    if (!info->final || info->index || info->len != len || info->opcode != WS_TEXT) return;
    JsonDocument d;
    if (deserializeJson(d, data, len)) return;
    postCommand(d["cmd"] | "", d["value"] | 0, d["arg"] | "");
    pushNow = true;
}

static void listDir(AsyncWebServerRequest* r) {
    String path = param(r, "path");
    if (!path.length()) path = "/";
    if (!sdReady || !safePath(path)) return reply(r, false, "SD-карта недоступна");
    File d = SD.open(path);
    if (!d || !d.isDirectory()) return reply(r, false, "Папка не найдена");
    auto* res = new AsyncJsonResponse(true);
    JsonArray arr = res->getRoot().as<JsonArray>();
    int count = 0;
    for (File f = d.openNextFile(); f && count < 500; f = d.openNextFile(), count++) {
        JsonObject o = arr.add<JsonObject>();
        o["name"] = String(f.name());
        o["dir"] = f.isDirectory();
        o["size"] = f.size();
    }
    res->setLength();
    r->send(res);
}

// Файл пишется во временный .part и переименовывается после полной загрузки
static void upload(AsyncWebServerRequest* r, const String& filename, size_t index, uint8_t* data, size_t len, bool final) {
    if (!r->hasHeader("X-Radio")) return;
    String dir = r->hasParam("path") ? r->getParam("path")->value() : "/";
    String path = (dir == "/" ? "" : dir) + "/" + filename;
    if (!index) {
        if (!sdReady || !safePath(path) || filename.indexOf('/') >= 0) return;
        r->_tempFile = SD.open(path + ".part", "w");
        r->onDisconnect([path]() { SD.remove(path + ".part"); });
    }
    if (!r->_tempFile) return;
    if (len && r->_tempFile.write(data, len) != len) {
        r->_tempFile.close();
        SD.remove(path + ".part");
        return;
    }
    if (final) {
        r->_tempFile.close();
        if (SD.exists(path)) SD.remove(path);
        if (SD.rename(path + ".part", path)) r->_tempObject = strdup("ok");
        usageDirty = true;
    }
}

void webBegin() {
    ws.onEvent(onWs);
    server.addHandler(&ws);

    server.on("/", HTTP_GET, [](AsyncWebServerRequest* r) {
        auto* res = r->beginResponse(200, "text/html; charset=utf-8", INDEX_GZ, sizeof(INDEX_GZ));
        res->addHeader("Content-Encoding", "gzip");
        r->send(res);
    });
    server.on("/api/info", HTTP_GET, [](AsyncWebServerRequest* r) {
        r->send(200, "application/json", netIsAp() ? "{\"ap\":true}" : "{\"ap\":false}");
    });
    server.on("/api/wifi", HTTP_POST, [](AsyncWebServerRequest* r) {
        if (!fromUi(r)) return;
        String ssid = param(r, "ssid"), pass = param(r, "pass");
        if (!ssid.length() || ssid.length() > 32 || pass.length() > 64) return reply(r, false, "Проверьте имя сети и пароль");
        netSaveAndRestart(ssid.c_str(), pass.c_str());
        reply(r, true);
    });
    server.on("/api/stations", HTTP_GET, [](AsyncWebServerRequest* r) {
        auto* res = new AsyncJsonResponse(true);
        stationsToJson(res->getRoot().as<JsonArray>());
        res->setLength();
        r->send(res);
    });
    auto* save = new AsyncCallbackJsonWebHandler("/api/stations", [](AsyncWebServerRequest* r, JsonVariant& json) {
        if (!fromUi(r)) return;
        reply(r, json.is<JsonArray>() && stationsSave(json.as<JsonArrayConst>()), "Неверный список станций");
    });
    save->setMethod(HTTP_POST);
    server.addHandler(save);

    server.on("/api/fs", HTTP_GET, listDir);
    server.on("/api/mkdir", HTTP_POST, [](AsyncWebServerRequest* r) {
        if (!fromUi(r)) return;
        String p = param(r, "path");
        bool ok = sdReady && safePath(p) && SD.mkdir(p);
        usageDirty = true;
        reply(r, ok, "Не удалось создать папку");
    });
    server.on("/api/delete", HTTP_POST, [](AsyncWebServerRequest* r) {
        if (!fromUi(r)) return;
        String p = param(r, "path");
        postCommand("release");
        delay(50);  // даём loop() закрыть файл
        bool ok = sdReady && safePath(p) && p != "/" && removeRecursive(p);
        usageDirty = true;
        reply(r, ok, "Не удалось удалить");
    });
    server.on("/api/rename", HTTP_POST, [](AsyncWebServerRequest* r) {
        if (!fromUi(r)) return;
        String a = param(r, "path"), b = param(r, "to");
        postCommand("release");
        delay(50);  // даём loop() закрыть файл
        reply(r, sdReady && safePath(a) && safePath(b) && !SD.exists(b) && SD.rename(a, b), "Не удалось переименовать");
    });
    server.on(
        "/api/upload", HTTP_POST,
        [](AsyncWebServerRequest* r) { reply(r, r->_tempObject != nullptr, "Ошибка записи на SD"); }, upload);

    server.onNotFound([](AsyncWebServerRequest* r) {
        if (netIsAp()) r->redirect("http://" + WiFi.softAPIP().toString() + "/");
        else r->send(404);
    });
    server.begin();
}

void webLoop() {
    static uint32_t last = 0, lastUsage = 0;
    if (usageDirty && millis() - lastUsage > 5000) {
        usageDirty = false;
        lastUsage = millis();
        sdUpdateUsage();
        pushNow = true;
    }
    if (!pushNow && millis() - last < 1000) return;
    if (millis() - last < 100) return;
    last = millis();
    pushNow = false;
    ws.cleanupClients();
    if (!ws.count() || !ws.availableForWriteAll()) return;
    JsonDocument d;
    playerStatus(d);
    String out;
    serializeJson(d, out);
    ws.textAll(out);
}
