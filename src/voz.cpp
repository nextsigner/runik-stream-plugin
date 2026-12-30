#include "voz.h"
#include "mezcla.h"

#include <QLocale>
#include <QMediaDevices>

Voz::Voz(QObject *parent) : QObject(parent)
{
    m_limite.setSingleShot(true);
    m_limite.setInterval(20000);
    connect(&m_limite, &QTimer::timeout, this, [this]() {
        fallar(QStringLiteral("El motor de voz de Android no respondió"));
    });
}

Voz::~Voz()
{
    cancelar();
    if (m_motor)
        m_motor->disconnect(this);
}

void Voz::preparar(const QStringList &textos, const QString &idioma, qreal velocidad)
{
    cancelar();
    m_frases.clear();
    m_textos = textos;
    m_idioma = idioma;
    m_velocidad = velocidad;
    m_preparando = true;
    m_limite.start();
    if (!m_motor) {
        m_motor = new QTextToSpeech(this);
        connect(m_motor, &QTextToSpeech::stateChanged, this, &Voz::cambio);
    }
    const int turno = m_turno;
    QTimer::singleShot(0, this, [this, turno]() {
        if (turno == m_turno && m_preparando && !m_pidiendo && m_motor->state() == QTextToSpeech::Ready)
            seguir();
    });
}

void Voz::cancelar()
{
    ++m_turno;
    m_limite.stop();
    const bool pedia = m_pidiendo;
    m_preparando = m_pidiendo = false;
    if (pedia) {
        // Uno nuevo para la próxima: Qt puede quedar esperando el sonido de la frase cortada
        m_motor->disconnect(this);
        m_motor->stop();
        m_motor->deleteLater();
        m_motor = nullptr;
    }
    callar();
}

void Voz::cambio(QTextToSpeech::State estado)
{
    if (!m_preparando)
        return;
    if (estado == QTextToSpeech::Error) {
        const QString e = m_motor->errorString();
        fallar(QStringLiteral("Falló el motor de voz: ") + e);
    } else if (estado == QTextToSpeech::Ready) {
        if (!m_pidiendo)
            seguir();                // recién ahora terminó de iniciarse
        else if (!m_sonido.isEmpty())
            terminarFrase();
    }
}

void Voz::seguir()
{
    if (int(m_frases.size()) >= m_textos.size()) {
        m_preparando = false;
        m_limite.stop();
        emit lista(QString());
        return;
    }
    if (!m_motor->engineCapabilities().testFlag(QTextToSpeech::Capability::Synthesize)) {
        fallar(QStringLiteral("El motor de voz de este equipo no permite grabar la voz"));
        return;
    }
    m_sonido.clear();
    m_formato = QAudioFormat();
    m_motor->setLocale(QLocale(m_idioma));
    m_motor->setRate(m_velocidad);
    m_pidiendo = true;
    m_limite.start();
    const int turno = ++m_turno;
    m_motor->synthesize(m_textos.at(qsizetype(m_frases.size())), this,
                        [this, turno](const QAudioFormat &formato, const QByteArray &datos) {
        if (turno != m_turno)
            return;
        m_formato = formato;
        m_sonido.append(datos);
        m_limite.start();            // sigue respondiendo
    });
}

void Voz::terminarFrase()
{
    m_pidiendo = false;
    Muestra tipo;
    switch (m_formato.sampleFormat()) {
    case QAudioFormat::UInt8: tipo = Muestra::U8; break;
    case QAudioFormat::Int32: tipo = Muestra::S32; break;
    case QAudioFormat::Float: tipo = Muestra::F32; break;
    default: tipo = Muestra::S16; break;
    }
    auto f = std::make_shared<std::vector<int16_t>>(
        convertir(m_sonido.constData(), size_t(m_sonido.size()), tipo, m_formato.channelCount(),
                  m_formato.sampleRate(), Motor::kMuestras));
    m_sonido.clear();
    if (f->empty()) {
        fallar(QStringLiteral("El motor de voz no devolvió sonido"));
        return;
    }
    m_frases.push_back(std::move(f));
    // La próxima, cuando el motor haya salido de este aviso
    const int turno = ++m_turno;
    QTimer::singleShot(0, this, [this, turno]() {
        if (turno == m_turno && m_preparando)
            seguir();
    });
}

void Voz::fallar(const QString &e)
{
    cancelar();
    m_frases.clear();
    emit lista(e);
}

int Voz::duracion(int i) const
{
    const Frase f = frase(i);
    return f ? int(qint64(f->size()) * 1000 / Motor::kMuestras) : 0;
}

void Voz::sonar(int i)
{
    callar();
    const Frase f = frase(i);
    if (!f)
        return;
    QAudioFormat formato;
    formato.setSampleRate(Motor::kMuestras);
    formato.setChannelCount(1);
    formato.setSampleFormat(QAudioFormat::Int16);
    m_suena.setData(reinterpret_cast<const char *>(f->data()), qsizetype(f->size() * sizeof(int16_t)));
    m_suena.open(QIODevice::ReadOnly);
    m_parlante = new QAudioSink(QMediaDevices::defaultAudioOutput(), formato, this);
    m_parlante->start(&m_suena);
}

void Voz::callar()
{
    if (m_parlante) {
        m_parlante->stop();
        delete m_parlante.data();
    }
    m_suena.close();
}
