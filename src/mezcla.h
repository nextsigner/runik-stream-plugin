#ifndef STREAM_MEZCLA_H
#define STREAM_MEZCLA_H

#include <algorithm>
#include <cstdint>
#include <vector>

// Junta el micrófono y el sonido del celular en bloques estéreo de 16 bits, siempre al mismo ritmo:
// si una fuente no manda nada, pone silencio. No usa Qt ni Android.
class Fuente
{
public:
    // Audio de 1 o 2 canales, entrelazado
    void poner(const int16_t *d, size_t cuadros, int canales)
    {
        for (size_t i = 0; i < cuadros; ++i) {
            m_datos.push_back(d[i * size_t(canales)]);
            m_datos.push_back(d[i * size_t(canales) + size_t(canales) - 1]);
        }
        if (m_datos.size() > kMaximo * 2)   // se atrasó: se queda con lo último
            m_datos.erase(m_datos.begin(), m_datos.end() - long(kReserva * 2));
    }

    void sumar(std::vector<int32_t> &suma)   // estéreo
    {
        if (!m_sonando && m_datos.size() < kReserva * 2)
            return;                          // junta un poco antes de empezar, para no entrecortarse
        m_sonando = true;
        const size_t n = std::min(suma.size(), m_datos.size());
        for (size_t i = 0; i < n; ++i)
            suma[i] += m_datos[i];
        m_datos.erase(m_datos.begin(), m_datos.begin() + long(n));
        if (n < suma.size())
            m_sonando = false;
    }

private:
    static constexpr size_t kReserva = 44100 * 60 / 1000;    // 60 ms
    static constexpr size_t kMaximo = 44100 * 300 / 1000;    // 300 ms
    std::vector<int16_t> m_datos;
    bool m_sonando = false;
};

inline void recortar(const std::vector<int32_t> &suma, int16_t *sale)
{
    for (size_t i = 0; i < suma.size(); ++i)
        sale[i] = int16_t(std::clamp<int32_t>(suma[i], -32768, 32767));
}

#endif // STREAM_MEZCLA_H
