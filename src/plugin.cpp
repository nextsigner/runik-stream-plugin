#include "plugin.h"
#include "transmision.h"
#include "grabacion.h"
#include <qqml.h>

bool RunikStreamPlugin::registrar()
{
    return qmlRegisterType<Transmision>("runik.Stream", 1, 0, "Transmision") >= 0
           && qmlRegisterType<Grabacion>("runik.Stream", 1, 0, "Grabacion") >= 0;
}
