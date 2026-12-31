#include "video.h"
#include "captura.h"
#include "flv.h"
#include "fuente.h"
#include "motor.h"
#include "pantalla_linux.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}
#include <wayland-client-protocol.h>

#include <chrono>
#include <cstring>
#include <thread>

Video::Video(Motor *motor) : m(motor) {}

Video::~Video()
{
    if (m->ajustes.puente)
        m->ajustes.puente->activar(false);
    sws_freeContext(m_escala);
    av_frame_free(&m_cuadro);
    av_packet_free(&m_paquete);
    avcodec_free_context(&m_codec);
}

QString Video::preparar()
{
    const AVCodec *c = avcodec_find_encoder_by_name("libx264");
    if (!c)
        c = avcodec_find_encoder(AV_CODEC_ID_H264);
    m_codec = c ? avcodec_alloc_context3(c) : nullptr;
    if (!m_codec)
        return QStringLiteral("Este equipo no puede codificar video H.264");
    m_codec->width = m->ajustes.ancho;
    m_codec->height = m->ajustes.alto;
    m_codec->pix_fmt = AV_PIX_FMT_YUV420P;
    m_codec->time_base = {1, 1000000};
    m_codec->framerate = {m->ajustes.cuadros, 1};
    m_codec->gop_size = m->ajustes.cuadros * 2;
    m_codec->max_b_frames = 0;
    m_codec->bit_rate = m_codec->rc_max_rate = int64_t(m->ajustes.kbps) * 1000;
    m_codec->rc_buffer_size = m->ajustes.kbps * 1000;
    av_opt_set(m_codec->priv_data, "preset", "superfast", 0);
    av_opt_set(m_codec->priv_data, "tune", "zerolatency", 0);
    av_opt_set(m_codec->priv_data, "forced-idr", "1", 0);
    if (avcodec_open2(m_codec, c, nullptr) < 0)
        return QStringLiteral("Este equipo no puede codificar el video con esa calidad. Probá con una menor");
    m_paquete = av_packet_alloc();
    m_cuadro = av_frame_alloc();
    m_cuadro->format = AV_PIX_FMT_YUV420P;
    m_cuadro->width = m_codec->width;
    m_cuadro->height = m_codec->height;
    if (av_frame_get_buffer(m_cuadro, 0) < 0)
        return QStringLiteral("No se pudo preparar la imagen");
    negro();

    if (m->ajustes.puente) {
        m->ajustes.puente->activar(true);
        return QString();
    }
    m_pantalla = std::make_unique<Pantalla>();
    return m_pantalla->abrir() ? QString() : Captura::error();
}

void Video::negro()
{
    av_frame_make_writable(m_cuadro);
    std::memset(m_cuadro->data[0], 16, size_t(m_cuadro->linesize[0]) * size_t(m_cuadro->height));
    for (int i = 1; i < 3; ++i)
        std::memset(m_cuadro->data[i], 128, size_t(m_cuadro->linesize[i]) * size_t(m_cuadro->height / 2));
}

