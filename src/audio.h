#ifndef STREAM_AUDIO_H
#define STREAM_AUDIO_H

#include "mezcla.h"

#include <QJniObject>
#include <media/NdkMediaCodec.h>

class Motor;

// Una entrada de audio de Android (AudioRecord)
class Entrada
{
public:
    ~Entrada() { cerrar(); }
    bool abrir(bool microfono);   // falso: el sonido del celular
    void cerrar();
    bool abierta() const { return m_grabador.isValid(); }
    void leer(Fuente *f);

private:
    QJniObject m_grabador, m_memoria;
    int m_canales = 1;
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
    AMediaCodec *m_codec = nullptr;
};

#endif // STREAM_AUDIO_H
