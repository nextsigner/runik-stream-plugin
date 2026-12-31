#include "mp4.h"

extern "C" {
#include <libavformat/avformat.h>
}

#include <cstdio>
#include <cstring>
#include <unistd.h>

Mp4::~Mp4()
{
    if (!m_muxer)
        return;
    if (m_muxer->pb)
        avio_closep(&m_muxer->pb);
    avformat_free_context(m_muxer);
    ::unlink(m_parcial.c_str());      // no se llegó a cerrar bien
}

std::string Mp4::abrir(const std::string &archivo)
{
    m_archivo = archivo;
    m_parcial = archivo + ".parcial";
    if (avformat_alloc_output_context2(&m_muxer, nullptr, "mp4", m_parcial.c_str()) < 0 || !m_muxer)
        return "Este equipo no puede guardar videos .mp4";
    if (avio_open(&m_muxer->pb, m_parcial.c_str(), AVIO_FLAG_WRITE) < 0)
        return "No se pudo crear el video en Descargas";
    return "";
}

static bool inicio(AVCodecParameters *p, const uint8_t *d, size_t n)
{
    p->extradata = static_cast<uint8_t *>(av_mallocz(n + AV_INPUT_BUFFER_PADDING_SIZE));
    if (!p->extradata)
        return false;
    std::memcpy(p->extradata, d, n);
    p->extradata_size = int(n);
    return true;
}

std::string Mp4::empezar(const Bytes &video, const Bytes &audio, int ancho, int alto, int cuadros, int muestras, int kbpsAudio)
{
    if (video.size() < 13 || audio.size() < 4)
        return "El codificador dio datos que no se entienden";
    AVStream *a = avformat_new_stream(m_muxer, nullptr), *v = avformat_new_stream(m_muxer, nullptr);
    if (!a || !v)
        return "Este equipo no puede guardar videos .mp4";
    v->codecpar->codec_type = AVMEDIA_TYPE_VIDEO;
    v->codecpar->codec_id = AV_CODEC_ID_H264;
    v->codecpar->format = 0;                          // AV_PIX_FMT_YUV420P
    v->codecpar->width = ancho;
    v->codecpar->height = alto;
    v->avg_frame_rate = {cuadros, 1};
    v->time_base = {1, 90000};
    a->codecpar->codec_type = AVMEDIA_TYPE_AUDIO;
    a->codecpar->codec_id = AV_CODEC_ID_AAC;
    a->codecpar->sample_rate = muestras;
    a->codecpar->bit_rate = kbpsAudio * 1000;
    a->codecpar->frame_size = 1024;
    av_channel_layout_default(&a->codecpar->ch_layout, 2);
    a->time_base = {1, muestras};
    // Sin los encabezados de RTMP: 5 bytes en el video y 2 en el audio
    if (!inicio(v->codecpar, video.data() + 5, video.size() - 5) || !inicio(a->codecpar, audio.data() + 2, audio.size() - 2)
        || avformat_write_header(m_muxer, nullptr) < 0)
        return "Este equipo no puede guardar videos .mp4";
    m_empezado = true;
    return "";
}

bool Mp4::guardar(bool video, bool completo, int64_t ms, const Bytes &datos)
{
    const size_t saltear = video ? 5 : 2;
    if (datos.size() <= saltear)
        return true;
    // El tiempo de cada pista siempre tiene que crecer
    int64_t us = ms * 1000;
    int64_t &ultimo = m_ultimo[video ? 1 : 0];
    if (us <= ultimo)
        us = ultimo + 1000;
    ultimo = us;
    AVPacket *p = av_packet_alloc();
    if (!p || av_new_packet(p, int(datos.size() - saltear)) < 0) {
        av_packet_free(&p);
        return false;
    }
    std::memcpy(p->data, datos.data() + saltear, datos.size() - saltear);
    p->stream_index = video ? 1 : 0;
    p->pts = p->dts = av_rescale_q(us, AVRational{1, 1000000}, m_muxer->streams[p->stream_index]->time_base);
    if (!video || completo)
        p->flags |= AV_PKT_FLAG_KEY;
    const int r = av_interleaved_write_frame(m_muxer, p);
    av_packet_free(&p);
    return r >= 0;
}

std::string Mp4::cerrar()
{
    bool bien = m_empezado && av_write_trailer(m_muxer) >= 0;
    bien = avio_closep(&m_muxer->pb) >= 0 && bien;
    avformat_free_context(m_muxer);
    m_muxer = nullptr;
    if (!bien || ::rename(m_parcial.c_str(), m_archivo.c_str()) != 0) {
        ::unlink(m_parcial.c_str());
        return "No se pudo terminar de guardar el video";
    }
    return "";
}