// Pone la imagen entera en el medio del cuadro, sin deformarla
void Video::dibujar(const uint8_t *d, int formato, int w, int h, int renglon, bool alReves)
{
    if (!d || w < 2 || h < 2)
        return;
    const double e = std::min(double(m_cuadro->width) / w, double(m_cuadro->height) / h);
    const int sw = std::max(2, int(w * e + 0.5) & ~1), sh = std::max(2, int(h * e + 0.5) & ~1);
    const int x = ((m_cuadro->width - sw) / 2) & ~1, y = ((m_cuadro->height - sh) / 2) & ~1;
    m_escala = sws_getCachedContext(m_escala, w, h, AVPixelFormat(formato), sw, sh, AV_PIX_FMT_YUV420P,
                                    SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
    if (!m_escala)
        return;
    negro();
    const uint8_t *entra[4] = {alReves ? d + size_t(renglon) * size_t(h - 1) : d};
    const int pasoEntra[4] = {alReves ? -renglon : renglon};
    uint8_t *sale[4] = {m_cuadro->data[0] + y * m_cuadro->linesize[0] + x,
                        m_cuadro->data[1] + y / 2 * m_cuadro->linesize[1] + x / 2,
                        m_cuadro->data[2] + y / 2 * m_cuadro->linesize[2] + x / 2};
    sws_scale(m_escala, entra, pasoEntra, 0, h, sale, m_cuadro->linesize);
}

bool Video::cuadro(bool oculta)
{
    if (Puente *p = m->ajustes.puente.get()) {
        QMutexLocker l(&p->llave);
        if (p->nuevo) {
            p->nuevo = false;
            dibujar(p->imagen.data(), AV_PIX_FMT_RGB0, p->ancho, p->alto, p->ancho * 4, true);
        }
    } else {
        if (!m_pantalla->copiar())
            return false;
        if (oculta) {
            negro();
        } else if (m_pantalla->m_paso == 2) {      // si no, queda la imagen anterior
            int f = AV_PIX_FMT_NONE;
            switch (m_pantalla->formato) {
            case WL_SHM_FORMAT_XRGB8888: case WL_SHM_FORMAT_ARGB8888: f = AV_PIX_FMT_BGR0; break;
            case WL_SHM_FORMAT_XBGR8888: case WL_SHM_FORMAT_ABGR8888: f = AV_PIX_FMT_RGB0; break;
            case WL_SHM_FORMAT_BGR888: f = AV_PIX_FMT_RGB24; break;
            case WL_SHM_FORMAT_RGB888: f = AV_PIX_FMT_BGR24; break;
            case WL_SHM_FORMAT_XRGB2101010: f = AV_PIX_FMT_X2RGB10LE; break;
            case WL_SHM_FORMAT_XBGR2101010: f = AV_PIX_FMT_X2BGR10LE; break;
            default: return false;
            }
            dibujar(m_pantalla->datos(), f, m_pantalla->ancho, m_pantalla->alto, m_pantalla->renglon, m_pantalla->alReves);
        }
    }
    av_frame_make_writable(m_cuadro);
    m_cuadro->pts = std::max<int64_t>(m->reloj(), m_ultimo + 1);
    m_ultimo = m_cuadro->pts;
    m_cuadro->pict_type = m_completo ? AV_PICTURE_TYPE_I : AV_PICTURE_TYPE_NONE;
    m_completo = false;
    const int r = avcodec_send_frame(m_codec, m_cuadro);
    return r >= 0 || r == AVERROR(EAGAIN);
}

bool Video::sacar()
{
    for (;;) {
        const int r = avcodec_receive_packet(m_codec, m_paquete);
        if (r == AVERROR(EAGAIN))
            return true;
        if (r < 0)
            return false;
        const uint8_t *d = m_paquete->data;
        const size_t n = size_t(m_paquete->size);
        if (!m_hayInicio) {
            Bytes inicio = Flv::inicioVideo(d, n);
            if (!inicio.empty()) {
                m_hayInicio = true;
                m->ponerInicio(true, std::move(inicio));
            }
        }
        if (m_hayInicio) {
            Pieza p;
            p.video = true;
            p.completo = m_paquete->flags & AV_PKT_FLAG_KEY;
            p.ms = m_paquete->pts / 1000;
            p.datos = Flv::video(d, n, p.completo);
            if (m->cola.poner(std::move(p)))
                m->pedirCompleto = true;
        }
        av_packet_unref(m_paquete);
    }
}

void Video::ajustar(int kbps)
{
    m_codec->bit_rate = m_codec->rc_max_rate = int64_t(kbps) * 1000;
    m_codec->rc_buffer_size = kbps * 1000;
}

void Video::completo() { m_completo = true; }

void hiloVideo(Motor *m)
{
    Video v(m);
    const QString e = v.preparar();
    if (!e.isEmpty()) {
        m->romper(e);
        return;
    }
    const auto paso = std::chrono::microseconds(1000000 / m->ajustes.cuadros);
    auto sigue = std::chrono::steady_clock::now();
    int kbps = m->kbps;
    while (!m->termina()) {
        if (m->kbps != kbps) {
            kbps = m->kbps;
            v.ajustar(kbps);
        }
        if (m->pedirCompleto.exchange(false))
            v.completo();
        if (!v.cuadro(!m->ajustes.puente && Captura::oculta()) || !v.sacar()) {
            m->romper(QStringLiteral("Falló la codificación del video"));
            return;
        }
        sigue += paso;
        const auto ahora = std::chrono::steady_clock::now();
        if (sigue < ahora - std::chrono::milliseconds(200))   // se atrasó: no intenta recuperar todo
            sigue = ahora;
        std::this_thread::sleep_until(sigue);
    }
}
