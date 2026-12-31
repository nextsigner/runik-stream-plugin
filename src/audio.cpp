#include "audio.h"
#include "flv.h"
#include "captura.h"
#include "motor.h"

#ifdef Q_OS_ANDROID
#include <QJniEnvironment>
#endif

#include <chrono>
#include <cstring>
#include <thread>

static constexpr int kCuadros = 1024;   // los que lleva cada bloque AAC

#ifdef Q_OS_ANDROID

bool Entrada::abrir(bool microfono)
{
    m_canales = microfono ? 1 : 2;
    const QJniObject f("android/media/AudioFormat$Builder");
    f.callObjectMethod("setEncoding", "(I)Landroid/media/AudioFormat$Builder;", jint(2));   // 16 bits
    f.callObjectMethod("setSampleRate", "(I)Landroid/media/AudioFormat$Builder;", jint(Motor::kMuestras));
    f.callObjectMethod("setChannelMask", "(I)Landroid/media/AudioFormat$Builder;", jint(microfono ? 16 : 12));
    const QJniObject formato = f.callObjectMethod("build", "()Landroid/media/AudioFormat;");

    const QJniObject b("android/media/AudioRecord$Builder");
    b.callObjectMethod("setAudioFormat", "(Landroid/media/AudioFormat;)Landroid/media/AudioRecord$Builder;", formato.object());
    b.callObjectMethod("setBufferSizeInBytes", "(I)Landroid/media/AudioRecord$Builder;",
                       jint(Motor::kMuestras * m_canales));   // medio segundo
    if (microfono) {
        b.callObjectMethod("setAudioSource", "(I)Landroid/media/AudioRecord$Builder;", jint(1));
    } else {
        const QJniObject proyeccion = QJniObject::callStaticObjectMethod(
            kClaseCaptura, "proyeccion", "()Landroid/media/projection/MediaProjection;");
        if (!proyeccion.isValid())
            return false;
        static const char constructor[] = "android/media/AudioPlaybackCaptureConfiguration$Builder";
        if (!QJniObject::isClassAvailable(constructor))   // hace falta Android 10
            return false;
        const QJniObject c(constructor, "(Landroid/media/projection/MediaProjection;)V", proyeccion.object());
        for (int uso : {0, 1, 14})   // sin definir, música y videos, juegos: los que Android deja capturar
            c.callObjectMethod("addMatchingUsage", "(I)Landroid/media/AudioPlaybackCaptureConfiguration$Builder;", jint(uso));
        const QJniObject que = c.callObjectMethod("build", "()Landroid/media/AudioPlaybackCaptureConfiguration;");
        if (!que.isValid())
            return false;
        b.callObjectMethod("setAudioPlaybackCaptureConfig",
                           "(Landroid/media/AudioPlaybackCaptureConfiguration;)Landroid/media/AudioRecord$Builder;", que.object());
    }
    const QJniObject g = b.callObjectMethod("build", "()Landroid/media/AudioRecord;");
    if (!g.isValid())
        return false;
    if (g.callMethod<jint>("getState") != 1) {
        g.callMethod<void>("release");
        return false;
    }
    g.callMethod<void>("startRecording");
    if (g.callMethod<jint>("getRecordingState") != 3) {
        g.callMethod<void>("release");
        return false;
    }
    QJniEnvironment env;
    m_memoria = QJniObject::fromLocalRef(env->NewShortArray(kCuadros * m_canales));
    m_grabador = g;
    return true;
}

void Entrada::cerrar()
{
    if (!m_grabador.isValid())
        return;
    m_grabador.callMethod<void>("stop");
    m_grabador.callMethod<void>("release");
    m_grabador = QJniObject();
}

void Entrada::leer(Fuente *f)
{
    if (!m_grabador.isValid())
        return;
    QJniEnvironment env;
    int16_t d[kCuadros * 2];
    for (int vez = 0; vez < 16; ++vez) {
        const int n = m_grabador.callMethod<jint>("read", "([SIII)I", m_memoria.object(), jint(0),
                                                  jint(kCuadros * m_canales), jint(1));   // sin esperar
        if (n <= 0)
            return;
        env->GetShortArrayRegion(static_cast<jshortArray>(m_memoria.object()), 0, n, d);
        f->poner(d, size_t(n / m_canales), m_canales);
    }
}

