#pragma once

#include <QStringList>

// The commands that need no window: `playalong parts` and `playalong render`.
namespace Cli {

// Whether arguments (without the program name) ask for a command rather than the window.
bool isCommand(const QStringList &arguments);

// Runs the command in the running application's event loop and returns the exit code.
int run(const QStringList &arguments);

} // namespace Cli
