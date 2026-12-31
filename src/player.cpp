#include <Audio.h>
#include <Preferences.h>
#include <WiFi.h>
#include "airplay_sink.h"
#include "config.h"
#include "ir.h"
#include "player.h"
#include "settings.h"
#include "stations.h"
#include "storage.h"

static Audio* audio = nullptr;
static Preferences prefs;
static Source source = Source::RADIO;
static String title, subtitle, errorText;
static int volume = DEFAULT_VOLUME, stationIndex = 0, trackIndex = -1;
static int repeatMode = 1;  // 0 нет, 1 всё, 2 один
static bool shuffle = false, paused = false, active = false;
static volatile bool eofFlag = false;
static std::vector<String> playlist;
static String notice;
static uint32_t restartAt = 0;
static int mutedVolume = 0;
static bool autoplayPending = false;

static void applyTone() {
    if (audio) audio->setTone(cfg().bass, 0, cfg().treble);
    airplayTone(cfg().bass, cfg().treble);
}

static void onAudio(Audio::msg_t m) {
    if (!m.msg) return;
    if (m.e == Audio::evt_eof) eofFlag = true;
    Lock l;
    if (m.e == Audio::evt_streamtitle && *m.msg) subtitle = m.msg;
    if (m.e == Audio::evt_name && *m.msg && source == Source::RADIO) title = m.msg;
}

static void createAudio() {
    audio = new Audio(I2S_NUM_0);
    audio->setAudioTaskCore(cfg().core);
    audio->setPinout(cfg().bclk, cfg().lrc, cfg().dout);
    audio->setVolumeSteps(100);
    audio->setVolume(volume);
    applyTone();
}

static void setMeta(const String& t, const String& s) {
    Lock l;
    title = t;
    subtitle = s;
    errorText = "";
}

static void stopAirplayIfNeeded() {
    if (source != Source::AIRPLAY) return;
    airplayDisconnect();
    playerAirplayActive(false);
}

static void playStation(int i) {
    Station st;
    {
        Lock l;
        if (stations.empty()) return;
        stationIndex = (i + (int)stations.size()) % (int)stations.size();
        st = stations[stationIndex];
    }
    prefs.putInt("station", stationIndex);
    prefs.putString("url", st.url);
    stopAirplayIfNeeded();
    source = Source::RADIO;
    audio->stopSong();
    setMeta(st.name, "");
    eofFlag = false;
    paused = false;
    active = audio->connecttohost(st.url.c_str());
    if (!active) errorText = "Станция не отвечает";
}

static void playFile(const String& path) {
    stopAirplayIfNeeded();
    source = Source::SD_CARD;
    audio->stopSong();
    String dir = path.substring(0, path.lastIndexOf('/'));
    setMeta(path.substring(path.lastIndexOf('/') + 1), dir.length() ? dir : "/");
    eofFlag = false;
    paused = false;
    active = sdReady && audio->connecttoFS(SD, path.c_str());
    if (!active) errorText = "Не удалось открыть файл";
}

static void startTrack(const String& path) {
    playlist = audioInFolder(path.substring(0, max(1, (int)path.lastIndexOf('/'))));
    trackIndex = -1;
    for (size_t i = 0; i < playlist.size(); i++)
        if (playlist[i] == path) trackIndex = i;
    playFile(path);
}

static void step(int dir, bool automatic) {
    if (source == Source::RADIO) {
        playStation(stationIndex + dir);
        return;
    }
    if (source != Source::SD_CARD || playlist.empty()) return;
    int n = playlist.size();
    int next = trackIndex + dir;
    if (automatic && repeatMode == 2) next = trackIndex;
    else if (shuffle && n > 1) {
        do next = random(n);
        while (next == trackIndex);
    } else if (automatic && repeatMode == 0 && next >= n) {
        active = false;
        return;
    }
    trackIndex = (next + n) % n;
    playFile(playlist[trackIndex]);
}

void playerAirplayActive(bool on) {
    if (on && source != Source::AIRPLAY) {
        audio->stopSong();
        delete audio;  // освобождает I2S и буферы
        audio = nullptr;
        source = Source::AIRPLAY;
        active = true;
        paused = false;
        setMeta("AirPlay", "");
        airplayOutput(true);
    } else if (!on && source == Source::AIRPLAY) {
        airplayOutput(false);
        createAudio();
        source = Source::RADIO;
        active = false;
        Lock l;
        title = stations.empty() ? "" : stations[stationIndex % stations.size()].name;
        subtitle = "";
    }
}

static void setVolumeValue(int v) {
    volume = constrain(v, 0, 100);
    if (audio) audio->setVolume(volume);
    airplayVolume(volume);
    prefs.putInt("vol", volume);
}

void playerBegin() {
    prefs.begin("player");
    volume = prefs.getInt("vol", DEFAULT_VOLUME);
    stationIndex = prefs.getInt("station", 0);
    repeatMode = prefs.getInt("repeat", 1);
    shuffle = prefs.getBool("shuffle", false);
    Audio::audio_info_callback = onAudio;
    createAudio();
    airplayVolume(volume);
    irBegin(cfg().ir);
    autoplayPending = cfg().autoplay && WiFi.status() == WL_CONNECTED;
    Lock l;
    // список мог измениться: ищем последнюю станцию по адресу
    String url = prefs.getString("url", "");
    for (size_t i = 0; i < stations.size(); i++)
        if (stations[i].url == url) stationIndex = i;
    if (!stations.empty()) title = stations[stationIndex % stations.size()].name;
}

