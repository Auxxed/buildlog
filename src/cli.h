#pragma once

#include <QStringList>

namespace Cli {

// Whether these arguments are a command that runs without a window. It is
// decided before any application object exists, because QGuiApplication
// aborts in its constructor when there is no display.
bool handles(const QStringList &arguments);

// Runs the command, printing to stdout (errors to stderr), and returns the
// exit code: 0 when it worked, 1 when it couldn't.
int run(const QStringList &arguments, const QString &configFile);

} // namespace Cli
