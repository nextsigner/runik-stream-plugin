#include "video.h"
#include "flv.h"
#include "fuente.h"
#include "motor.h"

#include <EGL/eglext.h>
#include <GLES2/gl2ext.h>
#include <QJniEnvironment>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <android/surface_texture_jni.h>

#include <chrono>
#include <thread>

Video::~Video()
{
    if (m_puerta) {
        m->ajustes.puente->poner(nullptr);     // espera si justo se está copiando un cuadro
        ANativeWindow_release(m_puerta);
    }
    if (m_codec)
        AMediaCodec_stop(m_codec);
    if (m_entra)
        ASurfaceTexture_release(m_entra);
    if (m_superficie.isValid())
        m_superficie.callMethod<void>("release");
    if (m_objeto.isValid())
        m_objeto.callMethod<void>("release");
    if (m_egl != EGL_NO_DISPLAY) {
        // Sin eglTerminate: la pantalla EGL es la misma que usa Qt
        eglMakeCurrent(m_egl, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (m_sale != EGL_NO_SURFACE)
            eglDestroySurface(m_egl, m_sale);
        if (m_contexto != EGL_NO_CONTEXT)
            eglDestroyContext(m_egl, m_contexto);
        eglReleaseThread();
    }
    if (m_ventana)
        ANativeWindow_release(m_ventana);
    if (m_codec)
        AMediaCodec_delete(m_codec);
}

bool Video::crearCodificador(bool constante)
{
    m_codec = AMediaCodec_createEncoderByType("video/avc");
    if (!m_codec)
        return false;
    AMediaFormat *f = AMediaFormat_new();
    AMediaFormat_setString(f, "mime", "video/avc");
    AMediaFormat_setInt32(f, "width", m->ajustes.ancho);
    AMediaFormat_setInt32(f, "height", m->ajustes.alto);
    AMediaFormat_setInt32(f, "color-format", 0x7f000789);   // viene de una superficie
    AMediaFormat_setInt32(f, "bitrate", m->ajustes.kbps * 1000);
    AMediaFormat_setInt32(f, "frame-rate", m->ajustes.cuadros);
    AMediaFormat_setInt32(f, "i-frame-interval", 2);
    if (constante)
        AMediaFormat_setInt32(f, "bitrate-mode", 2);        // CBR
    bool ok = AMediaCodec_configure(m_codec, f, nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE) == AMEDIA_OK
              && AMediaCodec_createInputSurface(m_codec, &m_ventana) == AMEDIA_OK
              && AMediaCodec_start(m_codec) == AMEDIA_OK;
    AMediaFormat_delete(f);
    if (!ok) {
        if (m_ventana)
            ANativeWindow_release(m_ventana);
        m_ventana = nullptr;
        AMediaCodec_delete(m_codec);
        m_codec = nullptr;
    }
    return ok;
}

static GLuint sombreador(GLenum tipo, const char *texto)
{
    const GLuint s = glCreateShader(tipo);
    glShaderSource(s, 1, &texto, nullptr);
    glCompileShader(s);
    return s;
}

bool Video::crearGl()
{
    m_egl = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (m_egl == EGL_NO_DISPLAY || !eglInitialize(m_egl, nullptr, nullptr))
        return false;
    const EGLint pido[] = {EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
                           EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
                           EGL_RECORDABLE_ANDROID, 1, EGL_NONE};
    EGLConfig config;
    EGLint cuantas = 0;
    if (!eglChooseConfig(m_egl, pido, &config, 1, &cuantas) || cuantas < 1)
        return false;
    const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    eglBindAPI(EGL_OPENGL_ES_API);
    m_contexto = eglCreateContext(m_egl, config, EGL_NO_CONTEXT, version);
    m_sale = eglCreateWindowSurface(m_egl, config, m_ventana, nullptr);
    if (m_contexto == EGL_NO_CONTEXT || m_sale == EGL_NO_SURFACE || !eglMakeCurrent(m_egl, m_sale, m_sale, m_contexto))
        return false;

    m_programa = glCreateProgram();
    glAttachShader(m_programa, sombreador(GL_VERTEX_SHADER,
        "attribute vec2 p; uniform mat4 m; varying vec2 t;"
        "void main() { gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); t = (m * vec4(p, 0.0, 1.0)).xy; }"));
    glAttachShader(m_programa, sombreador(GL_FRAGMENT_SHADER,
        "#extension GL_OES_EGL_image_external : require\n"
        "precision mediump float; varying vec2 t; uniform samplerExternalOES s;"
        "void main() { gl_FragColor = vec4(texture2D(s, t).rgb, 1.0); }"));
    glBindAttribLocation(m_programa, 0, "p");
    glLinkProgram(m_programa);
    GLint ok = 0;
    glGetProgramiv(m_programa, GL_LINK_STATUS, &ok);
    if (!ok)
        return false;
    m_matriz = glGetUniformLocation(m_programa, "m");

    glGenTextures(1, &m_textura);
    glBindTexture(GL_TEXTURE_EXTERNAL_OES, m_textura);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return true;
}

QString Video::preparar()
{
    if (!crearCodificador(true) && !crearCodificador(false))
        return QStringLiteral("Este equipo no puede codificar el video con esa calidad. Probá con una menor");
    if (!crearGl())
        return QStringLiteral("No se pudo preparar la imagen");

    m_objeto = QJniObject("android/graphics/SurfaceTexture", "(I)V", jint(m_textura));
    if (!m_objeto.isValid())
        return QStringLiteral("No se pudo preparar la imagen");
    m_objeto.callMethod<void>("setDefaultBufferSize", "(II)V", jint(m->ajustes.ancho), jint(m->ajustes.alto));
    QJniEnvironment env;
    m_entra = ASurfaceTexture_fromSurfaceTexture(env.jniEnv(), m_objeto.object());
    m_superficie = QJniObject("android/view/Surface", "(Landroid/graphics/SurfaceTexture;)V", m_objeto.object());
    if (!m_entra || !m_superficie.isValid())
        return QStringLiteral("No se pudo preparar la imagen");
    if (m->ajustes.puente) {
        m_puerta = ANativeWindow_fromSurface(env.jniEnv(), m_superficie.object());
        if (!m_puerta)
            return QStringLiteral("No se pudo preparar la imagen");
        m->ajustes.puente->poner(m_puerta);
        return QString();
    }
    const QJniObject e = QJniObject::callStaticObjectMethod(
        kClaseCaptura, "mostrar", "(Landroid/view/Surface;III)Ljava/lang/String;", m_superficie.object(),
        jint(m->ajustes.ancho), jint(m->ajustes.alto), jint(320));
    return e.isValid() ? e.toString() : QString();
}

bool Video::cuadro(bool oculta)
{
    // Siempre se toma lo último, aunque no se muestre, para no frenar la captura.
    // Si no hubo cambios queda la imagen anterior.
    ASurfaceTexture_updateTexImage(m_entra);
    glViewport(0, 0, m->ajustes.ancho, m->ajustes.alto);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    if (!oculta) {
        static const GLfloat esquinas[] = {0, 0, 1, 0, 0, 1, 1, 1};
        float matriz[16];
        ASurfaceTexture_getTransformMatrix(m_entra, matriz);
        glUseProgram(m_programa);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES, m_textura);
        glUniformMatrix4fv(m_matriz, 1, GL_FALSE, matriz);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, esquinas);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    static const auto ponerHora = reinterpret_cast<PFNEGLPRESENTATIONTIMEANDROIDPROC>(
        eglGetProcAddress("eglPresentationTimeANDROID"));
    if (ponerHora)
        ponerHora(m_egl, m_sale, m->reloj() * 1000);
    return eglSwapBuffers(m_egl, m_sale);
}

