#include "grabacion.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJniEnvironment>
#include <QJniObject>

static QJniObject contexto()
{
    return QNativeInterface::QAndroidApplication::context();
}

static QString descargas()
{
    const QJniObject d = QJniObject::callStaticObjectMethod(
        "android/os/Environment", "getExternalStoragePublicDirectory", "(Ljava/lang/String;)Ljava/io/File;",
        QJniObject::fromString(QStringLiteral("Download")).object<jstring>());
    return d.isValid() ? d.callObjectMethod<jstring>("getAbsolutePath").toString() : QString();
}

// Para que aparezca enseguida en la galería y en Archivos
static void avisarArchivo(const QString &archivo)
{
    QJniEnvironment env;
    const jclass texto = env->FindClass("java/lang/String");
    const jobjectArray rutas = env->NewObjectArray(1, texto, QJniObject::fromString(archivo).object<jstring>());
    QJniObject::callStaticMethod<void>(
        "android/media/MediaScannerConnection", "scanFile",
        "(Landroid/content/Context;[Ljava/lang/String;[Ljava/lang/String;"
        "Landroid/media/MediaScannerConnection$OnScanCompletedListener;)V",
        contexto().object(), rutas, jobjectArray(nullptr), jobject(nullptr));
    env->DeleteLocalRef(rutas);
    env->DeleteLocalRef(texto);
}

Grabacion::Grabacion(QObject *parent) : QObject(parent)
{
    connect(&m_reloj, &QTimer::timeout, this, &Grabacion::mirarCaptura);
    connect(&m_voz, &Voz::lista, this, &Grabacion::vozLista);
    m_finFrase.setSingleShot(true);
    m_finFrase.setTimerType(Qt::PreciseTimer);
    connect(&m_finFrase, &QTimer::timeout, this, [this]() {
        const int i = m_diciendo;
        m_diciendo = -1;
        if (i >= 0)
            emit dicho(i);
    });
}

Grabacion::~Grabacion()
{
    if (m_motor) {
        m_motor->disconnect(this);
        m_motor->detener();
        m_motor->wait(4000);   // se borra solo al terminar
    } else if (m_reloj.isActive()) {
        QJniObject::callStaticMethod<void>(kClaseCaptura, "terminar", "(Landroid/content/Context;)V", contexto().object());
    }
}

bool Grabacion::disponible() const
{
    static const bool hay = QJniObject::isClassAvailable(kClaseCaptura);
    return hay;
}

void Grabacion::ponerEstado(const QString &e)
{
    if (e == m_estado)
        return;
    m_estado = e;
    emit estadoChanged();
}

void Grabacion::ponerError(const QString &e)
{
    if (e == m_error)
        return;
    m_error = e;
    emit errorChanged();
}

void Grabacion::prepararVoz(const QStringList &textos)
{
    callar();
    m_voz.preparar(textos, m_idioma, m_velocidad);
}

void Grabacion::decir(int i)
{
    callar();
    const Frase f = m_voz.frase(i);
    if (!f)
        return;
    m_diciendo = i;
    if (m_motor)
        m_motor->hablar(f);
    m_voz.sonar(i);
    m_finFrase.start(m_voz.duracion(i) + 50);
}

void Grabacion::callar()
{
    m_diciendo = -1;
    m_finFrase.stop();
    m_voz.callar();
    if (m_motor)
        m_motor->hablar(Frase());
}

// Revisa el nombre y la calidad, y deja todo listo para grabar
bool Grabacion::preparar(const QString &nombre)
{
    // Lo que no puede ir en el nombre de un archivo
    QString n;
    for (const QChar c : nombre.simplified())
        n += c.unicode() < 32 || QStringLiteral("\\/:*?\"<>|").contains(c) ? QLatin1Char(' ') : c;
    n = n.simplified();
    while (n.startsWith(QLatin1Char('.')))
        n.remove(0, 1);
    if (n.endsWith(QLatin1String(".mp4"), Qt::CaseInsensitive))
        n.chop(4);

    QString e;
    const QString carpeta = descargas();
    if (n.isEmpty())
        e = QStringLiteral("Falta el nombre del video");
    else if (carpeta.isEmpty() || !QDir().mkpath(carpeta))
        e = QStringLiteral("No se encontró la carpeta Descargas");
    else if (m_ancho < 160 || m_alto < 160 || m_ancho > 2560 || m_alto > 2560 || m_cuadros < 5 || m_cuadros > 60
             || m_kbps < 300 || m_kbps > 30000)
        e = QStringLiteral("La calidad elegida no es válida");
    ponerError(e);
    if (!e.isEmpty())
        return false;

    Ajustes a;
    a.ancho = m_ancho & ~1;
    a.alto = m_alto & ~1;
    a.cuadros = m_cuadros;
    a.kbps = m_kbps;
    const QString archivo = carpeta + QLatin1Char('/') + n + QStringLiteral(".mp4");
    a.archivo = QFile::encodeName(archivo).toStdString();
    m_ajustes = a;
    m_archivo = archivo;
    emit archivoChanged();
    m_segundos = 0;
    emit segundosChanged();
    m_descartar = false;
    ++m_intento;
    return true;
}

