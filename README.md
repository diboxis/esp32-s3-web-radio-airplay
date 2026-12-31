# ESP32-S3 Web Radio + AirPlay

Интернет-радио, приёмник AirPlay 1, плеер и файловый менеджер microSD на ESP32-S3 с PSRAM.

## Возможности
- Интернет-радио HTTP/HTTPS (MP3, AAC, FLAC, OGG), названия треков из ICY-метаданных.
- До 100 станций в LittleFS, редактирование, экспорт JSON, импорт JSON/M3U.
- AirPlay 1 (RAOP): устройство `ESP32-S3 Audio`. При подключении радио или SD останавливаются.
- SD-плеер (MP3, WAV, FLAC, M4A, AAC, OGG, Opus): папки, перемотка, повтор, перемешивание.
- Файловый менеджер по Wi-Fi: загрузка, папки, переименование, удаление, занятое место.
- Веб-интерфейс в тёмной теме: `http://webradio.local`.

## Новое в версии 2
- Вкладка «Настройки»: буфер потока, предзагрузка, буферы AirPlay, ядро декодера, пины GPIO.
- IR-пульт: «Назначить», затем кнопка на пульте. Приёмник TSOP4838 / VS1838B: OUT на GPIO 4, питание 3,3 В (порядок ножек проверьте по даташиту).
- Тембр НЧ/ВЧ (±12 дБ) и автозапуск последней радиостанции на главной странице.
- Исправлена ошибка вывода AirPlay, вызывавшая треск; увеличены сетевые буферы для FLAC.

Если FLAC прерывается, увеличьте «Предзагрузку» до 256–512 КБ. Если трещит AirPlay, увеличьте его буферы.

## Распиновка (по умолчанию)
| DAC (PCM5102A / MAX98357A) | GPIO |
|---|---|
| BCK / BCLK | 14 |
| LCK / LRC | 15 |
| DIN | 16 |

| microSD (SPI, FAT32) | GPIO |
|---|---|
| CS | 10 |
| MOSI | 11 |
| SCK | 12 |
| MISO | 13 |

| IR-приёмник | GPIO |
|---|---|
| OUT | 4 |

Кнопка BOOT (GPIO0): удерживайте 5 секунд во время работы, чтобы сбросить Wi-Fi.
У PCM5102A вывод SCK соедините с GND. Пины меняются во вкладке «Настройки».

## Плата
ESP32-S3 с flash от 8 МБ и **OPI PSRAM** (N8R8, N16R8). Для Quad PSRAM (например N8R2) замените в `platformio.ini` `qio_opi` на `qio_qspi`.

## Прошивка
Скачайте `firmware_merged.bin` из раздела Releases и запишите с адреса `0x0`:

    esptool --chip esp32s3 --baud 921600 write-flash 0x0 firmware_merged.bin

Или через веб-флешер в Chrome/Edge (например https://espressif.github.io/esptool-js/), адрес `0x0`.
Повторная прошивка merged-образом сбрасывает Wi-Fi, настройки и коды пульта.

## Первый запуск
1. Подключитесь к открытой сети `ESP32-WebRadio`.
2. Откроется страница настройки (или зайдите на http://192.168.4.1), введите SSID и пароль.
3. Откройте http://webradio.local. Лог с IP-адресом идёт в UART, 115200.

## Ограничения
- Только AirPlay 1. AirPlay 2 и мультирум не поддерживаются.
- В режиме AirPlay треки переключаются на телефоне.
- У веб-интерфейса нет пароля: используйте только в доверенной сети.

## Сборка
    pio run

GitHub Actions собирает проект при push в `main` и создаёт Release по номеру `FW_VERSION`.

## Библиотеки
[ESP32-audioI2S](https://github.com/schreibfaul1/ESP32-audioI2S) (GPL-3.0), [airplay-cpp](https://github.com/mvoss96/airplay-cpp) (MIT), [Arduino-IRremote](https://github.com/Arduino-IRremote/Arduino-IRremote), ESPAsyncWebServer, AsyncTCP, ArduinoJson.
