#include "scoreloader.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <memory>

#include "tools.h"

bool scoreNeedsMuseScore(const QString &path) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    return suffix != QLatin1String("musicxml") && suffix != QLatin1String("xml");
}

void loadScoreXml(QObject *context, const QString &museScore, const QString &path,
                  std::function<void(const QByteArray &, const QString &)> done) {
    const QFileInfo info(path);
    if (!info.isFile()) {
        done({}, QObject::tr("%1 does not exist.").arg(path));
        return;
    }
    if (!scoreNeedsMuseScore(path)) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            done({}, QObject::tr("Could not read %1.").arg(info.fileName()));
        else
            done(file.readAll(), QString());
        return;
    }
    if (museScore.isEmpty()) {
        done({}, QObject::tr("MuseScore is needed to open %1 files.").arg(info.suffix()));
        return;
    }

    auto work = std::make_shared<QTemporaryDir>();
    const QString converted = work->filePath("score.musicxml");
    Tools::museScore(context, museScore, info.absoluteFilePath(), converted,
                     [work, converted, done, name = info.fileName()](bool ok, const QString &, const QString &err) {
        QFile file(converted);
        if (!ok || !file.open(QIODevice::ReadOnly)) {
            const QString detail = Tools::tail(err);
            done({}, detail.isEmpty()
                         ? QObject::tr("MuseScore could not read %1.").arg(name)
                         : QObject::tr("MuseScore could not read %1: %2").arg(name, detail));
            return;
        }
        done(file.readAll(), QString());
    });
}
