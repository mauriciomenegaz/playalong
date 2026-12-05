#pragma once

#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <functional>

class QObject;
class QProcess;

namespace Tools {

// MuseScore's command line: PLAYALONG_MUSESCORE when set, then mscore or
// musescore on the PATH, then the newest MuseScore AppImage in
// ~/Applications, ~/.local/bin, or ~/Downloads. Empty when there is none.
QString findMuseScore();

// gio on the PATH, or empty.
QString findGio();

// The environment for gio: its messages in English, which the app matches
// ("already mounted"), with the user's character set kept so folder names
// with accents list as they are.
QProcessEnvironment gioEnvironment();

using Done = std::function<void(bool ok, const QString &out, const QString &err)>;

// Runs a program without blocking, and calls done once it has finished, with
// ok true when it exited with 0. The app keeps running until it has, even with
// its window closed. Returns the process, owned by context, to stop it early.
QProcess *run(QObject *context, const QString &program, const QStringList &arguments, Done done,
              const QProcessEnvironment &environment = QProcessEnvironment::systemEnvironment());

// MuseScore converting input to output (by output's extension), with no
// window: it needs no display that way.
QProcess *museScore(QObject *context, const QString &museScore, const QString &input, const QString &output, Done done);

// The last few lines of a tool's error output, to show the user.
QString tail(const QString &text);

} // namespace Tools
