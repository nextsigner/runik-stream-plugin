import QtQuick
import QtCore

// Transmite la pantalla del celular en vivo. Abrir este repositorio con Runik (Actualizar) descarga la
// última versión del plugin y la carga. La clave no se guarda ni se muestra.
Window {
    id: app
    visible: true
    width: 540
    height: 960
    visibility: Qt.platform.os === 'android' ? Window.FullScreen : Window.Windowed
    title: "Transmitir"
    color: 'black'

    readonly property string nombrePlugin: "runik-stream-plugin"
    property int fs: Math.min(width, height) * 0.06
    property var t: null
    readonly property bool listo: t !== null && t.disponible
    readonly property bool quieta: listo && !t.activa
    property string mensaje: "Cargando..."

    readonly property var calidades: [
        { n: "Baja (540p)", lado: 540, largo: 960, kbps: 1200 },
        { n: "Normal (720p)", lado: 720, largo: 1280, kbps: 2500 },
        { n: "Alta (1080p)", lado: 1080, largo: 1920, kbps: 4500 }
    ]

    Settings {
        id: cfg
        category: 'runik_stream'
        property string servidor: ''
        property int calidad: 1
        property bool vertical: true
        property bool microfono: true
        property bool sonido: true
    }

    Component.onCompleted: Qt.callLater(cargar)

    function cargar() {
        if (typeof plugins === 'undefined') {
            mensaje = "Esta versión de Runik no carga plugins. Hay que instalar la APK nueva."
            return
        }
        if (!plugins.cargar(nombrePlugin)) {
            mensaje = plugins.error
            return
        }
        let nuevo = null
        try {
            nuevo = Qt.createQmlObject('import runik.Stream; Transmision { }', app, 'transmision')
        } catch (e) {
            mensaje = "No se pudo iniciar el plugin: " + e
            return
        }
        nuevo.microfono = cfg.microfono
        nuevo.sonidoDelCelular = cfg.sonido
        nuevo.iniciada.connect(function () { avisar("Estás en vivo") })
        nuevo.aviso.connect(avisar)
        nuevo.terminada.connect(function (error) { avisar(error === "" ? "Transmisión terminada" : error) })
        t = nuevo
        campoServidor.texto = cfg.servidor
        mensaje = t.disponible ? "Pegá la dirección del servidor y la clave"
                               : "Esta versión de Runik no puede capturar la pantalla. Hay que instalar la APK nueva."
    }

    function avisar(texto) {
        mensaje = texto
        if (typeof accesibilidad !== 'undefined') accesibilidad.anunciar(texto)
    }
    function iniciar() {
        const c = calidades[cfg.calidad]
        cfg.servidor = campoServidor.texto.trim()
        t.servidor = cfg.servidor
        t.clave = campoClave.texto
        t.ancho = cfg.vertical ? c.lado : c.largo
        t.alto = cfg.vertical ? c.largo : c.lado
        t.kbps = c.kbps
        t.oculta = false
        Qt.inputMethod.hide()
        if (t.iniciar()) mensaje = ""
        else avisar(t.error)
    }
    function tiempo(s) {
        const dos = function (n) { return (n < 10 ? "0" : "") + n }
        return Math.floor(s / 3600) + ":" + dos(Math.floor(s / 60) % 60) + ":" + dos(s % 60)
    }

    component Texto: Text {
        width: parent ? parent.width : 100
        color: 'white'
        font.pixelSize: app.fs
        font.bold: true
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignHCenter
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
    component Boton: Rectangle {
        id: boton
        property string texto: ""
        signal tocado()
        width: parent ? parent.width : 100
        height: Math.max(app.fs * 2.6, rotulo.contentHeight + app.fs)
        radius: app.fs * 0.3
        color: zona.pressed ? 'white' : 'black'
        border.color: 'white'
        border.width: 2
        opacity: enabled ? 1 : 0.4
        Text {
            id: rotulo
            anchors.centerIn: parent
            width: parent.width - app.fs
            text: boton.texto
            color: zona.pressed ? 'black' : 'white'
            font.pixelSize: app.fs
            font.bold: true
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            Accessible.ignored: true
        }
        MouseArea {
            id: zona
            anchors.fill: parent
            onClicked: boton.tocado()
        }
        Accessible.role: Accessible.Button
        Accessible.name: texto
        Accessible.focusable: true
        Accessible.onPressAction: if (boton.enabled) boton.tocado()
    }
    component Campo: Column {
        id: campo
        property string titulo: ""
        property bool secreto: false
        property alias texto: entrada.text
        width: parent ? parent.width : 100
        spacing: app.fs * 0.3
        Texto { text: campo.titulo }
        Rectangle {
            width: parent.width
            height: app.fs * 2.6
            color: 'black'
            border.color: 'white'
            border.width: entrada.activeFocus ? 4 : 1
            TextInput {
                id: entrada
                anchors.fill: parent
                anchors.margins: app.fs * 0.5
                verticalAlignment: TextInput.AlignVCenter
                color: 'white'
                font.pixelSize: app.fs * 0.9
                font.bold: true
                clip: true
                echoMode: campo.secreto ? TextInput.Password : TextInput.Normal
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                Accessible.role: Accessible.EditableText
                Accessible.name: campo.titulo
                Accessible.passwordEdit: campo.secreto
            }
        }
        Boton {
            texto: "PEGAR " + campo.titulo.toUpperCase()
            onTocado: {
                entrada.selectAll()
                entrada.paste()
                entrada.focus = false
                app.avisar(entrada.text === "" ? "No hay nada copiado" : campo.titulo + ": pegado")
            }
        }
    }

    Flickable {
        anchors.fill: parent
        anchors.margins: app.fs
        contentWidth: width
        // Lugar para que el teclado en pantalla no tape lo que se escribe
        contentHeight: col.height + (Qt.inputMethod.visible ? app.height * 0.5 : 0)
        clip: true
        Column {
            id: col
            width: parent.width
            spacing: app.fs * 0.6

            Texto { text: "Transmitir pantalla"; font.pixelSize: app.fs * 1.4 }
            Texto {
                visible: app.listo && app.t.activa
                font.pixelSize: app.fs * 1.4
                text: app.listo ? app.t.estado.toUpperCase() : ""
            }
            Texto {
                visible: text !== ""
                text: app.mensaje
            }

            // ---------- Antes de transmitir ----------
            Campo {
                id: campoServidor
                visible: app.quieta
                titulo: "Servidor"
            }
            Campo {
                id: campoClave
                visible: app.quieta
                titulo: "Clave"
                secreto: true
            }
            Boton {
                visible: app.quieta
                texto: "INICIAR TRANSMISIÓN"
                onTocado: app.iniciar()
            }
            Boton {
                visible: app.quieta
                texto: "Calidad: " + app.calidades[cfg.calidad].n
                onTocado: cfg.calidad = (cfg.calidad + 1) % app.calidades.length
            }
            Boton {
                visible: app.quieta
                texto: "Forma: " + (cfg.vertical ? "vertical" : "horizontal")
                onTocado: cfg.vertical = !cfg.vertical
            }

            // ---------- Transmitiendo ----------
            Texto {
                visible: app.listo && app.t.activa && app.t.segundos > 0
                text: !app.listo ? "" : app.tiempo(app.t.segundos) + "\n" + app.t.kbpsReales + " kbps"
                                        + (app.t.perdidos > 0 ? "\nCuadros perdidos: " + app.t.perdidos : "")
            }
            Boton {
                visible: app.listo && app.t.activa
                enabled: app.listo && app.t.estado !== "terminando"
                texto: "DETENER"
                onTocado: app.t.detener()
            }
            Boton {
                visible: app.listo && app.t.activa
                texto: app.listo && app.t.oculta ? "MOSTRAR PANTALLA" : "OCULTAR PANTALLA"
                onTocado: {
                    app.t.oculta = !app.t.oculta
                    app.avisar(app.t.oculta ? "Ahora se ve todo negro. El sonido sigue" : "La pantalla se ve")
                }
            }

            Boton {
                visible: app.listo
                texto: "Micrófono: " + (cfg.microfono ? "SÍ" : "NO")
                onTocado: {
                    cfg.microfono = !cfg.microfono
                    app.t.microfono = cfg.microfono
                }
            }
            Boton {
                visible: app.listo
                texto: "Sonido del celular: " + (cfg.sonido ? "SÍ" : "NO")
                onTocado: {
                    cfg.sonido = !cfg.sonido
                    app.t.sonidoDelCelular = cfg.sonido
                }
            }
            Boton {
                visible: !app.listo || !app.t.activa
                texto: "CERRAR"
                onTocado: Qt.quit()
            }
        }
    }
}
