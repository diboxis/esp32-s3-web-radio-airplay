// AirPlay 1 (RAOP) на базе mvoss96/airplay-cpp (MIT).
#include <WiFi.h>
#include <airplay.h>
#include <driver/i2s_std.h>
#include <mdns.h>
#include <algorithm>
#include <atomic>
#include <math.h>
#include "airplay_sink.h"
#include "config.h"
#include "settings.h"

// I2S напрямую через ESP-IDF: I2SClass::write() при неблокирующей записи не учитывает
// частично записанные байты, из-за чего звук повторялся кусками (треск).
static i2s_chan_handle_t tx = nullptr;
static SemaphoreHandle_t i2sMutex = xSemaphoreCreateMutex();
static SemaphoreHandle_t metaMutex = xSemaphoreCreateMutex();
static bool outputReady = false;
static std::atomic<int> gain{128};  // 0..256
static std::atomic<int> senderVolume{-1};
static std::atomic<bool> wanted{false}, playingNow{false};
static char metaTitle[128], metaArtist[128];

// Полочный фильтр (RBJ cookbook) для тембра НЧ/ВЧ
struct Shelf {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] = {0, 0}, z2[2] = {0, 0};
    void set(float freq, float db, bool high) {
        const float A = powf(10, db / 40), w = 2 * PI * freq / airplay::SAMPLE_RATE;
        const float cs = cosf(w), k = 2 * sqrtf(A) * sinf(w) * 0.7071f, s = high ? -1 : 1;
        const float a0 = (A + 1) + s * (A - 1) * cs + k;
        b0 = A * ((A + 1) - s * (A - 1) * cs + k) / a0;
        b1 = s * 2 * A * ((A - 1) - s * (A + 1) * cs) / a0;
        b2 = A * ((A + 1) - s * (A - 1) * cs - k) / a0;
        a1 = -s * 2 * ((A - 1) + s * (A + 1) * cs) / a0;
        a2 = ((A + 1) + s * (A - 1) * cs - k) / a0;
    }
    float run(float x, int ch) {
        float y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch];
        z2[ch] = b2 * x - a2 * y;
        return y;
    }
};
static Shelf low, high;
static float headroom = 1;  // запас, чтобы подъём тембра не давал перегрузку

class Output : public airplay::AudioSink {
  public:
    size_t write(const int16_t* samples, size_t frames) override {
        size_t accepted = 0;
        xSemaphoreTake(i2sMutex, portMAX_DELAY);
        if (outputReady && drain()) {
            // обработанный блок целиком уходит в буфер, чтобы фильтр не считал одно и то же дважды
            accepted = std::min(frames, sizeof(buf_) / airplay::BYTES_PER_FRAME);
            const float g = gain / 256.0f * headroom;
            for (size_t i = 0; i < accepted * 2; i++) {
                float v = high.run(low.run(samples[i] * g, i & 1), i & 1);
                buf_[i] = (int16_t)std::max(-32768.0f, std::min(32767.0f, v));
            }
            len_ = accepted * airplay::BYTES_PER_FRAME;
            pos_ = 0;
            written_ += accepted;
            drain();
        }
        xSemaphoreGive(i2sMutex);
        return accepted;
    }
    void flush() {
        xSemaphoreTake(i2sMutex, portMAX_DELAY);
        if (outputReady) drain();
        xSemaphoreGive(i2sMutex);
    }
    void discard() { len_ = pos_ = 0; }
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
    bool drain() {
        if (pos_ < len_) {
            size_t sent = 0;
            i2s_channel_write(tx, (uint8_t*)buf_ + pos_, len_ - pos_, &sent, 0);
            pos_ += sent;  // частичная запись возвращает тайм-аут, но байты уже в DMA
        }
        return pos_ >= len_;
    }
    int16_t buf_[airplay::FRAMES_PER_PACKET * 4];
    size_t len_ = 0, pos_ = 0;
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
        output.flush();
        runner.run_once(5);
        output.flush();
        output.report(*receiver);
        delay(1);
    }
}

void airplayBegin() {
    static airplay::ReceiverConfig config;
    config.name = AIRPLAY_NAME;
    config.model = "ESP32-S3";
    WiFi.macAddress(config.mac);
    config.buffer_ms = psramFound() ? cfg().apMs : 500;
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
        i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
        chan.dma_desc_num = cfg().dmaMs / 10;  // по 10 мс на дескриптор
        chan.dma_frame_num = 441;
        chan.auto_clear = true;
        i2s_std_config_t std = {};
        std.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(airplay::SAMPLE_RATE);
        std.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
        std.gpio_cfg.mclk = I2S_GPIO_UNUSED;
        std.gpio_cfg.bclk = (gpio_num_t)cfg().bclk;
        std.gpio_cfg.ws = (gpio_num_t)cfg().lrc;
        std.gpio_cfg.dout = (gpio_num_t)cfg().dout;
        std.gpio_cfg.din = I2S_GPIO_UNUSED;
        if (i2s_new_channel(&chan, &tx, nullptr) == ESP_OK) {
            outputReady = i2s_channel_init_std_mode(tx, &std) == ESP_OK && i2s_channel_enable(tx) == ESP_OK;
            if (!outputReady) i2s_del_channel(tx);
        }
    } else if (!enable && outputReady) {
        outputReady = false;
        i2s_channel_disable(tx);
        i2s_del_channel(tx);
        output.discard();
    }
    xSemaphoreGive(i2sMutex);
}

void airplayTone(int bassDb, int trebleDb) {
    xSemaphoreTake(i2sMutex, portMAX_DELAY);
    low.set(500, bassDb, false);
    high.set(6000, trebleDb, true);
    headroom = powf(10, -std::max({0, bassDb, trebleDb}) / 20.0f);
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
