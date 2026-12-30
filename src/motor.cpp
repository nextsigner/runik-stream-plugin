#include "motor.h"
#include "flv.h"
#include "mezcla.h"
#include "mp4.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJniObject>
#include <QMutexLocker>
#include <QSslSocket>

#include <algorithm>
#include <chrono>
#include <thread>

const char kClaseCaptura[] = "org/unikode/runik/Captura";

static qint64 ahora()
{
    return std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::steady_clock::now().time_since_epoch()).count();
}

Motor::Motor(const Ajustes &a, bool mic, bool son)
    : microfono(mic), sonido(son), ajustes(a), kbps(a.kbps), m_inicio(ahora())
{
}

qint64 Motor::reloj() const
{
    return ahora() - m_inicio;
}

void Motor::ponerInicio(bool video, Bytes datos)
{
    QMutexLocker l(&m_llave);
    (video ? m_inicioVideo : m_inicioAudio) = std::move(datos);
}

void Motor::romper(const QString &error)
{
    QMutexLocker l(&m_llave);
    if (m_error.isEmpty() && !m_fin)
        m_error = error;
    m_fin = true;
}

void Motor::hablar(const Frase &f)
{
    QMutexLocker l(&m_llave);
    m_frase = f;
    m_fraseVa = 0;
}

void Motor::sumarFrase(std::vector<int32_t> &suma)
{
    QMutexLocker l(&m_llave);
    if (!m_frase)
        return;
    m_fraseVa = ::sumarFrase(*m_frase, m_fraseVa, suma);
    if (m_fraseVa >= m_frase->size())
        m_frase.reset();
}

void Motor::run()
{
    std::thread video(hiloVideo, this);
    std::thread audio(hiloAudio, this);

    if (!ajustes.archivo.empty()) {
        const QString e = grabar();
        QMutexLocker l(&m_llave);
        if (m_error.isEmpty())     // también si falló al cerrar el archivo, con m_fin ya puesto
            m_error = e;
        m_fin = true;
    }
    int intentos = 0;
    bool vivo = false;   // alguna vez llegó a transmitir
    while (!m_fin && ajustes.archivo.empty()) {
        emit etapa(vivo ? Reconectando : Conectando);
        bool llego = false, rechazado = false;
        const QString e = transmitir(&llego, &rechazado);
        cola.abrir(false);
        if (m_fin)
            break;
        if (llego) {
            vivo = true;
            intentos = 0;
        }
        // Si se corta internet se vuelve a intentar. Si nunca anduvo o dijo que no, no tiene sentido.
        if (!vivo || rechazado || ++intentos > 15) {
            romper(e);
            break;
        }
        for (int i = 0; i < 20 && !m_fin; ++i)
            msleep(100);
    }
    m_fin = true;
    video.join();
    audio.join();
    if (!ajustes.puente) {
        const QJniObject contexto = QNativeInterface::QAndroidApplication::context();
        QJniObject::callStaticMethod<void>(kClaseCaptura, "terminar", "(Landroid/content/Context;)V", contexto.object());
    }
    QMutexLocker l(&m_llave);
    emit terminada(m_error);
}

QString Motor::transmitir(bool *llegoAVivo, bool *rechazado)
{
    QSslSocket s;
    const Destino &d = ajustes.destino;
    const QString maquina = QString::fromStdString(d.maquina);
    if (d.seguro)
        s.connectToHostEncrypted(maquina, quint16(d.puerto));
    else
        s.connectToHost(maquina, quint16(d.puerto));
    if (!(d.seguro ? s.waitForEncrypted(8000) : s.waitForConnected(8000)))
        return QStringLiteral("No se pudo conectar con el servidor: ") + s.errorString();
    s.setSocketOption(QAbstractSocket::LowDelayOption, 1);

    Rtmp r([&s, this](const uint8_t *p, size_t n) {
               s.write(reinterpret_cast<const char *>(p), qint64(n));
               QElapsedTimer t;
               t.start();
               while (s.bytesToWrite() > 0) {
                   if (s.waitForBytesWritten(250))
                       continue;
                   if (s.state() != QAbstractSocket::ConnectedState || t.elapsed() > (m_fin ? 1000 : 10000))
                       return false;
               }
               return s.state() == QAbstractSocket::ConnectedState;
           },
           [&s](uint8_t *p, int n, int ms) {
               if (s.bytesAvailable() == 0)
                   s.waitForReadyRead(ms);
               const qint64 k = s.read(reinterpret_cast<char *>(p), n);
               if (k > 0)
                   return int(k);
               return s.state() == QAbstractSocket::ConnectedState ? 0 : -1;
           });

    const std::string e = r.publicar(d, ajustes.clave);
    if (!e.empty()) {
        *rechazado = r.rechazado();
        return QString::fromStdString(e);
    }

    cola.abrir(true);
    pedirCompleto = true;
    bool mandoAudio = false;
    qint64 base = -1, medidaDesde = reloj(), bytes = 0;
    while (!m_fin) {
        Pieza p;
        if (cola.sacar(&p, 50)) {
            if (base < 0) {
                base = p.ms;
                Bytes v;
                {
                    QMutexLocker l(&m_llave);
                    v = m_inicioVideo;
                }
                if (!r.medios(18, 0, Flv::datos(ajustes.ancho, ajustes.alto, ajustes.cuadros, ajustes.kbps, kKbpsAudio, kMuestras))
                    || !r.medios(9, 0, v))
                    return QString::fromStdString(r.error());
                *llegoAVivo = true;
                if (m_primerVivo < 0)
                    m_primerVivo = reloj();
                emit etapa(EnVivo);
            }
            if (!p.video && !mandoAudio) {   // el encabezado del audio, antes del primer bloque
                Bytes a;
                {
                    QMutexLocker l(&m_llave);
                    a = m_inicioAudio;
                }
                if (a.empty())
                    continue;
                if (!r.medios(8, 0, a))
                    return QString::fromStdString(r.error());
                mandoAudio = true;
            }
            bytes += qint64(p.datos.size());
            if (!r.medios(p.video ? 9 : 8, uint32_t(std::max<qint64>(0, p.ms - base)), p.datos))
                return QString::fromStdString(r.error());
        }
        if (!r.atender(0)) {
            *rechazado = r.rechazado();
            return QString::fromStdString(r.error());
        }
        const qint64 t = reloj();
        if (t - medidaDesde >= 1000000) {
            emit medida(m_primerVivo < 0 ? 0 : int((t - m_primerVivo) / 1000000),
                        int(bytes * 8000 / (t - medidaDesde)), cola.perdidos());
            medidaDesde = t;
            bytes = 0;
            regular(cola.atraso());
            mirarCaptura();
        }
    }
    r.despedir();
    s.waitForBytesWritten(300);
    s.disconnectFromHost();
    return QString();
}

