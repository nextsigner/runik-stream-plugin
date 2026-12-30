#ifndef STREAM_AVCC_H
#define STREAM_AVCC_H

#include "rtmp.h"

// Del video como va en RTMP (flv.h) a como lo pide AMediaMuxer: cada unidad empezada con 00 00 00 01.
// No usa Qt ni Android.

namespace Avcc {

inline void sumar(Bytes *b, const uint8_t *d, size_t n)
{
    b->insert(b->end(), {0, 0, 0, 1});
    b->insert(b->end(), d, d + n);
}

// De Flv::inicioVideo
inline bool separarInicio(const Bytes &b, Bytes *sps, Bytes *pps)
{
    sps->clear();
    pps->clear();
    if (b.size() < 13)
        return false;
    const size_t n = size_t(b[11]) << 8 | b[12];
    if (n == 0 || b.size() < 13 + n + 3)
        return false;
    const size_t p = 13 + n;      // cuántos PPS, y el largo del primero
    const size_t k = size_t(b[p + 1]) << 8 | b[p + 2];
    if (k == 0 || b.size() < p + 3 + k)
        return false;
    sumar(sps, b.data() + 13, n);
    sumar(pps, b.data() + p + 3, k);
    return true;
}

// De Flv::video
inline void aUnidades(const Bytes &b, Bytes *sale)
{
    sale->clear();
    for (size_t i = 5; i + 4 <= b.size();) {
        const size_t n = size_t(b[i]) << 24 | size_t(b[i + 1]) << 16 | size_t(b[i + 2]) << 8 | b[i + 3];
        i += 4;
        if (n > b.size() - i)
            return;
        sumar(sale, b.data() + i, n);
        i += n;
    }
}

} // namespace Avcc

#endif // STREAM_AVCC_H
