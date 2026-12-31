#pragma once
// ===== Пины I2S DAC (PCM5102A / MAX98357A) =====
#define I2S_BCLK 14
#define I2S_LRC  15
#define I2S_DOUT 16
// ===== microSD (SPI) =====
#define SD_CS    10
#define SD_MOSI  11
#define SD_SCK   12
#define SD_MISO  13
#define SD_FREQ  20000000
// ===== Кнопка сброса Wi-Fi =====
#define RESET_BTN     0
#define RESET_HOLD_MS 5000
// ===== Сеть =====
#define AP_SSID      "ESP32-WebRadio"
#define MDNS_HOST    "webradio"
#define AIRPLAY_NAME "ESP32-S3 Audio"
#define DEFAULT_VOLUME 50  // 0..100
// ===== IR-приёмник (TSOP4838 / VS1838B) =====
#define IR_PIN 4
#define FW_VERSION "2.0.0"
