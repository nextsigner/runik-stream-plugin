// Prueba en la PC lo que no necesita Android de la grabación: la voz a 44100 y el paso de las piezas de RTMP
// a las unidades que pide AMediaMuxer. Uso: grabar video.h264 salida.h264
#include "../src/avcc.h"
#include "../src/flv.h"
#include "../src/mezcla.h"

#include <cassert>
#include <cmath>
#include <cstdio>

int main(int argc, char **argv)
{
    // Un tono de 440 Hz a 24000 tiene que durar lo mismo y seguir siendo de 440 Hz
    std::vector<int16_t> tono(24000);
    for (size_t i = 0; i < tono.size(); ++i)
        tono[i] = int16_t(10000 * std::sin(2 * 3.14159265358979 * 440 * double(i) / 24000));
    const auto f = convertir(reinterpret_cast<const char *>(tono.data()), tono.size() * 2, Muestra::S16, 1, 24000, 44100);
    assert(f.size() == 44100);
    int cruces = 0;
    for (size_t i = 1; i < f.size(); ++i)
        cruces += f[i - 1] < 0 && f[i] >= 0;
    assert(cruces >= 438 && cruces <= 441);
    assert(convertir(nullptr, 0, Muestra::S16, 1, 24000, 44100).empty());
    const float par[] = {0.5f, -0.5f, 1.f, 1.f};      // estéreo: promedia
    const auto g = convertir(reinterpret_cast<const char *>(par), sizeof(par), Muestra::F32, 2, 44100, 44100);
    assert(g.size() == 2 && g[0] == 0 && g[1] == 32767);

    size_t va = 0, bloques = 0;
    while (va < f.size()) {
        std::vector<int32_t> suma(2048, 5);
        const size_t antes = va;
        va = sumarFrase(f, va, suma);
        assert(suma[0] == 5 + f[antes] && suma[1] == suma[0]);
        ++bloques;
    }
    assert(bloques == 44);                            // 44100 / 1024

    if (argc < 3)
        return 0;
    Bytes todo;
    FILE *e = std::fopen(argv[1], "rb");
    assert(e);
    for (int c; (c = std::fgetc(e)) != EOF;)
        todo.push_back(uint8_t(c));
    std::fclose(e);
    Bytes sps, pps, x;
    assert(Avcc::separarInicio(Flv::inicioVideo(todo.data(), todo.size()), &sps, &pps));
    Avcc::aUnidades(Flv::video(todo.data(), todo.size(), true), &x);
    FILE *s = std::fopen(argv[2], "wb");
    std::fwrite(sps.data(), 1, sps.size(), s);
    std::fwrite(pps.data(), 1, pps.size(), s);
    std::fwrite(x.data(), 1, x.size(), s);
    std::fclose(s);
    std::puts("Voz y video: bien");
    return 0;
}
