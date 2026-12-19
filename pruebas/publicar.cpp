// Prueba en la PC, sin Qt ni Android: publica por RTMP un H.264 y un AAC (ADTS) ya codificados.
// La usa pruebas/probar.sh, que pone a ffmpeg de servidor.
//   publicar rtmp://127.0.0.1:1935/live clave video.h264 audio.aac
#include "../src/cola.h"
#include "../src/flv.h"
#include "../src/mezcla.h"
#include <arpa/inet.h>
#include <csignal>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

static int fallas = 0;
#define VER(x) do { if (!(x)) { std::printf("FALLA línea %d: %s\n", __LINE__, #x); ++fallas; } } while (0)

static Bytes archivo(const char *n)
{
    std::ifstream f(n, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(f), {});
}

static void sueltas()
{
    Destino d;
    VER(leerDestino("rtmp://push-l1.tiktokcdn.com/stage/", &d) && d.maquina == "push-l1.tiktokcdn.com" && d.app == "stage" && d.puerto == 1935 && !d.seguro);
    VER(leerDestino("rtmps://a.rtmps.youtube.com:443/live2", &d) && d.seguro && d.puerto == 443 && d.app == "live2" && d.maquina == "a.rtmps.youtube.com");
    VER(leerDestino("rtmp://x:99/a/b?c=1", &d) && d.app == "a/b?c=1" && d.puerto == 99);
    for (const char *m : {"", "http://x/y", "rtmp://", "rtmp://x", "rtmp://x/", "rtmp:///a", "rtmp://x:0/a", "rtmp://x:99999999999/a", "rtmp://x:z/a"})
        VER(!leerDestino(m, &d));

    // Cola: sin cuadro completo no empieza, y con mucho atraso tira video pero no audio
    Cola c;
    const auto v = [](int64_t ms, bool k) { Pieza p; p.video = true; p.completo = k; p.ms = ms; return p; };
    const auto a = [](int64_t ms) { Pieza p; p.ms = ms; return p; };
    Pieza p;
    c.poner(v(0, true));
    VER(!c.sacar(&p, 1));                      // cerrada
    c.abrir(true);
    c.poner(a(0)); c.poner(v(10, false));
    VER(!c.sacar(&p, 1));
    c.poner(v(20, true)); c.poner(a(30));
    bool pidio = false;
    for (int t = 50; t < 3000; t += 50) pidio = c.poner(v(t, false)) || pidio;
    VER(pidio && c.perdidos() > 50);
    VER(c.sacar(&p, 1) && !p.video && !c.sacar(&p, 1));
    c.poner(v(3000, false)); VER(!c.sacar(&p, 1));
    c.poner(v(3050, true)); VER(c.sacar(&p, 1) && p.completo);

    // Mezcla
    Fuente m, n;
    std::vector<int16_t> mono(3000, 20000), est(6000, 20000), s(2048);
    std::vector<int32_t> suma(2048, 0);
    m.poner(mono.data(), 1000, 1); m.sumar(suma); VER(suma[0] == 0);       // todavía junta
    m.poner(mono.data(), 3000, 1); n.poner(est.data(), 3000, 2);
    m.sumar(suma); n.sumar(suma); recortar(suma, s.data());
    VER(suma[0] == 40000 && s[0] == 32767 && s[2047] == 32767);

    Amf::Lector roto(reinterpret_cast<const uint8_t *>("\x03\x00\x05" "ab"), 5);
    VER(roto.valor() == -1);
}

int main(int argc, char **argv)
{
    std::signal(SIGPIPE, SIG_IGN);
    sueltas();
    if (argc < 5) {
        std::printf(fallas ? "%d fallas\n" : "Pruebas sueltas: todo bien\n", fallas);
        return fallas != 0;
    }
    Destino d;
    if (!leerDestino(argv[1], &d)) return 2;
    const int s = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in dir{};
    dir.sin_family = AF_INET;
    dir.sin_port = htons(uint16_t(d.puerto));
    inet_pton(AF_INET, d.maquina.c_str(), &dir.sin_addr);
    if (connect(s, reinterpret_cast<sockaddr *>(&dir), sizeof dir)) { std::perror("connect"); return 2; }
    Rtmp r([s](const uint8_t *p, size_t n) {
               while (n) { const ssize_t k = write(s, p, n); if (k <= 0) return false; p += k; n -= size_t(k); }
               return true;
           },
           [s](uint8_t *p, int n, int ms) {
               pollfd f{s, POLLIN, 0};
               if (poll(&f, 1, ms) <= 0) return 0;
               const ssize_t k = read(s, p, size_t(n));
               return k <= 0 ? -1 : int(k);
           });
    const std::string e = r.publicar(d, argv[2]);
    if (!e.empty()) { std::printf("Error: %s%s\n", e.c_str(), r.rechazado() ? " [rechazado]" : ""); return 3; }

    const Bytes h = archivo(argv[3]), a = archivo(argv[4]);
    // Un cuadro por unidad de imagen (el video de prueba tiene una por cuadro)
    const uint32_t base = argc > 5 ? uint32_t(std::stoul(argv[5])) : 0;
    r.medios(18, base, Flv::datos(360, 640, 30, 800, 128, 44100));
    r.medios(9, base, Flv::inicioVideo(h.data(), h.size()));
    const int perfil = (a[2] >> 6) + 1, frec = (a[2] >> 2) & 15, canales = (a[2] & 1) << 2 | a[3] >> 6;
    const uint8_t asc[2] = {uint8_t(perfil << 3 | frec >> 1), uint8_t(frec << 7 | canales << 3)};
    r.medios(8, base, Flv::audio(asc, 2, true));
    size_t ia = 0;
    int na = 0, nv = 0;
    for (const auto &u : Flv::unidades(h.data(), h.size())) {
        const int t = u.first[0] & 31;
        if (t != 1 && t != 5) continue;
        Bytes cuadro = {0, 0, 0, 1};
        cuadro.insert(cuadro.end(), u.first, u.first + u.second);
        while (ia + 7 < a.size() && na * 1024 * 1000.0 / 44100 <= nv * 1000.0 / 30) {
            const size_t l = size_t(a[ia + 3] & 3) << 11 | size_t(a[ia + 4]) << 3 | a[ia + 5] >> 5;
            r.medios(8, base + uint32_t(na * 1024 * 1000.0 / 44100), Flv::audio(&a[ia + 7], l - 7, false));
            ia += l; ++na;
        }
        if (!r.medios(9, base + uint32_t(nv * 1000.0 / 30), Flv::video(cuadro.data(), cuadro.size(), t == 5)) || !r.atender(0)) {
            std::printf("Cortado: %s\n", r.error().c_str());
            return 4;
        }
        ++nv;
    }
    r.despedir();
    usleep(300000);
    close(s);
    std::printf("Mandados: %d cuadros y %d bloques de audio\n", nv, na);
    return fallas != 0;
}
