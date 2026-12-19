#include "plugin.h"
#include "transmision.h"
#include <qqml.h>

bool RunikStreamPlugin::registrar()
{
    return qmlRegisterType<Transmision>("runik.Stream", 1, 0, "Transmision") >= 0;
}
