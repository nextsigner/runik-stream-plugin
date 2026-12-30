# Plugin para transmitir la pantalla en vivo desde Runik (se carga en tiempo de ejecución).
# Compilar con el mismo Qt que Runik (6.11.1). Ver README.md
TEMPLATE = lib
CONFIG += plugin c++17 hide_symbols release
CONFIG -= debug debug_and_release
QT = core gui network qml quick multimedia texttospeech
TARGET = runikstream

!android: error("runik-stream-plugin solo se compila para Android: usar compilar.sh")

HEADERS += src/audio.h src/avcc.h src/cola.h src/flv.h src/fuente.h src/grabacion.h src/mezcla.h src/motor.h src/mp4.h src/plugin.h src/rtmp.h \
    src/transmision.h src/video.h src/voz.h
SOURCES += src/audio.cpp src/fuente.cpp src/grabacion.cpp src/motor.cpp src/mp4.cpp src/plugin.cpp src/transmision.cpp src/video.cpp \
    src/voz.cpp
OTHER_FILES += plugin.json README.md compilar.sh main.qml

LIBS += -lmediandk -landroid -lEGL -lGLESv3

# Páginas de 16k (Android 15/16), igual que Runik
QMAKE_LFLAGS += -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384
