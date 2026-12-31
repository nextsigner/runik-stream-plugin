#ifndef STREAM_FUENTE_H
#define STREAM_FUENTE_H

#include <QMetaObject>
#include <QMutex>
#include <QPointer>
#include <QQuickWindow>
#include <QRectF>
#include <QRunnable>
#include <QTimer>

#include <QElapsedTimer>
#include <memory>
#include <vector>

struct ANativeWindow;

// La imagen de la propia ventana de Runik, para grabar sin capturar la pantalla del celular: no pide permiso, no
// salen notificaciones y anda igual si la ventana está en una TV o en un escritorio de Android.
//
// Tres hilos: el principal pide cuadros a Qt; el que dibuja la ventana copia cada cuadro terminado; y el de video
// (video.cpp) lo recibe por la misma superficie por donde llega la captura de la pantalla.
struct Puente
{
    QMutex llave;                        // protege todo lo que sigue
#ifdef Q_OS_ANDROID
    ANativeWindow *destino = nullptr;    // la superficie de video.cpp, mientras existe
    QRectF area{0, 0, 1, 1};             // qué parte de la ventana, de 0 a 1 desde arriba a la izquierda

    // Solo los usa el hilo que dibuja
    ANativeWindow *abierto = nullptr;
    void *superficie = nullptr;          // EGLSurface
    unsigned programa = 0, textura = 0, marco = 0;
    int ancho = 0, alto = 0, parte = -1;

    void poner(ANativeWindow *v);        // nullptr: ya no hay
    void copiar(QQuickWindow *w);        // en el hilo que dibuja, con el cuadro terminado
    void soltar();                       // en el hilo que dibuja

private:
    void copiarGl();
#else
    QRectF area{0, 0, 1, 1};
    std::vector<uint8_t> imagen;         // RGBA, de abajo para arriba
    int ancho = 0, alto = 0, cadaMs = 30;
    bool nuevo = false, activo = false;
    QElapsedTimer reloj;

    // Solo los usa el hilo que dibuja
    unsigned pintura = 0, marco = 0;
    int anchoVentana = 0, altoVentana = 0;

    void activar(bool si);
    void copiar(QQuickWindow *w);
    void soltar();

private:
    void copiarGl(QQuickWindow *v);
#endif
};

class Fuente : public QObject
{
public:
    Fuente(QQuickWindow *ventana, const QRectF &area, int cuadros);
    ~Fuente() override;
    std::shared_ptr<Puente> puente() const { return m_puente; }

private:
    QPointer<QQuickWindow> m_ventana;
    std::shared_ptr<Puente> m_puente;
    QTimer m_reloj;
    QMetaObject::Connection m_dibujo, m_cierre;
};

#endif // STREAM_FUENTE_H
