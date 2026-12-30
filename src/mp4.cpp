#include "mp4.h"
#include "avcc.h"

#include <cstdio>
#include <fcntl.h>
#include <unistd.h>

Mp4::~Mp4()
{
    if (m_muxer)
        AMediaMuxer_delete(m_muxer);
    if (m_fd >= 0) {              // no se llegó a cerrar bien
        ::close(m_fd);
        ::unlink(m_parcial.c_str());
    }
}

std::string Mp4::abrir(const std::string &archivo)
{
    m_archivo = archivo;
    m_parcial = archivo + ".parcial";
    ::unlink(m_parcial.c_str());
    m_fd = ::open(m_parcial.c_str(), O_CREAT | O_TRUNC | O_RDWR, 0660);
    if (m_fd < 0)
        return "No se pudo crear el video en Descargas. Runik necesita el permiso para usar los archivos";
    m_muxer = AMediaMuxer_new(m_fd, AMEDIAMUXER_OUTPUT_FORMAT_MPEG_4);
    return m_muxer ? "" : "Este equipo no puede guardar videos .mp4";
}

std::string Mp4::empezar(const Bytes &video, const Bytes &audio, int ancho, int alto, int cuadros, int muestras, int kbpsAudio)
{
    Bytes sps, pps;
    if (!Avcc::separarInicio(video, &sps, &pps) || audio.size() < 4)
        return "El codificador dio datos que no se entienden";

    AMediaFormat *v = AMediaFormat_new();
    AMediaFormat_setString(v, "mime", "video/avc");
    AMediaFormat_setInt32(v, "width", ancho);
    AMediaFormat_setInt32(v, "height", alto);
    AMediaFormat_setInt32(v, "frame-rate", cuadros);
    AMediaFormat_setBuffer(v, "csd-0", sps.data(), sps.size());
    AMediaFormat_setBuffer(v, "csd-1", pps.data(), pps.size());
    m_pista[1] = AMediaMuxer_addTrack(m_muxer, v);
    AMediaFormat_delete(v);

    AMediaFormat *a = AMediaFormat_new();
    AMediaFormat_setString(a, "mime", "audio/mp4a-latm");
    AMediaFormat_setInt32(a, "aac-profile", 2);
    AMediaFormat_setInt32(a, "sample-rate", muestras);
    AMediaFormat_setInt32(a, "channel-count", 2);
    AMediaFormat_setInt32(a, "bitrate", kbpsAudio * 1000);
    AMediaFormat_setBuffer(a, "csd-0", audio.data() + 2, audio.size() - 2);   // sin los 2 bytes de RTMP
    m_pista[0] = AMediaMuxer_addTrack(m_muxer, a);
    AMediaFormat_delete(a);

    if (m_pista[0] < 0 || m_pista[1] < 0 || AMediaMuxer_start(m_muxer) != AMEDIA_OK)
        return "Este equipo no puede guardar videos .mp4";
    m_empezado = true;
    return "";
}

bool Mp4::guardar(bool video, bool completo, int64_t ms, const Bytes &datos)
{
    if (video)
        Avcc::aUnidades(datos, &m_datos);
    else
        m_datos.assign(datos.begin() + (datos.size() < 2 ? 0 : 2), datos.end());
    if (m_datos.empty())
        return true;
    // El tiempo de cada pista siempre tiene que crecer
    int64_t us = ms * 1000;
    int64_t &ultimo = m_ultimo[video ? 1 : 0];
    if (us <= ultimo)
        us = ultimo + 1;
    ultimo = us;
    AMediaCodecBufferInfo info;
    info.offset = 0;
    info.size = int32_t(m_datos.size());
    info.presentationTimeUs = us;
    info.flags = video && completo ? 1 : 0;      // BUFFER_FLAG_KEY_FRAME
    return AMediaMuxer_writeSampleData(m_muxer, size_t(m_pista[video ? 1 : 0]), m_datos.data(), &info) == AMEDIA_OK;
}

std::string Mp4::cerrar()
{
    const bool bien = m_empezado && AMediaMuxer_stop(m_muxer) == AMEDIA_OK;
    AMediaMuxer_delete(m_muxer);
    m_muxer = nullptr;
    ::close(m_fd);
    m_fd = -1;
    if (!bien || ::rename(m_parcial.c_str(), m_archivo.c_str()) != 0) {
        ::unlink(m_parcial.c_str());
        return "No se pudo terminar de guardar el video";
    }
    return "";
}
