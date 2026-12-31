#ifndef STREAM_AUDIO_H
#define STREAM_AUDIO_H

#include "mezcla.h"

#include <QtGlobal>

#ifdef Q_OS_ANDROID
#include <QJniObject>
#include <media/NdkMediaCodec.h>
#else
struct AVCodecContext;
struct AVFrame;
struct AVPacket;
struct _snd_pcm;
#endif

class Motor;

// Una entrada de audio de Android (AudioRecord)
class Entrada
{
public:
    ~Entrada() { cerrar(); }
    bool abrir(bool microfono);   // falso: el sonido del celular
    void cerrar();
#ifdef Q_OS_ANDROID
    bool abierta() const { return m_grabador.isValid(); }
#else
    bool abierta() const { return m_grabador; }
#endif
    void leer(Fuente *f);

private:
#ifdef Q_OS_ANDROID
    QJniObject m_grabador, m_memoria;
    int m_canales = 1;
#else
    _snd_pcm *m_grabador = nullptr;
#endif
};

// Codificador AAC
class Codificador
{
public:
    ~Codificador();
    bool preparar();
    void poner(const int16_t *d, size_t bytes, int64_t us);
    void sacar(Motor *m);

private:
#ifdef Q_OS_ANDROID
    AMediaCodec *m_codec = nullptr;
#else
    AVCodecContext *m_codec = nullptr;
    AVFrame *m_bloque = nullptr;
    AVPacket *m_paquete = nullptr;
    bool m_hayInicio = false;
#endif
};

#endif // STREAM_AUDIO_H
