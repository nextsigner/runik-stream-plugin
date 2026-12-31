# Plugin para transmitir la pantalla en vivo desde Runik (se carga en tiempo de ejecución).
# Compilar con el mismo Qt que Runik (6.11.1). Ver README.md
TEMPLATE = lib
CONFIG += plugin c++17 hide_symbols release
CONFIG -= debug debug_and_release
QT = core gui network qml quick multimedia texttospeech
TARGET = runikstream

HEADERS += src/audio.h src/captura.h src/avcc.h src/cola.h src/flv.h src/fuente.h src/grabacion.h src/mezcla.h src/motor.h src/mp4.h src/plugin.h src/rtmp.h \
    src/transmision.h src/video.h src/voz.h
SOURCES += src/audio.cpp src/grabacion.cpp src/motor.cpp src/plugin.cpp src/transmision.cpp \
    src/voz.cpp
OTHER_FILES += plugin.json README.md compilar.sh main.qml

android {
    SOURCES += src/fuente.cpp src/mp4.cpp src/video.cpp
    LIBS += -lmediandk -landroid -lEGL -lGLESv3
} else {
    # Runik Linux: pantalla por Wayland (wlr-screencopy) y el FFmpeg que ya usa Qt Multimedia
    HEADERS += src/pantalla_linux.h linux/wlr-screencopy-client.h
    SOURCES += src/captura_linux.cpp src/fuente_linux.cpp src/mp4_linux.cpp src/video_linux.cpp linux/wlr-screencopy.c
    INCLUDEPATH += linux
    LIBS += -lavformat -lavcodec -lswscale -lavutil -lasound -lwayland-client
}

# Páginas de 16k (Android 15/16), igual que Runik
android: QMAKE_LFLAGS += -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384
