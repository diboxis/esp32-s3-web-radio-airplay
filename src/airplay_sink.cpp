// AirPlay 1 (RAOP) на базе mvoss96/airplay-cpp (MIT).
#include <ESP_I2S.h>
#include <WiFi.h>
#include <airplay.h>
#include <mdns.h>
#include <algorithm>
#include <atomic>
#include "airplay_sink.h"
#include "config.h"

static I2SClass i2s;
static SemaphoreHandle_t i2sMutex = xSemaphoreCreateMutex();
static SemaphoreHandle_t metaMutex = xSemaphoreCreateMutex();
static bool outputReady = false;
static std::atomic<int> gain{128};  // 0..256
static std::atomic<int> senderVolume{-1};
static std::atomic<bool> wanted{false}, playingNow{false};
static char metaTitle[128], metaArtist[128];

class Output : public airplay::AudioSink {
  public:
    size_t write(const int16_t* samples, size_t frames) override {
        static int16_t buf[airplay::FRAMES_PER_PACKET * 2 * 2];
        size_t done = 0;
        xSemaphoreTake(i2sMutex, portMAX_DELAY);
        if (outputReady) {
            frames = std::min(frames, sizeof(buf) / airplay::BYTES_PER_FRAME);
            int g = gain;
            for (size_t i = 0; i < frames * 2; i++) buf[i] = (int32_t)samples[i] * g / 256;
            done = i2s.write(reinterpret_cast<uint8_t*>(buf), frames * airplay::BYTES_PER_FRAME) / airplay::BYTES_PER_FRAME;
            written_ += done;
        }
        xSemaphoreGive(i2sMutex);
        return done;
    }
    // Оценка уже проигранных кадров по времени, нужна для синхронизации
    void report(airplay::Receiver& r) {
        const int64_t now = airplay::SocketRunner::now_us();
        if (!last_) last_ = now;
        clock_ += double(now - last_) * airplay::SAMPLE_RATE / 1e6;
        last_ = now;
        const uint32_t elapsed = uint32_t(clock_);
        clock_ -= elapsed;
        const uint32_t played = std::min(elapsed, written_ - played_);
        if (played) {
            played_ += played;
            r.notify_played(played, now);
        }
    }

  private:
    uint32_t written_ = 0, played_ = 0;
    int64_t last_ = 0;
    double clock_ = 0;
};

class Events : public airplay::Listener {
    void on_session_state(airplay::SessionState s) override {
        wanted = s != airplay::SessionState::NONE;
        playingNow = s == airplay::SessionState::PLAYING;
    }
    void on_volume(float v) override { senderVolume = int(v * 100 + 0.5f); }
    void on_metadata(const airplay::Metadata& m) override {
        xSemaphoreTake(metaMutex, portMAX_DELAY);
        strlcpy(metaTitle, m.title, sizeof(metaTitle));
        strlcpy(metaArtist, m.artist, sizeof(metaArtist));
        xSemaphoreGive(metaMutex);
    }
};

static Output output;
static Events events;
static airplay::MbedtlsCrypto crypto;
static airplay::SocketRunner runner;
static airplay::Receiver* receiver = nullptr;

static void task(void*) {
    while (!runner.begin(*receiver)) delay(1000);
    for (;;) {
        runner.run_once(100);
        output.report(*receiver);
        delay(1);
    }
}

void airplayBegin() {
    static airplay::ReceiverConfig config;
    config.name = AIRPLAY_NAME;
    config.model = "ESP32-S3";
    WiFi.macAddress(config.mac);
    config.buffer_ms = psramFound() ? 2500 : 500;
    config.allocate = [](size_t n) { return heap_caps_malloc_prefer(n, 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_8BIT); };
    config.deallocate = heap_caps_free;
    config.metadata = true;
    static airplay::Receiver instance(config, crypto, runner, output, &events);
    receiver = &instance;
    if (!crypto.init() || !receiver->begin()) {
        Serial.println("AirPlay: ошибка инициализации");
        receiver = nullptr;
        return;
    }
    char name[96];
    receiver->service_instance_name(name, sizeof(name));
    size_t count = 0;
    const airplay::TxtRecord* records = receiver->txt_records(&count);
    mdns_txt_item_t txt[20];
    count = std::min<size_t>(count, 20);
    for (size_t i = 0; i < count; i++) txt[i] = mdns_txt_item_t{records[i].key, records[i].value};
    mdns_service_add(name, "_raop", "_tcp", airplay::Receiver::DEFAULT_PORT, txt, count);
    xTaskCreatePinnedToCore(task, "airplay", 8192, nullptr, 10, nullptr, 0);
}

bool airplayWanted() { return wanted; }

void airplayOutput(bool enable) {
    xSemaphoreTake(i2sMutex, portMAX_DELAY);
    if (enable && !outputReady) {
        i2s.setPins(I2S_BCLK, I2S_LRC, I2S_DOUT);
        i2s.setTimeout(0);
        outputReady = i2s.begin(I2S_MODE_STD, airplay::SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    } else if (!enable && outputReady) {
        outputReady = false;
        i2s.end();
    }
    xSemaphoreGive(i2sMutex);
}

void airplayDisconnect() {
    if (receiver) receiver->request_disconnect();
    wanted = false;
}

void airplayVolume(int p) { gain = p * p * 256 / 10000; }
int airplayTakeVolume() { return senderVolume.exchange(-1); }

void airplayInfo(String& title, String& subtitle, bool& playing) {
    xSemaphoreTake(metaMutex, portMAX_DELAY);
    if (metaTitle[0]) {
        title = metaTitle;
        subtitle = metaArtist;
    }
    xSemaphoreGive(metaMutex);
    playing = playingNow;
}
