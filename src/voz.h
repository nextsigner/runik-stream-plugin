#ifndef STREAM_VOZ_H
#define STREAM_VOZ_H

#include "motor.h"

#include <QAudioFormat>
#include <QAudioSink>
#include <QBuffer>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTextToSpeech>
#include <QTimer>

// La voz de una grabación. La voz común de Android suena desde otra aplicación, que puede no dejar que la
// graben. Acá se piden antes todas las frases como sonido: después suenan justo cuando hace falta, y el mismo
// sonido va directo al video.
class Voz : public QObject
{
    Q_OBJECT

public:
    explicit Voz(QObject *parent = nullptr);
    ~Voz() override;

    void preparar(const QStringList &textos, const QString &idioma, qreal velocidad);
    void cancelar();                 // deja de preparar y de sonar
    int cuantas() const { return int(m_frases.size()); }
    Frase frase(int i) const { return i >= 0 && i < cuantas() ? m_frases[size_t(i)] : Frase(); }
    int duracion(int i) const;       // milisegundos
    void sonar(int i);
    void callar();

signals:
    void lista(const QString &error);    // vacío si están todas

private:
    void cambio(QTextToSpeech::State estado);
    void seguir();
    void terminarFrase();
    void fallar(const QString &e);

    QTextToSpeech *m_motor = nullptr;
    QTimer m_limite;                 // el motor no avisa todos sus errores
    QStringList m_textos;
    QString m_idioma;
    qreal m_velocidad = 0;
    std::vector<Frase> m_frases;
    bool m_preparando = false, m_pidiendo = false;
    int m_turno = 0;                 // lo que llega tarde del motor se descarta
    QAudioFormat m_formato;
    QByteArray m_sonido;
    QPointer<QAudioSink> m_parlante;
    QBuffer m_suena;
};

#endif // STREAM_VOZ_H