Codificador::~Codificador()
{
    if (!m_codec)
        return;
    AMediaCodec_stop(m_codec);
    AMediaCodec_delete(m_codec);
}

bool Codificador::preparar()
{
    m_codec = AMediaCodec_createEncoderByType("audio/mp4a-latm");
    if (!m_codec)
        return false;
    AMediaFormat *f = AMediaFormat_new();
    AMediaFormat_setString(f, "mime", "audio/mp4a-latm");
    AMediaFormat_setInt32(f, "aac-profile", 2);   // LC
    AMediaFormat_setInt32(f, "sample-rate", Motor::kMuestras);
    AMediaFormat_setInt32(f, "channel-count", 2);
    AMediaFormat_setInt32(f, "bitrate", Motor::kKbpsAudio * 1000);
    AMediaFormat_setInt32(f, "max-input-size", 16384);
    const bool ok = AMediaCodec_configure(m_codec, f, nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE) == AMEDIA_OK
                    && AMediaCodec_start(m_codec) == AMEDIA_OK;
    AMediaFormat_delete(f);
    return ok;
}

void Codificador::poner(const int16_t *d, size_t bytes, int64_t us)
{
    const ssize_t i = AMediaCodec_dequeueInputBuffer(m_codec, 10000);
    if (i < 0)
        return;
    size_t entra = 0;
    uint8_t *p = AMediaCodec_getInputBuffer(m_codec, size_t(i), &entra);
    const size_t n = p ? std::min(entra, bytes) : 0;
    if (n)
        std::memcpy(p, d, n);
    AMediaCodec_queueInputBuffer(m_codec, size_t(i), 0, n, uint64_t(us), 0);
}

void Codificador::sacar(Motor *m)
{
    for (;;) {
        AMediaCodecBufferInfo info;
        const ssize_t i = AMediaCodec_dequeueOutputBuffer(m_codec, &info, 0);
        if (i == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED || i == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED)
            continue;
        if (i < 0)
            return;
        size_t total = 0;
        const uint8_t *d = AMediaCodec_getOutputBuffer(m_codec, size_t(i), &total);
        if (d && info.size > 0) {
            const bool inicio = info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG;
            Bytes b = Flv::audio(d + info.offset, size_t(info.size), inicio);
            if (inicio) {
                m->ponerInicio(false, std::move(b));
            } else {
                Pieza p;
                p.ms = info.presentationTimeUs / 1000;
                p.datos = std::move(b);
                m->cola.poner(std::move(p));
            }
        }
        AMediaCodec_releaseOutputBuffer(m_codec, size_t(i), false);
    }
}

#else   // ---------- Linux: ALSA y FFmpeg ----------

#include <alsa/asoundlib.h>
extern "C" {
#include <libavcodec/avcodec.h>
}

bool Entrada::abrir(bool microfono)
{
    // ALSA no deja grabar lo que está sonando
    if (!microfono || snd_pcm_open(&m_grabador, "default", SND_PCM_STREAM_CAPTURE, SND_PCM_NONBLOCK) < 0) {
        m_grabador = nullptr;
        return false;
    }
    if (snd_pcm_set_params(m_grabador, SND_PCM_FORMAT_S16, SND_PCM_ACCESS_RW_INTERLEAVED, 1, Motor::kMuestras, 1, 100000) < 0
        || snd_pcm_start(m_grabador) < 0) {
        cerrar();
        return false;
    }
    return true;
}

void Entrada::cerrar()
{
    if (m_grabador)
        snd_pcm_close(m_grabador);
    m_grabador = nullptr;
}

void Entrada::leer(Fuente *f)
{
    if (!m_grabador)
        return;
    int16_t d[kCuadros];
    for (;;) {
        const snd_pcm_sframes_t n = snd_pcm_readi(m_grabador, d, kCuadros);
        if (n == 0 || n == -EAGAIN)
            return;
        if (n < 0) {
            if (snd_pcm_recover(m_grabador, int(n), 1) < 0)
                cerrar();
            else
                snd_pcm_start(m_grabador);
            return;
        }
        f->poner(d, size_t(n), 1);
    }
}

Codificador::~Codificador()
{
    av_packet_free(&m_paquete);
    av_frame_free(&m_bloque);
    avcodec_free_context(&m_codec);
}

