# Делает буферы ESP32-audioI2S 4.0.1 настраиваемыми и добавляет повторную буферизацию.
import glob, os
Import("env")

dirs = [os.path.join(env["PROJECT_LIBDEPS_DIR"], env["PIOENV"])]
dirs += env.GetProjectOption("lib_extra_dirs", [])
found = [p for d in dirs for p in glob.glob(os.path.join(d, "*", "src", "Audio.cpp"))]
# при пересборке Arduino-библиотек скрипт может запускаться до установки зависимостей
path = found[0] if found else os.devnull
with open(path, encoding="utf-8") as f:
    src = f.read()

PATCHES = [
    ("AudioBuffer::AudioBuffer() : AudioBuffer(DEFAULT_MAIN_BUFFER_SIZE, DEFAULT_RESERVE_BUFFER_SIZE) {}",
     "extern size_t g_audioInBuf, g_audioPrebuf;\n"
     "AudioBuffer::AudioBuffer() : AudioBuffer(g_audioInBuf, DEFAULT_RESERVE_BUFFER_SIZE) {}"),
    ("    if (((InBuff.bufferFilled() > m_pwst.maxFrameSize) || (m_f_allDataReceived)) && !m_f_stream) {",
     "    if (m_f_stream && !m_f_allDataReceived && InBuff.bufferFilled() < 2048) m_f_stream = false; // rebuffer\n"
     "    if (((InBuff.bufferFilled() > std::max<size_t>(m_pwst.maxFrameSize, g_audioPrebuf)) || (m_f_allDataReceived)) && !m_f_stream) {"),
]
if found and "g_audioPrebuf" not in src:
    for old, new in PATCHES:
        if src.count(old) != 1:
            raise SystemExit("patch_audio: не найдено место для патча: " + old)
        src = src.replace(old, new)
    with open(path, "w", encoding="utf-8") as f:
        f.write(src)
