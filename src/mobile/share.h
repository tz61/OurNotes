#pragma once

#include <QString>

namespace on::mobile {

// The system's sheet to send a PDF to another app, or save it elsewhere. Android's gives other
// apps only what is under AppDataLocation. False: there is none on this system.
bool shareFile(const QString& file);

} // namespace on::mobile