bool Video::sacar()
{
    for (;;) {
        AMediaCodecBufferInfo info;
        const ssize_t i = AMediaCodec_dequeueOutputBuffer(m_codec, &info, 0);
        if (i == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED || i == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED)
            continue;
        if (i < 0)
            return i == AMEDIACODEC_INFO_TRY_AGAIN_LATER;
        size_t total = 0;
        const uint8_t *d = AMediaCodec_getOutputBuffer(m_codec, size_t(i), &total);
        if (d && info.size > 0) {
            d += info.offset;
            const size_t n = size_t(info.size);
            if (!m_hayInicio || (info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG)) {
                Bytes inicio = Flv::inicioVideo(d, n);
                if (!inicio.empty()) {
                    m_hayInicio = true;
                    m->ponerInicio(true, std::move(inicio));
                }
            }
            if (m_hayInicio && !(info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG)) {
                Pieza p;
                p.video = true;
                for (const auto &u : Flv::unidades(d, n))
                    p.completo = p.completo || (u.first[0] & 31) == 5;
                p.ms = info.presentationTimeUs / 1000;
                p.datos = Flv::video(d, n, p.completo);
                if (m->cola.poner(std::move(p)))
                    m->pedirCompleto = true;
            }
        }
        AMediaCodec_releaseOutputBuffer(m_codec, size_t(i), false);
    }
}

static void parametro(AMediaCodec *c, const char *nombre, int valor)
{
    AMediaFormat *f = AMediaFormat_new();
    AMediaFormat_setInt32(f, nombre, valor);
    AMediaCodec_setParameters(c, f);
    AMediaFormat_delete(f);
}

void Video::ajustar(int kbps) { parametro(m_codec, "video-bitrate", kbps * 1000); }
void Video::completo() { parametro(m_codec, "request-sync", 0); }

void hiloVideo(Motor *m)
{
    QJniEnvironment env;   // mantiene el hilo unido a Java hasta el final
    Video v(m);
    const QString e = v.preparar();
    if (!e.isEmpty()) {
        m->romper(e);
        return;
    }
    const auto paso = std::chrono::microseconds(1000000 / m->ajustes.cuadros);
    auto sigue = std::chrono::steady_clock::now();
    int kbps = m->kbps;
    bool oculta = false;
    for (int n = 0; !m->termina(); ++n) {
        if (m->kbps != kbps) {
            kbps = m->kbps;
            v.ajustar(kbps);
        }
        if (m->pedirCompleto.exchange(false))
            v.completo();
        oculta = !m->ajustes.puente && QJniObject::callStaticMethod<jboolean>(kClaseCaptura, "oculta", "()Z");
        if (!v.cuadro(oculta) || !v.sacar()) {
            m->romper(QStringLiteral("Falló la codificación del video"));
            return;
        }
        sigue += paso;
        const auto ahora = std::chrono::steady_clock::now();
        if (sigue < ahora - std::chrono::milliseconds(200))   // se atrasó: no intenta recuperar todo
            sigue = ahora;
        std::this_thread::sleep_until(sigue);
    }
}
