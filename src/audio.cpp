#include "audio.h"
#include "flv.h"
#include "motor.h"

#include <QJniEnvironment>

#include <chrono>
#include <cstring>
#include <thread>

static constexpr int kCuadros = 1024;   // los que lleva cada bloque AAC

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

void hiloAudio(Motor *m)
{
    QJniEnvironment env;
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
