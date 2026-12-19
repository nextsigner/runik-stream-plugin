# runik-stream-plugin

Plugin para [Runik](https://github.com/nextsigner/runik) que **transmite en vivo la pantalla completa del
celular** a TikTok, YouTube y cualquier plataforma que dé una dirección de servidor y una clave (RTMP), igual
que OBS en la PC. Lleva el micrófono y el sonido del celular.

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

## Compilar

En la PC, con el mismo Qt que Runik (6.11.1):

```sh
sh compilar.sh        # 64 y 32 bits. Uno solo: sh compilar.sh 64
git add lib && git commit -m "Plugin compilado" && git push
```

La parte de red se puede probar en la PC, sin teléfono, con ffmpeg como servidor: `sh pruebas/probar.sh`.

El permiso y el servicio de captura están en Runik (`Captura.java` y `CapturaPermiso.java`), porque un plugin no
puede traer clases Java ni permisos.
