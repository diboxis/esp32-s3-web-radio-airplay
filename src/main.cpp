#include <LittleFS.h>
#include "airplay_sink.h"
#include "net.h"
#include "player.h"
#include "stations.h"
#include "storage.h"
#include "web.h"

static QueueHandle_t commands;
static SemaphoreHandle_t stateMutex;

Lock::Lock() { xSemaphoreTakeRecursive(stateMutex, portMAX_DELAY); }
Lock::~Lock() { xSemaphoreGiveRecursive(stateMutex); }

bool postCommand(const char* name, int value, const char* arg) {
    Command c = {};
    strlcpy(c.name, name, sizeof(c.name));
    strlcpy(c.arg, arg, sizeof(c.arg));
    c.value = value;
    return xQueueSend(commands, &c, 0) == pdTRUE;
}

void setup() {
    Serial.begin(115200);
    stateMutex = xSemaphoreCreateRecursiveMutex();
    commands = xQueueCreate(8, sizeof(Command));
    if (!psramFound()) Serial.println("ВНИМАНИЕ: PSRAM не найдена, проверьте memory_type в platformio.ini");
    LittleFS.begin(true);
    stationsLoad();
    sdBegin();
    bool online = netBegin();
    playerBegin();
    if (online) airplayBegin();
    webBegin();
}

void loop() {
    Command c;
    while (xQueueReceive(commands, &c, 0) == pdTRUE) playerCommand(c);
    playerAirplayActive(airplayWanted());
    playerLoop();
    netLoop();
    webLoop();
}
