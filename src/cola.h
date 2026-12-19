#ifndef STREAM_COLA_H
#define STREAM_COLA_H

#include "rtmp.h"

#include <condition_variable>
#include <deque>
#include <mutex>

// Lo codificado que espera para salir. Si internet no alcanza, tira video viejo en vez de atrasarse.
struct Pieza
{
    bool video = false;
    bool completo = false;   // cuadro completo: desde ahí se puede empezar a ver
    int64_t ms = 0;
    Bytes datos;
};

class Cola
{
public:
    static constexpr int64_t kMaximo = 2500;   // ms de atraso

    // Devuelve verdadero si hace falta pedirle al codificador un cuadro completo
    bool poner(Pieza p)
    {
        std::lock_guard<std::mutex> l(m_llave);
        if (!m_abierta)
            return false;
        if (p.video) {
            if (m_esperaCompleto && !p.completo) {
                ++m_perdidos;
                return false;
            }
            if (!p.completo && atrasoSinLlave(p.ms) > kMaximo) {
                for (size_t i = 0; i < m_piezas.size();) {
                    if (m_piezas[i].video) {
                        m_piezas.erase(m_piezas.begin() + long(i));
                        ++m_perdidos;
                    } else {
                        ++i;
                    }
                }
                ++m_perdidos;
                m_esperaCompleto = true;
                return true;
            }
            m_esperaCompleto = false;
        } else if (m_esperaCompleto && m_piezas.empty() && !m_hubo) {
            return false;   // el audio empieza junto con la primera imagen
        }
        m_hubo = true;
        m_piezas.push_back(std::move(p));
        // Si ni el audio sale, tampoco se guarda sin límite
        while (m_piezas.size() > 1500)
            m_piezas.pop_front();
        m_hay.notify_one();
        return false;
    }

    bool sacar(Pieza *p, int ms)
    {
        std::unique_lock<std::mutex> l(m_llave);
        m_hay.wait_for(l, std::chrono::milliseconds(ms), [this] { return !m_piezas.empty(); });
        if (m_piezas.empty())
            return false;
        *p = std::move(m_piezas.front());
        m_piezas.pop_front();
        return true;
    }

    // Vacía y empieza (o deja) de recibir. Al abrir espera un cuadro completo.
    void abrir(bool si)
    {
        std::lock_guard<std::mutex> l(m_llave);
        m_piezas.clear();
        m_abierta = si;
        m_esperaCompleto = true;
        m_hubo = false;
    }

    int64_t atraso()
    {
        std::lock_guard<std::mutex> l(m_llave);
        return m_piezas.empty() ? 0 : m_piezas.back().ms - m_piezas.front().ms;
    }
    int perdidos()
    {
        std::lock_guard<std::mutex> l(m_llave);
        return m_perdidos;
    }

private:
    int64_t atrasoSinLlave(int64_t ahora) const { return m_piezas.empty() ? 0 : ahora - m_piezas.front().ms; }

    std::mutex m_llave;
    std::condition_variable m_hay;
    std::deque<Pieza> m_piezas;
    bool m_abierta = false, m_esperaCompleto = true, m_hubo = false;
    int m_perdidos = 0;
};

#endif // STREAM_COLA_H
