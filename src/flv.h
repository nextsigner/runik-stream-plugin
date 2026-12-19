#ifndef STREAM_FLV_H
#define STREAM_FLV_H

#include "rtmp.h"

// Cómo van el video H.264 y el audio AAC adentro de RTMP. No usa Qt ni Android.

namespace Flv {

// Separa lo que da el codificador (unidades que empiezan con 00 00 01 o 00 00 00 01)
inline std::vector<std::pair<const uint8_t *, size_t>> unidades(const uint8_t *d, size_t n)
{
    std::vector<std::pair<const uint8_t *, size_t>> r;
    size_t desde = 0;
    bool hay = false;
    for (size_t i = 0; i + 3 <= n;) {
        if (d[i] == 0 && d[i + 1] == 0 && d[i + 2] == 1) {
            if (hay) {
                size_t f = i;
                while (f > desde && d[f - 1] == 0)
                    --f;
                if (f > desde)
                    r.push_back({d + desde, f - desde});
            }
            desde = i + 3;
            hay = true;
            i += 3;
        } else {
            ++i;
        }
    }
    if (hay && desde < n)
        r.push_back({d + desde, n - desde});
    return r;
}

// Encabezado del video (con SPS y PPS). Vacío si los datos no sirven.
inline Bytes inicioVideo(const uint8_t *d, size_t n)
{
    Bytes sps, pps;
    for (const auto &u : unidades(d, n)) {
        const int t = u.first[0] & 31;
        if (t == 7 && sps.empty())
            sps.assign(u.first, u.first + u.second);
        else if (t == 8 && pps.empty())
            pps.assign(u.first, u.first + u.second);
    }
    if (sps.size() < 4 || pps.empty())
        return Bytes();
    Bytes b = {0x17, 0, 0, 0, 0, 1, sps[1], sps[2], sps[3], 0xff, 0xe1, uint8_t(sps.size() >> 8), uint8_t(sps.size())};
    b.insert(b.end(), sps.begin(), sps.end());
    b.insert(b.end(), {1, uint8_t(pps.size() >> 8), uint8_t(pps.size())});
    b.insert(b.end(), pps.begin(), pps.end());
    return b;
}

inline Bytes video(const uint8_t *d, size_t n, bool completo)
{
    Bytes b = {uint8_t(completo ? 0x17 : 0x27), 1, 0, 0, 0};
    b.reserve(n + 16);
    for (const auto &u : unidades(d, n)) {
        const int t = u.first[0] & 31;
        if (t == 7 || t == 8 || t == 9)   // ya van en el encabezado
            continue;
        b.insert(b.end(), {uint8_t(u.second >> 24), uint8_t(u.second >> 16), uint8_t(u.second >> 8), uint8_t(u.second)});
        b.insert(b.end(), u.first, u.first + u.second);
    }
    return b;
}

inline Bytes audio(const uint8_t *d, size_t n, bool inicio)
{
    Bytes b = {0xaf, uint8_t(inicio ? 0 : 1)};
    b.insert(b.end(), d, d + n);
    return b;
}

inline Bytes datos(int ancho, int alto, int cuadros, int kbps, int kbpsAudio, int muestras)
{
    Bytes b;
    Amf::texto(b, "@setDataFrame");
    Amf::texto(b, "onMetaData");
    b.insert(b.end(), {8, 0, 0, 0, 11});
    const auto n = [&b](const char *c, double v) { Amf::clave(b, c); Amf::numero(b, v); };
    n("width", ancho);
    n("height", alto);
    n("videocodecid", 7);
    n("videodatarate", kbps);
    n("framerate", cuadros);
    n("audiocodecid", 10);
    n("audiodatarate", kbpsAudio);
    n("audiosamplerate", muestras);
    n("audiosamplesize", 16);
    Amf::clave(b, "stereo");
    Amf::logico(b, true);
    Amf::clave(b, "encoder");
    Amf::texto(b, "Runik");
    Amf::fin(b);
    return b;
}

} // namespace Flv

#endif // STREAM_FLV_H
