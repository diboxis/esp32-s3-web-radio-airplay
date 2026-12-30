# Сжимает web/index.html в GZIP и встраивает в прошивку.
import gzip, os
Import("env")
root = env["PROJECT_DIR"]
with open(os.path.join(root, "web", "index.html"), "rb") as f:
    data = gzip.compress(f.read(), 9, mtime=0)
out = "#pragma once\n#include <Arduino.h>\nstatic const uint8_t INDEX_GZ[] PROGMEM = {%s};\n" % ",".join(map(str, data))
with open(os.path.join(root, "include", "web_assets.h"), "w") as f:
    f.write(out)
