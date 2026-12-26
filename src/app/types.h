#ifndef DACOVIEWER_TYPES_H
#define DACOVIEWER_TYPES_H
#include "controller.h"
#include <QtQml/qqmlregistration.h>
struct SessionType
{
    Q_GADGET
    QML_FOREIGN(dacoviewer::Controller)
    QML_NAMED_ELEMENT(Session)
};
#endif
