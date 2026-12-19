#ifndef STREAM_MOTOR_H
#define STREAM_MOTOR_H

#include "cola.h"

#include <QMutex>
#include <QString>
#include <QThread>

#include <atomic>

// Clase de Runik con la parte de Android de la captura
extern const char kClaseCaptura[];

struct Ajustes
{
    Destino destino;
    std::string clave;
    int ancho = 720;
    int alto = 1280;
    int cuadros = 30;
    int kbps = 2500;
};

// Una transmisión en marcha: este hilo se conecta y manda, y otros dos, adentro, codifican el video y el
// audio. Empieza con la captura ya permitida y la termina al salir.
class Motor : public QThread
{
    Q_OBJECT

public:
    enum Etapa { Conectando, EnVivo, Reconectando };

    Motor(const Ajustes &a, bool microfono, bool sonido);

    void detener() { m_fin = true; }   // no espera: avisa con finished()

    // Se pueden cambiar mientras transmite
    std::atomic_bool microfono;
    std::atomic_bool sonido;

    // Para los hilos de video y audio
    const Ajustes ajustes;
    Cola cola;
    std::atomic_int kbps;
    std::atomic_bool pedirCompleto{false};
    bool termina() const { return m_fin; }
    qint64 reloj() const;                    // microsegundos desde que empezó
    void ponerInicio(bool video, Bytes datos);
    void romper(const QString &error);       // algo falló y no se puede seguir
    void avisar(const QString &texto) { emit aviso(texto); }

    static constexpr int kMuestras = 44100;
    static constexpr int kKbpsAudio = 128;

signals:
    void etapa(int e);
    void medida(int segundos, int kbps, int perdidos);
    void aviso(const QString &texto);
    void terminada(const QString &error);    // vacío si fue a pedido

protected:
    void run() override;

private:
    QString transmitir(bool *llegoAVivo, bool *rechazado);
    void regular(qint64 atraso);

    std::atomic_bool m_fin{false};
    const qint64 m_inicio;
    QMutex m_llave;
    Bytes m_inicioVideo, m_inicioAudio;
    QString m_error;
    int m_bien = 0;
    qint64 m_primerVivo = -1;
};

void hiloVideo(Motor *m);
void hiloAudio(Motor *m);

#endif // STREAM_MOTOR_H
