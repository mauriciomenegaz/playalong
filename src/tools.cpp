#include "tools.h"

#include <QDir>
#include <QEventLoopLocker>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <memory>

QString Tools::findMuseScore() {
    const QString configured = qEnvironmentVariable("PLAYALONG_MUSESCORE");
    if (!configured.isEmpty())
        return QFileInfo(configured).isExecutable() ? configured : QString();

    for (const char *name : {"mscore", "musescore", "mscore4portable", "MuseScore4"}) {
        const QString found = QStandardPaths::findExecutable(QString::fromLatin1(name));
        if (!found.isEmpty())
            return found;
    }

    // MuseScore's own download for Linux is an AppImage, kept wherever the
    // user put it; take the newest.
    QFileInfoList images;
    for (const QString &folder : QStringList{QDir::homePath() + "/Applications", QDir::homePath() + "/.local/bin",
                                  QDir::homePath() + "/Downloads"}) {
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*MuseScore*.AppImage", "*musescore*.AppImage"},
                                                                QDir::Files | QDir::Executable))
            images << file;
    }
    std::sort(images.begin(), images.end(),
              [](const QFileInfo &a, const QFileInfo &b) { return a.lastModified() > b.lastModified(); });
    return images.isEmpty() ? QString() : images.first().absoluteFilePath();
}

QString Tools::findGio() {
    return QStandardPaths::findExecutable("gio");
}

QProcessEnvironment Tools::gioEnvironment() {
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    // LC_ALL overrides every other category, so its value moves to the
    // character set alone.
    if (environment.contains("LC_ALL")) {
        if (!environment.contains("LC_CTYPE"))
            environment.insert("LC_CTYPE", environment.value("LC_ALL"));
        environment.remove("LC_ALL");
    }
    environment.remove("LANGUAGE");
    environment.insert("LC_MESSAGES", "C");
    return environment;
}

QProcess *Tools::run(QObject *context, const QString &program, const QStringList &arguments, Done done,
                     const QProcessEnvironment &environment) {
    auto *process = new QProcess(context);
    process->setProcessEnvironment(environment);
    auto locker = std::make_shared<QEventLoopLocker>();
    // context receives, so a process killed while context is being destroyed
    // (the app quitting mid-render) reports to nobody: QObject drops its
    // connections before it deletes its children.
    QObject::connect(process, &QProcess::finished, context, [process, done, locker](int code, QProcess::ExitStatus status) {
        const QString out = QString::fromUtf8(process->readAllStandardOutput());
        const QString err = QString::fromUtf8(process->readAllStandardError());
        process->deleteLater();
        done(status == QProcess::NormalExit && code == 0, out, err);
    });
    QObject::connect(process, &QProcess::errorOccurred, context, [process, done, locker, program](QProcess::ProcessError error) {
        // A process that ran reports through finished; this is one that never started.
        if (error != QProcess::FailedToStart)
            return;
        process->deleteLater();
        done(false, QString(), QObject::tr("Could not start %1.").arg(program));
    });
    process->start(program, arguments);
    return process;
}

QProcess *Tools::museScore(QObject *context, const QString &museScore, const QString &input, const QString &output, Done done) {
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert("QT_QPA_PLATFORM", "offscreen");
    return run(context, museScore, {"-o", output, input}, done, environment);
}

QString Tools::tail(const QString &text) {
    QStringList lines = text.trimmed().split('\n', Qt::SkipEmptyParts);
    // An AppImage lists the system libraries it found before anything useful.
    lines.removeIf([](const QString &line) { return line.startsWith("/usr/lib/") || line.startsWith("/lib/"); });
    return lines.mid(qMax(0, lines.size() - 3)).join('\n');
}