bool Grabacion::iniciar(const QString &nombre)
{
    if (activa())
        return false;
    if (!disponible()) {
        ponerError(QStringLiteral("Esta versión de Runik no puede capturar la pantalla. Hay que instalar la APK nueva."));
        return false;
    }
    m_fuente.reset();
    if (!preparar(nombre))
        return false;
    ponerEstado(QStringLiteral("pidiendo permiso"));
    QJniObject::callStaticMethod<void>(kClaseCaptura, "pedir", "(Landroid/content/Context;)V", contexto().object());
    m_reloj.start(200);
    return true;
}

bool Grabacion::iniciarVentana(const QString &nombre, QObject *ventana, qreal x, qreal y, qreal ancho, qreal alto)
{
    if (activa())
        return false;
    QQuickWindow *w = qobject_cast<QQuickWindow *>(ventana);
    const QRectF area = QRectF(x, y, ancho, alto).intersected(QRectF(0, 0, 1, 1));
    if (!w || area.width() < 0.01 || area.height() < 0.01) {
        ponerError(QStringLiteral("Falta la ventana que se quiere grabar"));
        return false;
    }
    if (w->rendererInterface()->graphicsApi() != QSGRendererInterface::OpenGL) {
        ponerError(QStringLiteral("Esta versión de Runik no permite grabar su ventana"));
        return false;
    }
    if (!preparar(nombre))
        return false;
    m_fuente = std::make_unique<Fuente>(w, area, m_cuadros);
    m_ajustes.puente = m_fuente->puente();
    ponerEstado(QStringLiteral("preparando"));
    // Tiempo para que la app saque sus carteles
    const int intento = m_intento;
    QTimer::singleShot(500, this, [this, intento]() {
        if (intento == m_intento && m_estado == QLatin1String("preparando"))
            empezar();
    });
    return true;
}

void Grabacion::mirarCaptura()
{
    const int s = QJniObject::callStaticMethod<jint>(kClaseCaptura, "estado", "()I");
    if (s == 1)
        return;
    m_reloj.stop();
    if (s == 2) {
        ponerEstado(QStringLiteral("preparando"));
        // Que el cartel del permiso termine de irse y no salga en el video
        const int intento = m_intento;
        QTimer::singleShot(900, this, [this, intento]() {
            if (intento == m_intento && m_estado == QLatin1String("preparando"))
                empezar();
        });
        return;
    }
    const QString e = QJniObject::callStaticObjectMethod(kClaseCaptura, "error", "()Ljava/lang/String;").toString();
    cerrar(s == 5 ? QStringLiteral("Se canceló la grabación")
                  : e.isEmpty() ? QStringLiteral("No se pudo capturar la pantalla") : e);
}

void Grabacion::empezar()
{
    const int intento = m_intento;
    Motor *m = new Motor(m_ajustes, false, false);
    m_motor = m;
    connect(m, &QThread::finished, m, &QObject::deleteLater);
    connect(m, &Motor::etapa, this, [this, intento](int e) {
        if (intento != m_intento || e != Motor::EnVivo || m_estado != QLatin1String("preparando"))
            return;
        ponerEstado(QStringLiteral("grabando"));
        emit iniciada();
    });
    connect(m, &Motor::medida, this, [this, intento](int segundos, int, int) {
        if (intento != m_intento || segundos == m_segundos)
            return;
        m_segundos = segundos;
        emit segundosChanged();
    });
    connect(m, &Motor::terminada, this, [this, intento](const QString &e) {
        if (intento == m_intento)
            cerrar(e);
    });
    m->start();
}

void Grabacion::detener()
{
    if (!activa())
        return;
    if (m_motor) {
        ponerEstado(QStringLiteral("terminando"));
        m_motor->detener();
        return;
    }
    if (!m_fuente)
        QJniObject::callStaticMethod<void>(kClaseCaptura, "terminar", "(Landroid/content/Context;)V", contexto().object());
    cerrar(QStringLiteral("Se canceló la grabación"));
}

void Grabacion::cancelar()
{
    m_voz.cancelar();
    callar();
    m_descartar = true;
    if (m_motor)
        m_motor->descartar();
    detener();
}

void Grabacion::cerrar(const QString &error)
{
    ++m_intento;
    m_reloj.stop();
    callar();
    m_motor = nullptr;
    m_fuente.reset();
    m_ajustes.puente.reset();
    QString e = error;
    if (e.isEmpty() && m_descartar)
        e = QStringLiteral("Se canceló la grabación");
    if (e.isEmpty())
        avisarArchivo(m_archivo);
    ponerError(e);
    ponerEstado(QStringLiteral("detenida"));
    emit terminada(e.isEmpty() ? m_archivo : QString(), e);
}
