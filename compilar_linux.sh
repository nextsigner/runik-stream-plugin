#!/bin/sh
# Compila el plugin para Runik Linux y lo deja en lib/linux-x86_64/librunikstream.so
# Se corre DENTRO de Alpine 3.24 (Qt 6.11.1): usa musl, así que no sirve para Ubuntu ni otras distribuciones con glibc.
#   apk add build-base qt6-qtdeclarative-dev qt6-qtmultimedia-dev qt6-qtspeech-dev ffmpeg-dev alsa-lib-dev wayland-dev
set -e
cd "$(dirname "$0")"
AQUI=$(pwd)
rm -rf build/linux
mkdir -p build/linux lib/linux-x86_64
( cd build/linux && qmake6 "$AQUI/runik-stream-plugin.pro" CONFIG+=release && make -j"$(nproc)" )
cp -L build/linux/librunikstream.so lib/linux-x86_64/librunikstream.so
strip --strip-unneeded lib/linux-x86_64/librunikstream.so
ls -la lib/linux-x86_64
