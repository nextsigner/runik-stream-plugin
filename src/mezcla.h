#ifndef STREAM_MEZCLA_H
#define STREAM_MEZCLA_H

#include <algorithm>
#include <cstdint>
#include <cstring>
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

// Cómo vienen las muestras de una frase
enum class Muestra { U8, S16, S32, F32 };

// Una frase, con la forma y las muestras por segundo que sea -> un canal de 16 bits, a "sale" por segundo
inline std::vector<int16_t> convertir(const char *d, size_t bytes, Muestra tipo, int canales, int entra, int sale)
{
    std::vector<int16_t> r;
    const size_t largo = tipo == Muestra::U8 ? 1 : tipo == Muestra::S16 ? 2 : 4;
    if (canales < 1 || entra < 1 || sale < 1)
        return r;
    const size_t n = bytes / (largo * size_t(canales));
    if (n == 0)
        return r;
    const auto muestra = [&](size_t i) {   // de -32768 a 32767, el promedio de los canales
        double s = 0;
        for (int c = 0; c < canales; ++c) {
            const char *p = d + (i * size_t(canales) + size_t(c)) * largo;
            if (tipo == Muestra::U8) {
                s += (int(uint8_t(*p)) - 128) * 256.0;
            } else if (tipo == Muestra::S16) {
                int16_t v;
                std::memcpy(&v, p, 2);
                s += v;
            } else if (tipo == Muestra::S32) {
                int32_t v;
                std::memcpy(&v, p, 4);
                s += v / 65536.0;
            } else {
                float v;
                std::memcpy(&v, p, 4);
                s += v * 32767.0;
            }
        }
        return s / canales;
    };
    const size_t total = size_t(uint64_t(n) * uint64_t(sale) / uint64_t(entra));
    r.reserve(total);
    for (size_t i = 0; i < total; ++i) {
        const double x = double(i) * entra / sale;
        const size_t a = std::min(size_t(x), n - 1), b = std::min(a + 1, n - 1);
        const double v = muestra(a) + (muestra(b) - muestra(a)) * (x - double(a));
        r.push_back(int16_t(std::clamp(v, -32768.0, 32767.0)));
    }
    return r;
}

// Suma a un bloque estéreo lo que sigue de la frase. Devuelve por dónde va.
inline size_t sumarFrase(const std::vector<int16_t> &frase, size_t desde, std::vector<int32_t> &suma)
{
    for (size_t i = 0; i + 1 < suma.size() && desde < frase.size(); i += 2, ++desde) {
        suma[i] += frase[desde];
        suma[i + 1] += frase[desde];
    }
    return desde;
}

inline void recortar(const std::vector<int32_t> &suma, int16_t *sale)
{
    for (size_t i = 0; i < suma.size(); ++i)
        sale[i] = int16_t(std::clamp<int32_t>(suma[i], -32768, 32767));
}

#endif // STREAM_MEZCLA_H
