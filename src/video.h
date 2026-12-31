#ifndef STREAM_VIDEO_H
#define STREAM_VIDEO_H

#include <QString>
#include <memory>

class Motor;

#ifdef Q_OS_ANDROID
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <QJniObject>
#include <QString>
#include <android/surface_texture.h>
#include <media/NdkMediaCodec.h>
#else
#include "pantalla_linux.h"
struct AVCodecContext;
struct AVFrame;
struct AVPacket;
struct SwsContext;
#endif

// Pantalla -> textura -> codificador H.264. El paso por OpenGL mantiene los cuadros por segundo aunque la
// pantalla esté quieta (Android solo avisa los cambios) y permite ocultarla.
class Video
{
public:
#ifdef Q_OS_ANDROID
    explicit Video(Motor *m) : m(m) {}
#else
    explicit Video(Motor *motor);
#endif
    ~Video();
    QString preparar();              // devuelve el error, o vacío
    bool cuadro(bool oculta);
    bool sacar();                    // pasa a la cola lo que ya está codificado
    void ajustar(int kbps);
    void completo();

private:
    Motor *m;
    bool m_hayInicio = false;
#ifdef Q_OS_ANDROID
    bool crearCodificador(bool constante);
    bool crearGl();

    AMediaCodec *m_codec = nullptr;
    ANativeWindow *m_ventana = nullptr;
    ANativeWindow *m_puerta = nullptr;       // por donde entra la imagen de la ventana de Runik
    EGLDisplay m_egl = EGL_NO_DISPLAY;
    EGLContext m_contexto = EGL_NO_CONTEXT;
    EGLSurface m_sale = EGL_NO_SURFACE;
    GLuint m_programa = 0, m_textura = 0;
    GLint m_matriz = -1;
    QJniObject m_objeto, m_superficie;       // SurfaceTexture y Surface
    ASurfaceTexture *m_entra = nullptr;
#else
    void negro();
    void dibujar(const uint8_t *d, int formato, int w, int h, int renglon, bool alReves);

    AVCodecContext *m_codec = nullptr;
    AVFrame *m_cuadro = nullptr;
    AVPacket *m_paquete = nullptr;
    SwsContext *m_escala = nullptr;
    std::unique_ptr<Pantalla> m_pantalla;
    int64_t m_ultimo = -1;
    bool m_completo = false;
#endif
};

#endif // STREAM_VIDEO_H
