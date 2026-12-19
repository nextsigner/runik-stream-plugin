#ifndef STREAM_TRANSMISION_H
#define STREAM_TRANSMISION_H

#include "motor.h"

#include <QObject>
#include <QPointer>
#include <QTimer>

// Tipo QML "Transmision" (import runik.Stream): transmite la pantalla en vivo. Ver README.md
class Transmision : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString servidor MEMBER m_servidor NOTIFY ajustesChanged)
    Q_PROPERTY(QString clave MEMBER m_clave NOTIFY ajustesChanged)
    Q_PROPERTY(int ancho MEMBER m_ancho NOTIFY ajustesChanged)
    Q_PROPERTY(int alto MEMBER m_alto NOTIFY ajustesChanged)
    Q_PROPERTY(int cuadros MEMBER m_cuadros NOTIFY ajustesChanged)
    Q_PROPERTY(int kbps MEMBER m_kbps NOTIFY ajustesChanged)
    Q_PROPERTY(bool microfono READ microfono WRITE setMicrofono NOTIFY ajustesChanged)
    Q_PROPERTY(bool sonidoDelCelular READ sonidoDelCelular WRITE setSonidoDelCelular NOTIFY ajustesChanged)
    Q_PROPERTY(bool oculta READ oculta WRITE setOculta NOTIFY ocultaChanged)
    Q_PROPERTY(QString estado READ estado NOTIFY estadoChanged)
    Q_PROPERTY(bool activa READ activa NOTIFY estadoChanged)
    Q_PROPERTY(bool enVivo READ enVivo NOTIFY estadoChanged)
    Q_PROPERTY(int segundos READ segundos NOTIFY medidaChanged)
    Q_PROPERTY(int kbpsReales READ kbpsReales NOTIFY medidaChanged)
    Q_PROPERTY(int perdidos READ perdidos NOTIFY medidaChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool disponible READ disponible CONSTANT)

public:
    explicit Transmision(QObject *parent = nullptr);
    ~Transmision() override;

    bool microfono() const { return m_microfono; }
    void setMicrofono(bool v);
    bool sonidoDelCelular() const { return m_sonido; }
    void setSonidoDelCelular(bool v);
    bool oculta() const { return m_oculta; }
    void setOculta(bool v);
    QString estado() const { return m_estado; }
    bool activa() const { return m_estado != QLatin1String("detenida"); }
    bool enVivo() const { return m_estado == QLatin1String("en vivo"); }
    int segundos() const { return m_segundos; }
    int kbpsReales() const { return m_kbpsReales; }
    int perdidos() const { return m_perdidos; }
    QString error() const { return m_error; }
    bool disponible() const;

    Q_INVOKABLE bool iniciar();
    Q_INVOKABLE void detener();

signals:
    void ajustesChanged();
    void ocultaChanged();
    void estadoChanged();
    void medidaChanged();
    void errorChanged();
    void iniciada();                          // ya está en vivo
    void terminada(const QString &error);     // error vacío si fue a pedido
    void aviso(const QString &texto);         // algo no salió, pero sigue

private:
    void ponerEstado(const QString &e);
    void ponerError(const QString &e);
    void pedirCaptura();
    void mirarCaptura();
    void empezar();
    void cerrar(const QString &error);

    QString m_servidor, m_clave;
    int m_ancho = 720, m_alto = 1280, m_cuadros = 30, m_kbps = 2500;
    bool m_microfono = true, m_sonido = true, m_oculta = false;
    QString m_estado = QStringLiteral("detenida");
    QString m_error;
    int m_segundos = 0, m_kbpsReales = 0, m_perdidos = 0;
    bool m_empezo = false;    // ya avisó iniciada()
    int m_intento = 0;        // para no atender respuestas de una anterior
    Ajustes m_ajustes;
    QTimer m_reloj;
    QPointer<Motor> m_motor;
};

#endif // STREAM_TRANSMISION_H
