#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#include "config.h"
#include "net.h"

static DNSServer dns;
static bool apMode = false;
static uint32_t pressedAt = 0, restartAt = 0, lostAt = 0;

bool netIsAp() { return apMode; }

bool netBegin() {
    pinMode(RESET_BTN, INPUT_PULLUP);
    Preferences p;
    p.begin("wifi");
    String ssid = p.getString("ssid", ""), pass = p.getString("pass", "");
    p.end();
    if (ssid.length()) {
        WiFi.mode(WIFI_STA);
        WiFi.setHostname(MDNS_HOST);
        WiFi.begin(ssid.c_str(), pass.c_str());
        uint32_t t = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - t < 20000) delay(200);
    }
    if (WiFi.status() == WL_CONNECTED) {
        WiFi.setSleep(false);
        WiFi.setAutoReconnect(true);
        Serial.printf("IP: %s\n", WiFi.localIP().toString().c_str());
    } else {
        apMode = true;
        WiFi.mode(WIFI_AP_STA);  // STA нужен для сканирования
        WiFi.softAP(AP_SSID);
        dns.start(53, "*", WiFi.softAPIP());
        Serial.printf("Точка доступа %s, http://%s\n", AP_SSID, WiFi.softAPIP().toString().c_str());
    }
    MDNS.begin(MDNS_HOST);
    MDNS.addService("http", "tcp", 80);
    return !apMode;
}

void netSaveAndRestart(const char* ssid, const char* pass) {
    Preferences p;
    p.begin("wifi");
    p.putString("ssid", ssid);
    p.putString("pass", pass);
    p.end();
    restartAt = millis() + 1500;
}

void netLoop() {
    if (apMode) dns.processNextRequest();
    if (restartAt && millis() > restartAt) ESP.restart();
    // Роутер мог стартовать позже нас: из режима AP раз в 5 минут перезагружаемся, если никто не подключён
    if (apMode && WiFi.softAPgetStationNum() == 0) {
        if (!lostAt) lostAt = millis();
        Preferences p;
        if (millis() - lostAt > 300000) {
            p.begin("wifi", true);
            bool saved = p.getString("ssid", "").length();
            p.end();
            if (saved) ESP.restart();
            lostAt = millis();
        }
    } else lostAt = 0;
    if (digitalRead(RESET_BTN) == LOW) {
        if (!pressedAt) pressedAt = millis();
        else if (millis() - pressedAt > RESET_HOLD_MS) netSaveAndRestart("", ""), pressedAt = millis();
    } else pressedAt = 0;
}