void Motor::mirarCaptura()
{
    // 4: la cortó Android. 5: el botón Detener de la notificación.
    const int estado = QJniObject::callStaticMethod<jint>(kClaseCaptura, "estado", "()I");
    if (estado == 4)
        romper(QStringLiteral("Android cortó la captura de la pantalla. Pasa, por ejemplo, al bloquear el celular"));
    else if (estado == 5)
        m_fin = true;
}

// Guarda en el archivo lo que codifican los otros dos hilos, hasta que se pida terminar
QString Motor::grabar()
{
    emit etapa(Conectando);
    Mp4 mp4;
    std::string e = mp4.abrir(ajustes.archivo);
    if (!e.empty())
        return QString::fromStdString(e);

    // Hacen falta los dos encabezados antes de empezar el archivo
    Bytes video, audio;
    for (int i = 0; !m_fin && (video.empty() || audio.empty()); ++i) {
        if (i > 200)
            return QStringLiteral("El codificador de este equipo no respondió");
        msleep(50);
        QMutexLocker l(&m_llave);
        video = m_inicioVideo;
        audio = m_inicioAudio;
    }
    if (m_fin)
        return QString();
    e = mp4.empezar(video, audio, ajustes.ancho, ajustes.alto, ajustes.cuadros, kMuestras, kKbpsAudio);
    if (!e.empty())
        return QString::fromStdString(e);

    cola.abrir(true);
    pedirCompleto = true;
    qint64 base = -1, medidaDesde = reloj();
    for (;;) {
        Pieza p;
        const bool hay = cola.sacar(&p, m_fin ? 0 : 50);
        if (hay) {
            if (base < 0) {
                base = p.ms;
                m_primerVivo = reloj();
                emit etapa(EnVivo);
            }
            if (p.ms >= base && !mp4.guardar(p.video, p.completo, p.ms - base, p.datos))
                return QStringLiteral("No se pudo seguir guardando el video. Puede faltar espacio en el celular");
        } else if (m_fin) {
            break;                 // ya se guardó todo lo que había
        }
        const qint64 t = reloj();
        if (t - medidaDesde >= 500000) {
            medidaDesde = t;
            emit medida(m_primerVivo < 0 ? 0 : int((t - m_primerVivo) / 1000000), 0, cola.perdidos());
            if (!m_fin && !ajustes.puente)
                mirarCaptura();
        }
    }
    cola.abrir(false);
    if (m_descartar)
        return QString();          // Mp4 borra lo que había
    {
        QMutexLocker l(&m_llave);
        if (!m_error.isEmpty())
            return m_error;
    }
    if (base < 0)
        return QStringLiteral("No se llegó a grabar nada");
    return QString::fromStdString(mp4.cerrar());
}

// Si internet no alcanza baja la calidad, y la sube de a poco cuando mejora
void Motor::regular(qint64 atraso)
{
    if (atraso > 700) {
        kbps = std::max(std::min(400, ajustes.kbps), kbps * 3 / 4);
        m_bien = 0;
    } else if (atraso < 200 && ++m_bien >= 10) {
        kbps = std::min(ajustes.kbps, kbps * 11 / 10 + 1);
        m_bien = 0;
    }
}
