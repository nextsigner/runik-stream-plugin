#include "fuente.h"

#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>

#include <algorithm>

// La imagen de la ventana en Linux: se lee de OpenGL a la memoria, en el hilo que dibuja

Fuente::Fuente(QQuickWindow *ventana, const QRectF &area, int cuadros)
    : m_ventana(ventana), m_puente(std::make_shared<Puente>())
{
    m_puente->area = area;
    m_puente->cadaMs = 900 / cuadros;
    const auto p = m_puente;
    m_dibujo = QObject::connect(ventana, &QQuickWindow::afterRendering, ventana,
                                [p, ventana]() { p->copiar(ventana); }, Qt::DirectConnection);
    m_cierre = QObject::connect(ventana, &QQuickWindow::sceneGraphInvalidated, ventana,
                                [p]() { p->soltar(); }, Qt::DirectConnection);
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
    const auto p = m_puente;
    m_ventana->scheduleRenderJob(QRunnable::create([p]() { p->soltar(); }), QQuickWindow::AfterRenderingStage);
    m_ventana->update();
}

void Puente::activar(bool si)
{
    QMutexLocker l(&llave);
    activo = si;
}

void Puente::copiar(QQuickWindow *w)
{
    QMutexLocker l(&llave);
    if (!activo || (reloj.isValid() && reloj.elapsed() < cadaMs))
        return;
    reloj.start();
    w->beginExternalCommands();
    copiarGl(w);
    w->endExternalCommands();
}

void Puente::copiarGl(QQuickWindow *v)
{
    QOpenGLContext *c = QOpenGLContext::currentContext();
    if (!c)
        return;
    QOpenGLExtraFunctions *f = c->extraFunctions();
    const GLuint pantalla = c->defaultFramebufferObject();
    const int w = int(v->width() * v->effectiveDevicePixelRatio()), h = int(v->height() * v->effectiveDevicePixelRatio());
    if (w < 2 || h < 2)
        return;
    // La ventana puede usar varias muestras por punto: primero se pasa a un marco común
    if (!pintura || anchoVentana != w || altoVentana != h) {
        if (!pintura)
            f->glGenRenderbuffers(1, &pintura);
        if (!marco)
            f->glGenFramebuffers(1, &marco);
        f->glBindRenderbuffer(GL_RENDERBUFFER, pintura);
        // Tiene que ser el mismo formato que el de la ventana
        f->glRenderbufferStorage(GL_RENDERBUFFER, c->format().alphaBufferSize() > 0 ? GL_RGBA8 : GL_RGB8, w, h);
        f->glBindRenderbuffer(GL_RENDERBUFFER, 0);
        f->glBindFramebuffer(GL_FRAMEBUFFER, marco);
        f->glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, pintura);
        anchoVentana = w;
        altoVentana = h;
    }
    f->glDisable(GL_SCISSOR_TEST);
    f->glBindFramebuffer(GL_READ_FRAMEBUFFER, pantalla);
    f->glBindFramebuffer(GL_DRAW_FRAMEBUFFER, marco);
    f->glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    f->glBindFramebuffer(GL_READ_FRAMEBUFFER, marco);
    // En OpenGL la vertical empieza abajo
    const int x = std::clamp(int(area.x() * w), 0, w - 2), y = std::clamp(int((1 - area.y() - area.height()) * h), 0, h - 2);
    ancho = std::clamp(int(area.width() * w), 2, w - x);
    alto = std::clamp(int(area.height() * h), 2, h - y);
    imagen.resize(size_t(ancho) * size_t(alto) * 4);
    f->glPixelStorei(GL_PACK_ALIGNMENT, 4);
    f->glReadPixels(x, y, ancho, alto, GL_RGBA, GL_UNSIGNED_BYTE, imagen.data());
    f->glBindFramebuffer(GL_FRAMEBUFFER, pantalla);
    nuevo = true;
}

void Puente::soltar()
{
    QMutexLocker l(&llave);
    if (QOpenGLContext *c = QOpenGLContext::currentContext()) {
        if (pintura)
            c->extraFunctions()->glDeleteRenderbuffers(1, &pintura);
        if (marco)
            c->extraFunctions()->glDeleteFramebuffers(1, &marco);
    }
    pintura = marco = 0;
    anchoVentana = altoVentana = 0;
    activo = false;
}
