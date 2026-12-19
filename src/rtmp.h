#ifndef STREAM_RTMP_H
#define STREAM_RTMP_H

#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

// Protocolo RTMP, solo para publicar (lo que hace OBS). No usa Qt ni Android: el socket lo pone quien
// la usa, así se puede probar en la PC. Ver pruebas/

using Bytes = std::vector<uint8_t>;

namespace Amf {

inline void numero(Bytes &b, double v)
{
    uint64_t u;
    std::memcpy(&u, &v, 8);
    b.push_back(0);
    for (int i = 56; i >= 0; i -= 8)
        b.push_back(uint8_t(u >> i));
}
inline void logico(Bytes &b, bool v)
{
    b.push_back(1);
    b.push_back(v);
}
inline void clave(Bytes &b, const std::string &s)
{
    b.push_back(uint8_t(s.size() >> 8));
    b.push_back(uint8_t(s.size()));
    b.insert(b.end(), s.begin(), s.end());
}
inline void texto(Bytes &b, const std::string &s)
{
    b.push_back(2);
    clave(b, s);
}
inline void nulo(Bytes &b) { b.push_back(5); }
inline void fin(Bytes &b) { b.insert(b.end(), {0, 0, 9}); }

// Lo que hace falta leer de una respuesta: textos y números, y los campos de los objetos por su nombre
struct Lector
{
    const uint8_t *p, *f;
    std::map<std::string, std::string> campos;   // code, description, level...
    std::string texto;
    double numero = 0;

    Lector(const uint8_t *d, size_t n) : p(d), f(d + n) {}

    bool leerClave(std::string *s)
    {
        if (f - p < 2)
            return false;
        const size_t n = size_t(p[0] << 8 | p[1]);
        p += 2;
        if (size_t(f - p) < n)
            return false;
        s->assign(reinterpret_cast<const char *>(p), n);
        p += n;
        return true;
    }

    // Lee un valor. Devuelve el tipo, o -1 si está incompleto o no lo conoce
    int valor(int nivel = 0)
    {
        if (p >= f || nivel > 8)
            return -1;
        const int t = *p++;
        switch (t) {
        case 0: {
            if (f - p < 8)
                return -1;
            uint64_t u = 0;
            for (int i = 0; i < 8; ++i)
                u = u << 8 | *p++;
            std::memcpy(&numero, &u, 8);
            return t;
        }
        case 1:
            if (f - p < 1)
                return -1;
            ++p;
            return t;
        case 2:
            return leerClave(&texto) ? t : -1;
        case 5: case 6:
            return t;
        case 8:
            if (f - p < 4)
                return -1;
            p += 4;
            [[fallthrough]];
        case 3:
            for (;;) {
                std::string c;
                if (!leerClave(&c))
                    return -1;
                if (c.empty() && p < f && *p == 9) {
                    ++p;
                    return t;
                }
                const int v = valor(nivel + 1);
                if (v < 0)
                    return -1;
                if (v == 2)
                    campos[c] = texto;
            }
        default:
            return -1;
        }
    }
};

} // namespace Amf

struct Destino
{
    bool seguro = false;      // rtmps
    std::string maquina;
    int puerto = 1935;
    std::string app;
    std::string tcUrl;
};

// rtmp://maquina[:puerto]/app[/...]
inline bool leerDestino(std::string url, Destino *d)
{
    while (!url.empty() && url.back() == '/')
        url.pop_back();
    size_t i;
    if (url.compare(0, 7, "rtmp://") == 0) {
        d->seguro = false;
        i = 7;
    } else if (url.compare(0, 8, "rtmps://") == 0) {
        d->seguro = true;
        i = 8;
    } else {
        return false;
    }
    const size_t barra = url.find('/', i);
    if (barra == std::string::npos)
        return false;
    d->maquina = url.substr(i, barra - i);
    d->puerto = d->seguro ? 443 : 1935;
    const size_t dos = d->maquina.rfind(':');
    if (dos != std::string::npos) {
        d->puerto = 0;
        for (size_t k = dos + 1; k < d->maquina.size(); ++k) {
            const char c = d->maquina[k];
            if (c < '0' || c > '9' || d->puerto > 65535)
                return false;
            d->puerto = d->puerto * 10 + (c - '0');
        }
        d->maquina.resize(dos);
        if (d->puerto < 1 || d->puerto > 65535)
            return false;
    }
    d->app = url.substr(barra + 1);
    d->tcUrl = url;
    return !d->maquina.empty() && !d->app.empty();
}

