# runik-stream-plugin

Plugin para [Runik](https://github.com/nextsigner/runik) que **transmite en vivo la pantalla completa del
celular** a TikTok, YouTube y cualquier plataforma que dé una dirección de servidor y una clave (RTMP), igual
que OBS en la PC. Lleva el micrófono y el sonido del celular.

Desde la versión 1.1.0 también **graba la pantalla en un video .mp4** en la carpeta Descargas, con una voz que lee
textos (`Grabacion`, más abajo). La usa [judo](https://github.com/nextsigner/judo) con Ctrl + G.

Runik es una aplicación de Android que abre apps hechas en QML desde GitHub. Este plugin está escrito en
C++ y Runik lo descarga y lo carga mientras funciona: no va dentro de la APK.

## Probarlo

1. **Instalar Runik v1.12.19.1 o más nuevo** desde
   [Runik Releases](https://github.com/nextsigner/runik/releases/latest):
   - `..._arm64-v8a.apk`: celulares de 64 bits, casi todos los actuales.
   - `..._armeabi-v7a.apk`: equipos de 32 bits.
2. Abrir Runik, escribir `https://github.com/nextsigner/runik-stream-plugin` y tocar **Actualizar**.
3. Pegar la dirección del servidor y la clave, tocar **INICIAR TRANSMISIÓN** y aceptar el cartel de Android.
4. Pasar a la aplicación que se quiera mostrar. La notificación de Runik tiene **OCULTAR** (se ve todo negro) y
   **DETENER**.

**Conviene hacer la primera prueba en YouTube, en privado**: en YouTube Studio, *Crear → Transmitir en vivo*,
están la URL y la clave.

### TikTok

La dirección y la clave las da TikTok al crear el vivo desde la PC, en
[LIVE Center](https://livecenter.tiktok.com/producer). No todas las cuentas las tienen. Si no aparecen, el
plugin no puede transmitir ahí. La clave suele cambiar en cada vivo.

## Cuidados

- **Se ve todo**: notificaciones, mensajes y lo que se escribe. Activar *No molestar* y usar **OCULTAR**
  antes de abrir algo privado.
- **La clave es como una contraseña**: quien la tenga puede transmitir en esa cuenta. El plugin no la guarda.
- Con `rtmp://` los datos viajan sin cifrar, como en OBS. Si la plataforma ofrece `rtmps://`, es mejor.

## Qué no hace

- No es una cámara virtual: no aparece como cámara en otras aplicaciones.
- Las aplicaciones protegidas (bancos, Netflix) se ven negras.
- El sonido del celular necesita Android 10, y algunas aplicaciones no dejan capturarlo. El de las llamadas
  tampoco se puede.
- Si se bloquea el celular, Android puede cortar la captura.
- No muestra los comentarios del vivo.

## Usarlo en una app

```qml
import QtQuick

Window {
    id: app
    visible: true
    property var t: null

    Component.onCompleted: {
        if (plugins.cargar("runik-stream-plugin")) { crear(); return }
        plugins.instalado.connect(function (nombre, ok, error) {
            if (nombre !== "runik-stream-plugin") return
            if (ok) crear(); else console.log(error)
        })
        plugins.instalar("runik-stream-plugin")
    }
    function crear() {
        t = Qt.createQmlObject("import runik.Stream; Transmision { }", app)
        t.iniciada.connect(function () { console.log("En vivo") })
        t.terminada.connect(function (error) { console.log("Terminó. " + error) })
    }
    function transmitir(servidor, clave) {
        t.servidor = servidor
        t.clave = clave
        if (!t.iniciar()) console.log(t.error)
    }
}
```

El `import` va dentro de `createQmlObject`, después de cargar el plugin: si está arriba del archivo,
la app no abre.

### `Transmision`

| Miembro | Para qué |
|---|---|
| `servidor`, `clave` | Los que da la plataforma. `rtmp://` o `rtmps://`. |
| `ancho`, `alto`, `cuadros`, `kbps` | Calidad: 720 x 1280, 30 por segundo y 2500. Se ponen antes de iniciar. |
| `iniciar()`, `detener()` | `iniciar` devuelve falso si falta algo: ver `error`. |
| `microfono`, `sonidoDelCelular` | Qué se escucha. Se pueden cambiar en vivo. |
| `oculta` | Verdadero: se ve todo negro. El sonido sigue. |
| `estado` | `detenida`, `pidiendo permiso`, `conectando`, `en vivo`, `reconectando` o `terminando`. |
| `activa`, `enVivo`, `error` | Estado. |
| `segundos`, `kbpsReales`, `perdidos` | Tiempo en vivo, velocidad de subida y cuadros perdidos. |
| `disponible` | Falso si Runik es una versión anterior. |
| `iniciada()`, `terminada(error)`, `aviso(texto)` | Señales. Con `aviso` la transmisión sigue. |

Si se corta internet, vuelve a conectarse solo. Si la conexión no alcanza, baja la calidad por un rato.

### `Grabacion`

Graba la pantalla en `Descargas/<nombre>.mp4`. La voz común de Android suena desde otra aplicación, que puede no dejar
que la graben: por eso acá se preparan antes las frases, y el mismo sonido va al parlante y al video. No usa el
micrófono ni necesita su permiso.

```qml
let g = Qt.createQmlObject("import runik.Stream; Grabacion { }", app)
g.vozLista.connect(function (error) { if (error === "") g.iniciar("Mi video") })
g.iniciada.connect(function () { g.decir(0) })
g.dicho.connect(function (i) { if (i === 0) g.decir(1); else g.detener() })
g.terminada.connect(function (archivo, error) { console.log(archivo, error) })
g.prepararVoz(["Hola.", "Esto queda grabado."])
```

| Miembro | Para qué |
|---|---|
| `ancho`, `alto`, `cuadros`, `kbps` | Calidad: 1080 x 1920, 30 por segundo y 8000. Se ponen antes de iniciar. |
| `idioma`, `velocidad` | De la voz: `"es_AR"` y 0 (de -1 a 1). Se ponen antes de `prepararVoz`. |
| `prepararVoz(textos)` | Convierte los textos en sonido. Termina con `vozLista(error)`. |
| `decir(i)`, `callar()`, `duracion(i)` | Dice la frase `i`; al terminar avisa `dicho(i)`. La duración es en milisegundos. |
| `iniciar(nombre)` | Pide el permiso y empieza. Devuelve falso si falta algo: ver `error`. Si ya hay un video con ese nombre, lo reemplaza al terminar. |
| `iniciarVentana(nombre, ventana, x, y, ancho, alto)` | Desde la 1.2.0. Graba **solo la ventana de la app**, no la pantalla: no pide permiso, no salen notificaciones y anda si Runik está en una TV o en un escritorio de Android. `ventana` es la `Window` de la app. Los otros cuatro, de 0 a 1, eligen una parte; sin ellos, toda. |
| `detener()`, `cancelar()` | Termina y guarda, o descarta lo grabado. |
| `estado` | `detenida`, `pidiendo permiso`, `preparando`, `grabando` o `terminando`. |
| `activa`, `segundos`, `archivo`, `error`, `disponible` | Estado. |
| `vozLista(error)`, `iniciada()`, `dicho(i)`, `terminada(archivo, error)` | Señales. |

## Compilar

En la PC, con el mismo Qt que Runik (6.11.1):

```sh
sh compilar.sh        # 64 y 32 bits. Uno solo: sh compilar.sh 64
git add lib && git commit -m "Plugin compilado" && git push
```

La parte de red se puede probar en la PC, sin teléfono, con ffmpeg como servidor: `sh pruebas/probar.sh`.
La parte de la grabación que no necesita Android, con `sh pruebas/grabar.sh`.

El permiso y el servicio de captura están en Runik (`Captura.java` y `CapturaPermiso.java`), porque un plugin no
puede traer clases Java ni permisos.

## Runik Linux

También está compilado para Runik Linux (Alpine 3.24, `linux-x86_64`). La pantalla se captura con el protocolo wlr-screencopy de Wayland (labwc, sway) y se codifica con el FFmpeg que ya usa Qt Multimedia. Se puede usar el micrófono, pero no grabar el sonido de la PC. No pide permiso ni muestra notificación.

Se compila dentro de Alpine 3.24 con `sh compilar_linux.sh`. No sirve para Ubuntu ni otras distribuciones con glibc.