bool Codificador::preparar()
{
    const AVCodec *c = avcodec_find_encoder(AV_CODEC_ID_AAC);
    m_codec = c ? avcodec_alloc_context3(c) : nullptr;
    if (!m_codec)
        return false;
    m_codec->sample_rate = Motor::kMuestras;
    m_codec->sample_fmt = AV_SAMPLE_FMT_FLTP;
    m_codec->bit_rate = Motor::kKbpsAudio * 1000;
    m_codec->time_base = {1, 1000000};
    m_codec->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    av_channel_layout_default(&m_codec->ch_layout, 2);
    if (avcodec_open2(m_codec, c, nullptr) < 0 || m_codec->frame_size != kCuadros)
        return false;
    m_paquete = av_packet_alloc();
    m_bloque = av_frame_alloc();
    m_bloque->format = AV_SAMPLE_FMT_FLTP;
    m_bloque->sample_rate = Motor::kMuestras;
    m_bloque->nb_samples = kCuadros;
    av_channel_layout_copy(&m_bloque->ch_layout, &m_codec->ch_layout);
    return av_frame_get_buffer(m_bloque, 0) >= 0;
}

void Codificador::poner(const int16_t *d, size_t, int64_t us)
{
    if (av_frame_make_writable(m_bloque) < 0)
        return;
    for (int c = 0; c < 2; ++c) {
        float *sale = reinterpret_cast<float *>(m_bloque->data[c]);
        for (int i = 0; i < kCuadros; ++i)
            sale[i] = d[i * 2 + c] / 32768.0f;
    }
    m_bloque->pts = us;
    avcodec_send_frame(m_codec, m_bloque);
}

void Codificador::sacar(Motor *m)
{
    if (!m_hayInicio && m_codec->extradata_size > 0) {
        m_hayInicio = true;
        m->ponerInicio(false, Flv::audio(m_codec->extradata, size_t(m_codec->extradata_size), true));
    }
    while (avcodec_receive_packet(m_codec, m_paquete) >= 0) {
        Pieza p;
        p.ms = std::max<int64_t>(0, m_paquete->pts / 1000);
        p.datos = Flv::audio(m_paquete->data, size_t(m_paquete->size), false);
        m->cola.poner(std::move(p));
        av_packet_unref(m_paquete);
    }
}

#endif

void hiloAudio(Motor *m)
{
#ifdef Q_OS_ANDROID
    QJniEnvironment env;
#endif
    Codificador codificador;
    if (!codificador.preparar()) {
        m->romper(QStringLiteral("Este equipo no puede codificar el audio"));
        return;
    }
    Entrada entradas[2];   // micrófono y sonido del celular
    Fuente fuentes[2];
    bool falla[2] = {false, false};
    std::vector<int32_t> suma(kCuadros * 2);
    std::vector<int16_t> sale(kCuadros * 2);

    const qint64 inicio = m->reloj();
    qint64 hechos = 0;   // cuadros de audio
    while (!m->termina()) {
        const bool quiero[2] = {m->microfono, m->sonido};
        for (int i = 0; i < 2; ++i) {
            if (quiero[i] && !entradas[i].abierta() && !falla[i]) {
                fuentes[i] = Fuente();
                if (!entradas[i].abrir(i == 0)) {
                    falla[i] = true;
                    m->avisar(i == 0 ? QStringLiteral("No se pudo usar el micrófono")
                                     : QStringLiteral("Este equipo no permite capturar el sonido del celular"));
                }
            } else if (!quiero[i]) {
                entradas[i].cerrar();
                falla[i] = false;
            }
            entradas[i].leer(&fuentes[i]);
        }
        const qint64 debidos = (m->reloj() - inicio) * Motor::kMuestras / 1000000;
        if (debidos - hechos > Motor::kMuestras * 2)   // el celular estuvo trabado: se saltea
            hechos = debidos;
        while (debidos - hechos >= kCuadros) {
            std::fill(suma.begin(), suma.end(), 0);
            for (int i = 0; i < 2; ++i) {
                if (quiero[i])
                    fuentes[i].sumar(suma);
            }
            m->sumarFrase(suma);
            recortar(suma, sale.data());
            codificador.poner(sale.data(), sale.size() * sizeof(int16_t), inicio + hechos * 1000000 / Motor::kMuestras);
            hechos += kCuadros;
        }
        codificador.sacar(m);
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
}