class Rtmp
{
public:
    using Enviar = std::function<bool(const uint8_t *, size_t)>;   // manda todo, o falso
    using Recibir = std::function<int(uint8_t *, int, int)>;       // (donde, máximo, ms): bytes, 0 nada, -1 cortado

    Rtmp(Enviar e, Recibir r) : m_enviar(std::move(e)), m_recibir(std::move(r)) {}

    // Saluda, se conecta y empieza a publicar. Devuelve el error, o vacío.
    std::string publicar(const Destino &d, const std::string &clave)
    {
        if (!saludar())
            return m_error.empty() ? "El servidor no respondió como uno de transmisión (RTMP)" : m_error;

        // Trozos más grandes que los 128 bytes de fábrica
        const uint8_t largo[4] = {0, 0, uint8_t(kTrozo >> 8), uint8_t(kTrozo & 0xff)};
        if (!mensaje(1, 2, 0, 0, largo, 4))
            return kCorte;
        m_trozoSale = kTrozo;

        Bytes b;
        Amf::texto(b, "connect");
        Amf::numero(b, 1);
        b.push_back(3);
        Amf::clave(b, "app");      Amf::texto(b, d.app);
        Amf::clave(b, "type");     Amf::texto(b, "nonprivate");
        Amf::clave(b, "flashVer"); Amf::texto(b, "FMLE/3.0 (compatible; Runik)");
        Amf::clave(b, "swfUrl");   Amf::texto(b, d.tcUrl);
        Amf::clave(b, "tcUrl");    Amf::texto(b, d.tcUrl);
        Amf::fin(b);
        if (!mensaje(20, 3, 0, 0, b.data(), b.size()))
            return kCorte;
        std::string e = esperar(1);
        if (!e.empty())
            return e;

        if (!orden("releaseStream", 2, clave) || !orden("FCPublish", 3, clave))
            return kCorte;
        b.clear();
        Amf::texto(b, "createStream");
        Amf::numero(b, 4);
        Amf::nulo(b);
        if (!mensaje(20, 3, 0, 0, b.data(), b.size()))
            return kCorte;
        e = esperar(4);
        if (!e.empty())
            return e;
        m_flujo = uint32_t(m_numero);

        b.clear();
        Amf::texto(b, "publish");
        Amf::numero(b, 5);
        Amf::nulo(b);
        Amf::texto(b, clave);
        Amf::texto(b, "live");
        if (!mensaje(20, 3, 0, m_flujo, b.data(), b.size()))
            return kCorte;
        e = esperar(0);
        m_clave = clave;
        return e;
    }

    // tipo: 8 audio, 9 video, 18 datos
    bool medios(int tipo, uint32_t ms, const Bytes &datos)
    {
        return mensaje(tipo, tipo == 9 ? 6 : 4, ms, m_flujo, datos.data(), datos.size());
    }

    // Atiende lo que mandó el servidor. Falso si se cortó o rechazó la transmisión: ver error()
    bool atender(int ms)
    {
        uint8_t t[4096];
        const int n = m_recibir(t, sizeof t, ms);
        if (n < 0) {
            if (m_error.empty())
                m_error = kCorte;
            return false;
        }
        m_llega.insert(m_llega.end(), t, t + n);
        m_total += uint32_t(n);
        if (m_ventana && m_total - m_avisado >= m_ventana / 2) {
            m_avisado = m_total;
            const uint8_t a[4] = {uint8_t(m_total >> 24), uint8_t(m_total >> 16), uint8_t(m_total >> 8), uint8_t(m_total)};
            if (!mensaje(3, 2, 0, 0, a, 4))
                return false;
        }
        while (trozo()) {}
        return m_error.empty();
    }

    void despedir()
    {
        if (!orden("FCUnpublish", 6, m_clave))
            return;
        Bytes b;
        Amf::texto(b, "deleteStream");
        Amf::numero(b, 7);
        Amf::nulo(b);
        Amf::numero(b, m_flujo);
        mensaje(20, 3, 0, 0, b.data(), b.size());
    }

    const std::string &error() const { return m_error; }
    // El servidor dijo que no: no sirve volver a intentar
    bool rechazado() const { return m_rechazado; }

private:
    static constexpr int kTrozo = 4096;
    static constexpr const char *kCorte = "Se cortó la conexión con el servidor";

