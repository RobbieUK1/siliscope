#pragma once

#include <QString>
#include <QVariantMap>

// What the machine is made of. None of it changes while running, so it is read
// once. A figure that can't be read is left out.
QVariantMap readHardware(const QString &root);
