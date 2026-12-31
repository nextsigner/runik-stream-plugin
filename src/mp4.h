#ifndef STREAM_MP4_H
#define STREAM_MP4_H

#include "rtmp.h"

#include <sys/types.h>
#ifdef __ANDROID__
#include <media/NdkMediaMuxer.h>
#else
struct AVFormatContext;
#endif

#include <string>

// Archivo .mp4. Recibe las mismas piezas que se mandan por RTMP (ver flv.h) y las guarda con AMediaMuxer.
// Mientras graba lleva ".parcial" al final del nombre: si se corta, no queda un .mp4 roto.
class Mp4
{
public:
    ~Mp4();
    // Todas devuelven el error, o vacío
    std::string abrir(const std::string &archivo);
    std::string empezar(const Bytes &video, const Bytes &audio, int ancho, int alto, int cuadros, int muestras, int kbpsAudio);
    std::string cerrar();
    bool guardar(bool video, bool completo, int64_t ms, const Bytes &datos);

private:
    std::string m_archivo, m_parcial;
#ifdef __ANDROID__
    AMediaMuxer *m_muxer = nullptr;
#else
    AVFormatContext *m_muxer = nullptr;
#endif
    int m_fd = -1;
    ssize_t m_pista[2] = {-1, -1};      // audio, video
    int64_t m_ultimo[2] = {-1, -1};
    bool m_empezado = false;
    Bytes m_datos;
};

#endif // STREAM_MP4_H
