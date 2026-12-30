#ifndef STREAM_VIDEO_H
#define STREAM_VIDEO_H

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <QJniObject>
#include <QString>
#include <android/surface_texture.h>
#include <media/NdkMediaCodec.h>

class Motor;

// Pantalla -> textura -> codificador H.264. El paso por OpenGL mantiene los cuadros por segundo aunque la
// pantalla esté quieta (Android solo avisa los cambios) y permite ocultarla.
class Video
{
public:
    explicit Video(Motor *m) : m(m) {}
    ~Video();
    QString preparar();              // devuelve el error, o vacío
    bool cuadro(bool oculta);
    bool sacar();                    // pasa a la cola lo que ya está codificado
    void ajustar(int kbps);
    void completo();

private:
    bool crearCodificador(bool constante);
    bool crearGl();

    Motor *m;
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
    bool m_hayInicio = false;
};

#endif // STREAM_VIDEO_H
