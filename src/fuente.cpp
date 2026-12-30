#include "fuente.h"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/native_window.h>

Fuente::Fuente(QQuickWindow *ventana, const QRectF &area, int cuadros)
    : m_ventana(ventana), m_puente(std::make_shared<Puente>())
{
    m_puente->area = area;
    const auto p = m_puente;
    // Directas: corren en el hilo que dibuja, con su contexto de OpenGL
    m_dibujo = QObject::connect(ventana, &QQuickWindow::afterRendering, ventana,
                                [p, ventana]() { p->copiar(ventana); }, Qt::DirectConnection);
    m_cierre = QObject::connect(ventana, &QQuickWindow::sceneGraphInvalidated, ventana,
                                [p]() { p->soltar(); }, Qt::DirectConnection);
    // Qt solo dibuja cuando algo cambia, y acá hace falta un cuadro tras otro
    m_reloj.setTimerType(Qt::PreciseTimer);
    QObject::connect(&m_reloj, &QTimer::timeout, this, [this]() {
        if (m_ventana)
            m_ventana->update();
    });
    m_reloj.start(1000 / cuadros);
}

Fuente::~Fuente()
{
    QObject::disconnect(m_dibujo);
    QObject::disconnect(m_cierre);
    if (!m_ventana)
        return;
    // Lo de OpenGL se borra en el hilo que lo creó, en el próximo cuadro
    const auto p = m_puente;
    class Limpiar : public QRunnable
    {
    public:
        explicit Limpiar(std::shared_ptr<Puente> p) : p(std::move(p)) {}
        void run() override { p->soltar(); }
        std::shared_ptr<Puente> p;
    };
    m_ventana->scheduleRenderJob(new Limpiar(p), QQuickWindow::AfterRenderingStage);
    m_ventana->update();
}

void Puente::poner(ANativeWindow *v)
{
    QMutexLocker l(&llave);
    destino = v;
}

void Puente::copiar(QQuickWindow *w)
{
    QMutexLocker l(&llave);
    if (!destino && !superficie)
        return;
    // Esto además hace que Qt termine de mandar a OpenGL lo que tenía anotado
    w->beginExternalCommands();
    copiarGl();
    w->endExternalCommands();
}

static GLuint sombreador(GLenum tipo, const char *texto)
{
    const GLuint s = glCreateShader(tipo);
    glShaderSource(s, 1, &texto, nullptr);
    glCompileShader(s);
    return s;
}

// La configuración con la que Qt creó la superficie de la ventana
static bool configDe(EGLDisplay egl, EGLSurface s, EGLConfig *config)
{
    EGLint numero = 0, cuantas = 0;
    eglQuerySurface(egl, s, EGL_CONFIG_ID, &numero);
    const EGLint pido[] = {EGL_CONFIG_ID, numero, EGL_NONE};
    return eglChooseConfig(egl, pido, config, 1, &cuantas) && cuantas > 0;
}

void Puente::copiarGl()
{
    const EGLDisplay egl = eglGetCurrentDisplay();
    const EGLContext contexto = eglGetCurrentContext();
    const EGLSurface pantalla = eglGetCurrentSurface(EGL_DRAW);
    const EGLSurface lee = eglGetCurrentSurface(EGL_READ);
    if (egl == EGL_NO_DISPLAY || contexto == EGL_NO_CONTEXT || pantalla == EGL_NO_SURFACE)
        return;

    if (superficie && abierto != destino) {
        eglDestroySurface(egl, EGLSurface(superficie));
        superficie = nullptr;
        abierto = nullptr;
    }
    if (!destino)
        return;

    EGLint w = 0, h = 0, alfa = 0;
    eglQuerySurface(egl, pantalla, EGL_WIDTH, &w);
    eglQuerySurface(egl, pantalla, EGL_HEIGHT, &h);
    if (w < 1 || h < 1)
        return;
    if (!superficie) {
        // La misma configuración que usa Qt: así su contexto puede dibujar ahí
        EGLConfig config = nullptr;
        if (!configDe(egl, pantalla, &config))
            return;
        const EGLSurface s = eglCreateWindowSurface(egl, config, destino, nullptr);
        if (s == EGL_NO_SURFACE)
            return;
        superficie = s;
        abierto = destino;
    }

    // 1. El cuadro terminado, a una textura. La ventana usa varias muestras por punto y no se puede leer directo.
    if (!textura || ancho != w || alto != h) {
        if (!textura)
            glGenTextures(1, &textura);
        if (!marco)
            glGenFramebuffers(1, &marco);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, textura);
        EGLConfig config = nullptr;
        if (configDe(egl, pantalla, &config))
            eglGetConfigAttrib(egl, config, EGL_ALPHA_SIZE, &alfa);
        // Tiene que ser el mismo formato que el de la ventana
        if (alfa > 0)
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        else
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, marco);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textura, 0);
        ancho = w;
        alto = h;
    }
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, marco);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    if (!programa) {
        programa = glCreateProgram();
        glAttachShader(programa, sombreador(GL_VERTEX_SHADER,
            "attribute vec2 p; uniform vec4 a; varying vec2 t;"
            "void main() { gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); t = a.xy + p * a.zw; }"));
        glAttachShader(programa, sombreador(GL_FRAGMENT_SHADER,
            "precision mediump float; varying highp vec2 t; uniform sampler2D s;"
            "void main() { gl_FragColor = vec4(texture2D(s, t).rgb, 1.0); }"));
        glBindAttribLocation(programa, 0, "p");
        glLinkProgram(programa);
        parte = glGetUniformLocation(programa, "a");
    }

    // 2. La parte pedida de esa textura, a la superficie del video
    const EGLSurface s = EGLSurface(superficie);
    if (eglMakeCurrent(egl, s, s, contexto)) {
        EGLint sw = 0, sh = 0;
        eglQuerySurface(egl, s, EGL_WIDTH, &sw);
        eglQuerySurface(egl, s, EGL_HEIGHT, &sh);
        eglSwapInterval(egl, 0);             // que el video nunca frene a la ventana
        static const GLfloat esquinas[] = {0, 0, 1, 0, 0, 1, 1, 1};
        glViewport(0, 0, sw, sh);
        glDisable(GL_BLEND);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_STENCIL_TEST);
        glDisable(GL_CULL_FACE);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glUseProgram(programa);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, textura);
        // En OpenGL la vertical empieza abajo
        glUniform4f(parte, GLfloat(area.x()), GLfloat(1.0 - area.y() - area.height()),
                    GLfloat(area.width()), GLfloat(area.height()));
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, esquinas);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDisableVertexAttribArray(0);
        eglSwapBuffers(egl, s);
    }
    eglMakeCurrent(egl, pantalla, lee, contexto);
    glUseProgram(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Puente::soltar()
{
    QMutexLocker l(&llave);
    const EGLDisplay egl = eglGetCurrentDisplay();
    if (egl != EGL_NO_DISPLAY) {
        if (superficie)
            eglDestroySurface(egl, EGLSurface(superficie));
        if (programa)
            glDeleteProgram(programa);
        if (textura)
            glDeleteTextures(1, &textura);
        if (marco)
            glDeleteFramebuffers(1, &marco);
    }
    superficie = nullptr;
    abierto = nullptr;
    destino = nullptr;
    programa = textura = marco = 0;
    ancho = alto = 0;
}
