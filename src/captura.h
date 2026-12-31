#ifndef STREAM_CAPTURA_H
#define STREAM_CAPTURA_H

#include <QString>

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniObject>
#endif

// La captura de la pantalla: en Android la hace una clase Java de Runik; en Linux, el escritorio (captura_linux.cpp).
// Estados: 1 pidiendo permiso, 2 lista, 4 la cortó el sistema, 5 la detuvo la persona.
namespace Captura {

#ifdef Q_OS_ANDROID
extern const char kClase[];
inline QJniObject contexto() { return QNativeInterface::QAndroidApplication::context(); }
inline bool disponible() { return QJniObject::isClassAvailable(kClase); }
inline void pedir() { QJniObject::callStaticMethod<void>(kClase, "pedir", "(Landroid/content/Context;)V", contexto().object()); }
inline void terminar() { QJniObject::callStaticMethod<void>(kClase, "terminar", "(Landroid/content/Context;)V", contexto().object()); }
inline int estado() { return QJniObject::callStaticMethod<jint>(kClase, "estado", "()I"); }
inline QString error() { return QJniObject::callStaticObjectMethod(kClase, "error", "()Ljava/lang/String;").toString(); }
inline bool oculta() { return QJniObject::callStaticMethod<jboolean>(kClase, "oculta", "()Z"); }
inline void ocultar(bool si)
{
    QJniObject::callStaticMethod<void>(kClase, "ocultar", "(Landroid/content/Context;Z)V", contexto().object(), jboolean(si));
}
#else
bool disponible();
void pedir();
void terminar();
int estado();
QString error();
bool oculta();
void ocultar(bool si);
#endif

} // namespace Captura

#endif // STREAM_CAPTURA_H
