#ifndef STREAM_GRABACION_H
#define STREAM_GRABACION_H

#include "fuente.h"
#include "motor.h"
#include "voz.h"

#include <QObject>
#include <QPointer>
#include <QTimer>

// Tipo QML "Grabacion" (import runik.Stream): graba la pantalla en un .mp4 de Descargas, con voz. Ver README.md
class Grabacion : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int ancho MEMBER m_ancho NOTIFY ajustesChanged)
    Q_PROPERTY(int alto MEMBER m_alto NOTIFY ajustesChanged)
    Q_PROPERTY(int cuadros MEMBER m_cuadros NOTIFY ajustesChanged)
    Q_PROPERTY(int kbps MEMBER m_kbps NOTIFY ajustesChanged)
    Q_PROPERTY(QString idioma MEMBER m_idioma NOTIFY ajustesChanged)
    Q_PROPERTY(qreal velocidad MEMBER m_velocidad NOTIFY ajustesChanged)
    Q_PROPERTY(QString estado READ estado NOTIFY estadoChanged)
    Q_PROPERTY(bool activa READ activa NOTIFY estadoChanged)
    Q_PROPERTY(int segundos READ segundos NOTIFY segundosChanged)
    Q_PROPERTY(QString archivo READ archivo NOTIFY archivoChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool disponible READ disponible CONSTANT)

public:
    explicit Grabacion(QObject *parent = nullptr);
    ~Grabacion() override;

    QString estado() const { return m_estado; }
    bool activa() const { return m_estado != QLatin1String("detenida"); }
    int segundos() const { return m_segundos; }
    QString archivo() const { return m_archivo; }
    QString error() const { return m_error; }
    bool disponible() const;

    Q_INVOKABLE void prepararVoz(const QStringList &textos);
    Q_INVOKABLE int duracion(int i) const { return m_voz.duracion(i); }
    Q_INVOKABLE void decir(int i);
    Q_INVOKABLE void callar();
    Q_INVOKABLE bool iniciar(const QString &nombre);
    // Graba solo la ventana de Runik, sin capturar la pantalla: no pide permiso, y anda en una TV o un escritorio.
    // ventana: la Window de la app. x, y, ancho y alto: qué parte de ella, de 0 a 1.
    Q_INVOKABLE bool iniciarVentana(const QString &nombre, QObject *ventana, qreal x = 0, qreal y = 0,
                                    qreal ancho = 1, qreal alto = 1);
    Q_INVOKABLE void detener();       // guarda lo grabado
    Q_INVOKABLE void cancelar();      // lo descarta

signals:
    void ajustesChanged();
    void estadoChanged();
    void segundosChanged();
    void archivoChanged();
    void errorChanged();
    void vozLista(const QString &error);
    void dicho(int i);                // terminó la frase
    void iniciada();                  // ya está grabando
    void terminada(const QString &archivo, const QString &error);

private:
    bool preparar(const QString &nombre);
    void ponerEstado(const QString &e);
    void ponerError(const QString &e);
    void mirarCaptura();
    void empezar();
    void cerrar(const QString &error);

    int m_ancho = 1080, m_alto = 1920, m_cuadros = 30, m_kbps = 8000;
    QString m_idioma = QStringLiteral("es_AR");
    qreal m_velocidad = 0;
    QString m_estado = QStringLiteral("detenida");
    QString m_archivo, m_error;
    int m_segundos = 0;
    int m_intento = 0;                // para no atender respuestas de una anterior
    bool m_descartar = false;
    int m_diciendo = -1;
    Ajustes m_ajustes;
    Voz m_voz;
    QTimer m_reloj, m_finFrase;
    QPointer<Motor> m_motor;
    std::unique_ptr<Fuente> m_fuente;
};

#endif // STREAM_GRABACION_H
