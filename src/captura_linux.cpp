#include "captura.h"
#include "pantalla_linux.h"

#include <atomic>
#include <cstring>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#include "wlr-screencopy-client.h"

// ---------- Pantalla ----------

static void aparece(void *yo, wl_registry *r, uint32_t id, const char *que, uint32_t version)
{
    Pantalla *p = static_cast<Pantalla *>(yo);
    if (!std::strcmp(que, wl_shm_interface.name) && !p->m_shm)
        p->m_shm = static_cast<wl_shm *>(wl_registry_bind(r, id, &wl_shm_interface, 1));
    else if (!std::strcmp(que, wl_output_interface.name) && !p->m_salida)
        p->m_salida = static_cast<wl_output *>(wl_registry_bind(r, id, &wl_output_interface, 1));
    else if (!std::strcmp(que, zwlr_screencopy_manager_v1_interface.name) && !p->m_copiadora)
        p->m_copiadora = static_cast<zwlr_screencopy_manager_v1 *>(
            wl_registry_bind(r, id, &zwlr_screencopy_manager_v1_interface, version < 3 ? version : 3));
}
static void desaparece(void *, wl_registry *, uint32_t) {}
static const wl_registry_listener kRegistro = {aparece, desaparece};

static void medidas(void *yo, zwlr_screencopy_frame_v1 *c, uint32_t formato, uint32_t w, uint32_t h, uint32_t renglon)
{
    Pantalla *p = static_cast<Pantalla *>(yo);
    p->formato = formato;
    p->ancho = int(w);
    p->alto = int(h);
    p->renglon = int(renglon);
    if (zwlr_screencopy_manager_v1_get_version(p->m_copiadora) < 3)
        p->m_paso = 1;
    (void)c;
}
static void banderas(void *yo, zwlr_screencopy_frame_v1 *, uint32_t b)
{
    static_cast<Pantalla *>(yo)->alReves = b & ZWLR_SCREENCOPY_FRAME_V1_FLAGS_Y_INVERT;
}
static void lista(void *yo, zwlr_screencopy_frame_v1 *, uint32_t, uint32_t, uint32_t) { static_cast<Pantalla *>(yo)->m_paso = 2; }
static void fallo(void *yo, zwlr_screencopy_frame_v1 *) { static_cast<Pantalla *>(yo)->m_paso = -1; }
static void cambio(void *, zwlr_screencopy_frame_v1 *, uint32_t, uint32_t, uint32_t, uint32_t) {}
static void dmabuf(void *, zwlr_screencopy_frame_v1 *, uint32_t, uint32_t, uint32_t) {}
static void medidasListas(void *yo, zwlr_screencopy_frame_v1 *) { static_cast<Pantalla *>(yo)->m_paso = 1; }
static const zwlr_screencopy_frame_v1_listener kCuadro = {medidas, banderas, lista, fallo, cambio, dmabuf, medidasListas};

bool Pantalla::abrir()
{
    m_display = wl_display_connect(nullptr);
    if (!m_display)
        return false;
    m_registro = wl_display_get_registry(m_display);
    wl_registry_add_listener(m_registro, &kRegistro, this);
    return wl_display_roundtrip(m_display) >= 0 && m_shm && m_salida && m_copiadora;
}

void Pantalla::soltar()
{
    if (m_buffer)
        wl_buffer_destroy(m_buffer);
    if (m_datos)
        munmap(m_datos, m_largo);
    m_buffer = nullptr;
    m_datos = nullptr;
}

Pantalla::~Pantalla()
{
    if (!m_display)
        return;
    soltar();
    if (m_copiadora)
        zwlr_screencopy_manager_v1_destroy(m_copiadora);
    if (m_salida)
        wl_output_destroy(m_salida);
    if (m_shm)
        wl_shm_destroy(m_shm);
    wl_registry_destroy(m_registro);
    wl_display_disconnect(m_display);
}

bool Pantalla::memoria()
{
    if (m_buffer && ancho == m_anchoHecho && alto == m_altoHecho && renglon == m_renglonHecho && formato == m_formatoHecho)
        return true;
    soltar();
    m_largo = size_t(renglon) * size_t(alto);
    const int fd = memfd_create("runik-stream", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, off_t(m_largo)) < 0) {
        if (fd >= 0)
            close(fd);
        return false;
    }
    void *d = mmap(nullptr, m_largo, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (d == MAP_FAILED) {
        close(fd);
        return false;
    }
    m_datos = static_cast<uint8_t *>(d);
    wl_shm_pool *pozo = wl_shm_create_pool(m_shm, fd, int32_t(m_largo));
    m_buffer = wl_shm_pool_create_buffer(pozo, 0, ancho, alto, renglon, formato);
    wl_shm_pool_destroy(pozo);
    close(fd);
    m_anchoHecho = ancho;
    m_altoHecho = alto;
    m_renglonHecho = renglon;
    m_formatoHecho = formato;
    return true;
}

bool Pantalla::copiar()
{
    m_paso = 0;
    zwlr_screencopy_frame_v1 *c = zwlr_screencopy_manager_v1_capture_output(m_copiadora, 1, m_salida);
    zwlr_screencopy_frame_v1_add_listener(c, &kCuadro, this);
    bool pedido = false, bien = true;
    // Con la pantalla apagada el escritorio puede no contestar: no se espera para siempre
    for (int vueltas = 0; m_paso != 2 && m_paso != -1 && vueltas < 10;) {
        if (m_paso == 1 && !pedido) {
            if (!memoria())
                break;
            zwlr_screencopy_frame_v1_copy(c, m_buffer);
            pedido = true;
        }
        while (wl_display_prepare_read(m_display) != 0)
            wl_display_dispatch_pending(m_display);
        wl_display_flush(m_display);
        pollfd f{wl_display_get_fd(m_display), POLLIN, 0};
        if (poll(&f, 1, 50) > 0) {
            bien = wl_display_read_events(m_display) >= 0;
        } else {
            wl_display_cancel_read(m_display);
            ++vueltas;
        }
        if (!bien || wl_display_dispatch_pending(m_display) < 0) {
            bien = false;
            break;
        }
    }
    zwlr_screencopy_frame_v1_destroy(c);
    return bien;
}

// ---------- Captura ----------

static std::atomic_int s_estado{0};
static std::atomic_bool s_oculta{false};

static bool sePuede()
{
    Pantalla p;
    return p.abrir();
}

bool Captura::disponible()
{
    static const bool hay = sePuede();
    return hay;
}

void Captura::pedir()     // en Linux no hay cartel de permiso
{
    s_oculta = false;
    s_estado = sePuede() ? 2 : 3;
}

void Captura::terminar() { s_estado = 0; }
int Captura::estado() { return s_estado; }
QString Captura::error() { return QStringLiteral("Este escritorio no permite capturar la pantalla"); }
bool Captura::oculta() { return s_oculta; }
void Captura::ocultar(bool si) { s_oculta = si; }