void playerCommand(const Command& c) {
    String cmd = c.name;
    if (cmd == "radio") {
        playStation(c.value);
    } else if (cmd == "file") {
        startTrack(c.arg);
    } else if (cmd == "next") {
        step(1, false);
    } else if (cmd == "prev") {
        step(-1, false);
    } else if (cmd == "toggle") {
        if (source == Source::AIRPLAY) return;
        if (active) {
            if (audio->pauseResume()) paused = !paused;
        } else if (source == Source::SD_CARD && trackIndex >= 0 && trackIndex < (int)playlist.size()) {
            playFile(playlist[trackIndex]);
        } else {
            playStation(stationIndex);
        }
    } else if (cmd == "stop") {
        if (source == Source::AIRPLAY) {
            airplayDisconnect();
            playerAirplayActive(false);
        } else {
            audio->stopSong();
            active = paused = false;
        }
    } else if (cmd == "vol") {
        setVolumeValue(c.value);
    } else if (cmd == "tone") {  // arg: "bass" или "treble"
        if (!strcmp(c.arg, "bass") || !strcmp(c.arg, "treble")) cfgStore(c.arg, c.value);
        applyTone();
    } else if (cmd == "auto") {
        cfgStore("auto", c.value);
    } else if (cmd == "cfg") {
        notice = cfgApply(c.arg);
        if (!notice.length()) {
            notice = "Сохранено, перезагрузка...";
            restartAt = millis() + 1500;
        }
    } else if (cmd == "cfgreset") {
        cfgReset();
        notice = "Настройки сброшены, перезагрузка...";
        restartAt = millis() + 1500;
    } else if (cmd == "irlearn") {
        irLearn(c.arg);
    } else if (cmd == "irclear") {
        irClear(c.arg);
    } else if (cmd == "seek") {
        if (source == Source::SD_CARD && active) audio->setAudioPlayTime(c.value);
    } else if (cmd == "repeat") {
        repeatMode = (repeatMode + 1) % 3;
        prefs.putInt("repeat", repeatMode);
    } else if (cmd == "shuffle") {
        shuffle = !shuffle;
        prefs.putBool("shuffle", shuffle);
    } else if (cmd == "release") {  // перед удалением/переименованием файлов
        if (source == Source::SD_CARD) {
            audio->stopSong();
            active = paused = false;
            playlist.clear();
            trackIndex = -1;
        }
    }
}

static void irAction(const String& a) {
    Command c = {};
    if (a == "volup" || a == "voldown") {
        setVolumeValue(volume + (a == "volup" ? 4 : -4));
        return;
    }
    if (a == "mute") {
        if (volume) {
            mutedVolume = volume;
            setVolumeValue(0);
        } else setVolumeValue(mutedVolume ? mutedVolume : DEFAULT_VOLUME);
        return;
    }
    if (a.startsWith("bass") || a.startsWith("treb")) {
        bool bass = a.startsWith("bass");
        cfgStore(bass ? "bass" : "treble", (bass ? cfg().bass : cfg().treble) + (a.endsWith("up") ? 2 : -2));
        applyTone();
        return;
    }
    if (a.startsWith("st") && a.length() == 3) {
        int i = a.substring(2).toInt() - 1;
        if (i < (int)stations.size()) playStation(i);
        return;
    }
    strlcpy(c.name, a.c_str(), sizeof(c.name));  // toggle, stop, prev, next
    playerCommand(c);
}

void playerLoop() {
    if (restartAt && millis() > restartAt) ESP.restart();
    if (autoplayPending) {
        autoplayPending = false;
        playStation(stationIndex);
    }
    if (const char* a = irPoll()) irAction(a);
    int apVolume = airplayTakeVolume();
    if (apVolume >= 0) setVolumeValue(apVolume);
    if (!audio) {
        vTaskDelay(5);
        return;
    }
    audio->loop();
    if (eofFlag) {
        eofFlag = false;
        if (source == Source::SD_CARD && active) step(1, true);
    }
    vTaskDelay(1);
}

void playerStatus(JsonDocument& d) {
    Lock l;
    static const char* NAMES[] = {"radio", "sd", "airplay"};
    d["type"] = "status";
    d["source"] = NAMES[(int)source];
    String t = title, s = subtitle;
    bool playing = active && !paused;
    if (source == Source::AIRPLAY) airplayInfo(t, s, playing);
    d["title"] = t;
    d["subtitle"] = s;
    d["error"] = errorText;
    d["playing"] = playing;
    d["volume"] = volume;
    d["station"] = stationIndex;
    d["track"] = (source == Source::SD_CARD && trackIndex >= 0 && trackIndex < (int)playlist.size()) ? playlist[trackIndex] : "";
    d["repeat"] = repeatMode;
    d["shuffle"] = shuffle;
    d["time"] = (audio && source == Source::SD_CARD && active) ? audio->getAudioCurrentTime() : 0;
    d["duration"] = (audio && source == Source::SD_CARD && active) ? audio->getAudioFileDuration() : 0;
    d["sd"] = sdReady;
    d["sdTotal"] = sdTotal;
    d["sdUsed"] = sdUsed;
    d["ver"] = FW_VERSION;
    d["buf"] = audio ? audio->inBufferFilled() / 1024 : 0;
    d["msg"] = notice;
    cfgToJson(d["cfg"].to<JsonObject>());
    irToJson(d);
}