    struct Canal
    {
        uint32_t tiempo = 0, delta = 0, largo = 0, flujo = 0;
        int tipo = 0;
        bool extendido = false;
        Bytes datos;
    };

    static uint32_t be(const uint8_t *p, int n)
    {
        uint32_t v = 0;
        while (n--)
            v = v << 8 | *p++;
        return v;
    }

    bool leerJusto(size_t n)   // deja al menos n bytes en m_llega, o falso a los 10 segundos
    {
        const auto hasta = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        uint8_t t[4096];
        while (m_llega.size() < n) {
            const int r = m_recibir(t, sizeof t, 200);
            if (r < 0 || std::chrono::steady_clock::now() > hasta)
                return false;
            m_llega.insert(m_llega.end(), t, t + r);
            m_total += uint32_t(r);
        }
        return true;
    }

    bool saludar()
    {
        Bytes c(1 + 1536, 0);
        c[0] = 3;
        uint32_t x = 2463534242u;
        for (size_t i = 9; i < c.size(); ++i) {
            x ^= x << 13; x ^= x >> 17; x ^= x << 5;
            c[i] = uint8_t(x);
        }
        if (!m_enviar(c.data(), c.size()) || !leerJusto(1 + 1536) || m_llega[0] != 3)
            return false;
        if (!m_enviar(m_llega.data() + 1, 1536) || !leerJusto(1 + 1536 * 2))
            return false;
        m_llega.erase(m_llega.begin(), m_llega.begin() + 1 + 1536 * 2);
        return true;
    }

    bool orden(const char *nombre, double n, const std::string &clave)
    {
        Bytes b;
        Amf::texto(b, nombre);
        Amf::numero(b, n);
        Amf::nulo(b);
        Amf::texto(b, clave);
        return mensaje(20, 3, 0, 0, b.data(), b.size());
    }

    bool mensaje(int tipo, int canal, uint32_t ms, uint32_t flujo, const uint8_t *d, size_t n)
    {
        const bool ext = ms >= 0xffffff;
        const uint32_t t = ext ? 0xffffff : ms;
        Bytes b;
        b.reserve(n + n / size_t(m_trozoSale) * 5 + 20);
        b.insert(b.end(), {uint8_t(canal), uint8_t(t >> 16), uint8_t(t >> 8), uint8_t(t),
                           uint8_t(n >> 16), uint8_t(n >> 8), uint8_t(n), uint8_t(tipo),
                           uint8_t(flujo), uint8_t(flujo >> 8), uint8_t(flujo >> 16), uint8_t(flujo >> 24)});
        const uint8_t e[4] = {uint8_t(ms >> 24), uint8_t(ms >> 16), uint8_t(ms >> 8), uint8_t(ms)};
        for (size_t i = 0; i == 0 || i < n; i += size_t(m_trozoSale)) {
            if (i)
                b.push_back(uint8_t(0xc0 | canal));
            if (ext)
                b.insert(b.end(), e, e + 4);
            const size_t k = n - i < size_t(m_trozoSale) ? n - i : size_t(m_trozoSale);
            b.insert(b.end(), d + i, d + i + k);
        }
        if (m_enviar(b.data(), b.size()))
            return true;
        if (m_error.empty())
            m_error = kCorte;
        return false;
    }

    // Saca un trozo de lo que llegó. Falso si todavía no está completo.
    bool trozo()
    {
        const uint8_t *p = m_llega.data();
        const size_t hay = m_llega.size();
        if (hay < 1)
            return false;
        const int forma = p[0] >> 6;
        int id = p[0] & 63;
        size_t i = 1;
        if (id == 0) {
            if (hay < 2) return false;
            id = 64 + p[1];
            i = 2;
        } else if (id == 1) {
            if (hay < 3) return false;
            id = 64 + p[1] + p[2] * 256;
            i = 3;
        }
        static const size_t cabeza[4] = {11, 7, 3, 0};
        if (hay < i + cabeza[forma])
            return false;
        Canal &anterior = m_canales[id];
        Canal c;   // copia sin los datos, para no tocar nada si falta algo
        c.tiempo = anterior.tiempo; c.delta = anterior.delta; c.largo = anterior.largo;
        c.flujo = anterior.flujo; c.tipo = anterior.tipo; c.extendido = anterior.extendido;
        if (forma < 3) {
            c.delta = be(p + i, 3);
            c.extendido = c.delta == 0xffffff;
        }
        if (forma < 2) {
            c.largo = be(p + i + 3, 3);
            c.tipo = p[i + 6];
        }
        i += cabeza[forma];
        if (c.extendido) {
            if (hay < i + 4) return false;
            if (forma < 3)
                c.delta = be(p + i, 4);
            i += 4;
        }
        const size_t falta = c.largo > anterior.datos.size() ? c.largo - anterior.datos.size() : 0;
        const size_t n = falta < m_trozoLlega ? falta : m_trozoLlega;
        if (hay < i + n)
            return false;
        c.datos = std::move(anterior.datos);
        c.datos.insert(c.datos.end(), p + i, p + i + n);
        m_llega.erase(m_llega.begin(), m_llega.begin() + long(i + n));
        if (c.datos.size() >= c.largo) {
            Bytes completo;
            completo.swap(c.datos);
            anterior = std::move(c);
            llego(anterior.tipo, completo);
        } else {
            anterior = std::move(c);
        }
        return true;
    }

