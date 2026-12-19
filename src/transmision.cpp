#include "transmision.h"

#include <QCoreApplication>
#include <QJniObject>
#include <QPermissions>

static QJniObject contexto()
{
    return QNativeInterface::QAndroidApplication::context();
}

Transmision::Transmision(QObject *parent) : QObject(parent)
{
    connect(&m_reloj, &QTimer::timeout, this, &Transmision::mirarCaptura);
}

Transmision::~Transmision()
{
    if (m_motor) {
        m_motor->disconnect(this);
        m_motor->detener();
        m_motor->wait(4000);   // se borra solo al terminar
    } else if (m_reloj.isActive()) {
        QJniObject::callStaticMethod<void>(kClaseCaptura, "terminar", "(Landroid/content/Context;)V", contexto().object());
    }
}

bool Transmision::disponible() const
{
    static const bool hay = QJniObject::isClassAvailable(kClaseCaptura);
    return hay;
}

void Transmision::ponerEstado(const QString &e)
{
    if (e == m_estado)
        return;
    m_estado = e;
    emit estadoChanged();
}

void Transmision::ponerError(const QString &e)
{
    if (e == m_error)
        return;
    m_error = e;
    emit errorChanged();
}

void Transmision::setMicrofono(bool v)
{
    if (v == m_microfono)
        return;
    m_microfono = v;
    if (m_motor)
        m_motor->microfono = v;
    emit ajustesChanged();
}

void Transmision::setSonidoDelCelular(bool v)
{
    if (v == m_sonido)
        return;
    m_sonido = v;
    if (m_motor)
        m_motor->sonido = v;
    emit ajustesChanged();
}

void Transmision::setOculta(bool v)
{
    if (v == m_oculta)
        return;
    m_oculta = v;
    if (m_motor)
        QJniObject::callStaticMethod<void>(kClaseCaptura, "ocultar", "(Landroid/content/Context;Z)V",
                                           contexto().object(), jboolean(v));
    emit ocultaChanged();
}

bool Transmision::iniciar()
{
    if (activa())
        return false;
    QString e;
    Ajustes a;
    const QString clave = m_clave.trimmed();
    if (!disponible())
        e = QStringLiteral("Esta versión de Runik no puede capturar la pantalla. Hay que instalar la APK nueva.");
    else if (!leerDestino(m_servidor.trimmed().toStdString(), &a.destino))
        e = QStringLiteral("La dirección del servidor no es válida. Tiene que empezar con rtmp:// o rtmps://");
    else if (clave.isEmpty())
        e = QStringLiteral("Falta la clave de transmisión");
    else if (m_ancho < 160 || m_alto < 160 || m_ancho > 1920 || m_alto > 1920 || m_cuadros < 5 || m_cuadros > 60
             || m_kbps < 300 || m_kbps > 12000)
        e = QStringLiteral("La calidad elegida no es válida");
    ponerError(e);
    if (!e.isEmpty())
        return false;
    a.clave = clave.toStdString();
    a.ancho = m_ancho & ~1;
    a.alto = m_alto & ~1;
    a.cuadros = m_cuadros;
    a.kbps = m_kbps;
    m_ajustes = a;
    m_empezo = false;
    m_segundos = m_kbpsReales = m_perdidos = 0;
    emit medidaChanged();
    ponerEstado(QStringLiteral("pidiendo permiso"));

    // Para capturar el sonido del celular Android también pide el permiso del micrófono
    const QMicrophonePermission permiso;
    if ((m_microfono || m_sonido) && qApp->checkPermission(permiso) == Qt::PermissionStatus::Undetermined) {
        const int intento = ++m_intento;
        qApp->requestPermission(permiso, this, [this, intento](const QPermission &) {
            if (intento == m_intento && activa())
                pedirCaptura();
        });
    } else {
        ++m_intento;
        pedirCaptura();
    }
    return true;
}

void Transmision::pedirCaptura()
{
    if ((m_microfono || m_sonido) && qApp->checkPermission(QMicrophonePermission()) != Qt::PermissionStatus::Granted)
        emit aviso(QStringLiteral("Sin el permiso del micrófono se transmite sin sonido"));
    QJniObject::callStaticMethod<void>(kClaseCaptura, "pedir", "(Landroid/content/Context;)V", contexto().object());
    m_reloj.start(200);
}

void Transmision::mirarCaptura()
{
    if (m_motor) {   // transmitiendo: la pantalla también se oculta desde la notificación
        const bool o = QJniObject::callStaticMethod<jboolean>(kClaseCaptura, "oculta", "()Z");
        if (o != m_oculta) {
            m_oculta = o;
            emit ocultaChanged();
        }
        return;
    }
    const int s = QJniObject::callStaticMethod<jint>(kClaseCaptura, "estado", "()I");
    if (s == 1)
        return;
    if (s == 2) {
        empezar();
        return;
    }
    const QString e = QJniObject::callStaticObjectMethod(kClaseCaptura, "error", "()Ljava/lang/String;").toString();
    cerrar(s == 5 ? QString() : e.isEmpty() ? QStringLiteral("No se pudo capturar la pantalla") : e);
}

void Transmision::empezar()
{
    const int intento = m_intento;
    if (m_oculta)
        QJniObject::callStaticMethod<void>(kClaseCaptura, "ocultar", "(Landroid/content/Context;Z)V",
                                           contexto().object(), jboolean(true));
    Motor *m = new Motor(m_ajustes, m_microfono, m_sonido);
    m_ajustes.clave.clear();
    m_motor = m;
    connect(m, &QThread::finished, m, &QObject::deleteLater);
    connect(m, &Motor::etapa, this, [this, intento](int e) {
        if (intento != m_intento || m_estado == QLatin1String("terminando"))
            return;
        ponerEstado(e == Motor::EnVivo ? QStringLiteral("en vivo")
                    : e == Motor::Reconectando ? QStringLiteral("reconectando") : QStringLiteral("conectando"));
        if (e == Motor::EnVivo && !m_empezo) {
            m_empezo = true;
            emit iniciada();
        }
    });
    connect(m, &Motor::medida, this, [this, intento](int segundos, int kbps, int perdidos) {
        if (intento != m_intento)
            return;
        m_segundos = segundos;
        m_kbpsReales = kbps;
        m_perdidos = perdidos;
        emit medidaChanged();
    });
    connect(m, &Motor::aviso, this, [this, intento](const QString &t) {
        if (intento == m_intento)
            emit aviso(t);
    });
    connect(m, &Motor::terminada, this, [this, intento](const QString &e) {
        if (intento == m_intento)
            cerrar(e);
    });
    ponerEstado(QStringLiteral("conectando"));
    m->start();
}

void Transmision::detener()
{
    if (!activa())
        return;
    if (m_motor) {
        ponerEstado(QStringLiteral("terminando"));
        m_motor->detener();
        return;
    }
    QJniObject::callStaticMethod<void>(kClaseCaptura, "terminar", "(Landroid/content/Context;)V", contexto().object());
    cerrar(QString());
}

void Transmision::cerrar(const QString &error)
{
    ++m_intento;
    m_reloj.stop();
    m_motor = nullptr;
    m_ajustes.clave.clear();
    ponerError(error);
    ponerEstado(QStringLiteral("detenida"));
    emit terminada(error);
}
