#ifndef STREAM_PANTALLA_LINUX_H
#define STREAM_PANTALLA_LINUX_H

#include <cstddef>
#include <cstdint>

struct wl_display;
struct wl_registry;
struct wl_shm;
struct wl_output;
struct wl_buffer;
struct wl_shm_pool;
struct zwlr_screencopy_manager_v1;

// Copia la pantalla con el protocolo wlr-screencopy de Wayland (labwc, sway y otros). Usa una conexión propia,
// así puede correr en el hilo de video sin tocar la de Qt.
class Pantalla
{
public:
    ~Pantalla();
    bool abrir();
    bool copiar();                    // la pantalla de ahora. Falso: se cortó
    const uint8_t *datos() const { return m_datos; }
    uint32_t formato = 0;             // de wl_shm
    int ancho = 0, alto = 0, renglon = 0;
    bool alReves = false;

    // Uso interno
    wl_shm *m_shm = nullptr;
    wl_output *m_salida = nullptr;
    zwlr_screencopy_manager_v1 *m_copiadora = nullptr;
    int m_paso = 0;                   // 1 hay que dar la memoria, 2 copiada, -1 falló
    bool memoria();

private:
    void soltar();
    wl_display *m_display = nullptr;
    wl_registry *m_registro = nullptr;
    wl_buffer *m_buffer = nullptr;
    uint8_t *m_datos = nullptr;
    size_t m_largo = 0;
    int m_anchoHecho = 0, m_altoHecho = 0, m_renglonHecho = 0;
    uint32_t m_formatoHecho = 0;
};

#endif // STREAM_PANTALLA_LINUX_H