    void llego(int tipo, const Bytes &d)
    {
        if (tipo == 1 && d.size() >= 4) {
            const uint32_t n = be(d.data(), 4) & 0x7fffffff;
            if (n)
                m_trozoLlega = n;
        } else if (tipo == 5 && d.size() >= 4) {
            m_ventana = be(d.data(), 4);
        } else if (tipo == 4 && d.size() >= 6 && d[0] == 0 && d[1] == 6) {   // "¿seguís ahí?"
            const uint8_t r[6] = {0, 7, d[2], d[3], d[4], d[5]};
            mensaje(4, 2, 0, 0, r, 6);
        } else if (tipo == 20 || tipo == 17) {
            const size_t salto = tipo == 17 ? 1 : 0;
            if (d.size() > salto)
                respuesta(d.data() + salto, d.size() - salto);
        }
    }

    void respuesta(const uint8_t *d, size_t n)
    {
        Amf::Lector l(d, n);
        if (l.valor() != 2)
            return;
        const std::string nombre = l.texto;
        if (l.valor() != 0)
            return;
        const double numero = l.numero;
        l.numero = 0;
        while (l.valor() >= 0) {}
        const std::string codigo = l.campos["code"];
        if (nombre == "_result") {
            m_contestada = numero;
            m_numero = l.numero;
        } else if (nombre == "onStatus" && codigo == "NetStream.Publish.Start") {
            m_publicando = true;
        } else if ((nombre == "_error" && (numero == 1 || numero == 4))   // a 2 y 3 algunos contestan error: no importa
                   || (nombre == "onStatus" && l.campos["level"] == "error") || nombre == "close") {
            m_rechazado = true;
            const std::string detalle = l.campos["description"].empty() ? codigo : l.campos["description"];
            m_error = codigo == "NetStream.Publish.BadName" || codigo == "NetStream.Publish.Denied"
                ? "El servidor no aceptó la clave. Puede estar vencida, mal copiada o en uso"
                : "El servidor rechazó la transmisión" + (detalle.empty() ? std::string() : ": " + detalle);
        } else if (nombre == "onStatus" && codigo == "NetStream.Unpublish.Success") {
            m_rechazado = true;
            m_error = "La plataforma terminó la transmisión";
        }
    }

    // Espera la respuesta a esa orden, o con 0 el permiso para publicar
    std::string esperar(double numero)
    {
        const auto hasta = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (std::chrono::steady_clock::now() < hasta) {
            if (numero == 0 ? m_publicando : m_contestada == numero)
                return std::string();
            if (!atender(200)) {
                // Cortar sin decir nada apenas se manda la clave es la forma habitual de rechazarla
                if (numero == 0 && !m_rechazado) {
                    m_rechazado = true;
                    m_error = "El servidor cortó al recibir la clave. Puede estar vencida, mal copiada o en uso";
                }
                return m_error;
            }
        }
        return m_error = "El servidor no respondió a tiempo";
    }

    Enviar m_enviar;
    Recibir m_recibir;
    Bytes m_llega;
    std::map<int, Canal> m_canales;
    int m_trozoSale = 128;
    size_t m_trozoLlega = 128;
    uint32_t m_ventana = 0, m_total = 0, m_avisado = 0, m_flujo = 1;
    double m_contestada = -1, m_numero = 0;
    bool m_publicando = false, m_rechazado = false;
    std::string m_clave, m_error;
};

#endif // STREAM_RTMP_H
