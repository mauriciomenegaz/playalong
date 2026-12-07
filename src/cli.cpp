#include "cli.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

#include "backend.h"
#include "exporter.h"
#include "phones.h"
#include "scoreloader.h"
#include "scorexml.h"
#include "tools.h"

namespace {

const QString usage = QStringLiteral(
    "Usage:\n"
    "  playalong [FILE]                Open the window, with FILE loaded\n"
    "  playalong parts FILE [--json]   List the parts and the tempo of a score\n"
    "  playalong render FILE [options] Make one MP3 per tempo\n"
    "\n"
    "Options for render:\n"
    "  --parts A,B      Parts to keep, by name or id (default: all)\n"
    "  --tempos 50,60   Percentages of the score's tempo (default: 50,60,70,80,90,100)\n"
    "  --count-in       Start with a bar of clicks\n"
    "  --click          Add a click on every beat (dotted quarters in 6/8)\n"
    "  --name NAME      Song folder and file names (default: the score's title)\n"
    "  --out DIR        Folder on this computer (default: ~/Music/Play Along/NAME)\n"
    "  --phone URI      Also copy into NAME inside this gio location, e.g.\n"
    "                   mtp://<phone>/<storage>/Music/\n"
    "  --json           Print the result as JSON\n"
    "\n"
    "Scores: .mscz, .mscx, .musicxml, .mxl, .xml. MuseScore converts the\n"
    "non-MusicXML ones; set PLAYALONG_MUSESCORE to choose its binary.\n");

QTextStream &out() {
    static QTextStream stream(stdout);
    return stream;
}

QTextStream &err() {
    static QTextStream stream(stderr);
    return stream;
}

int fail(const QString &message) {
    err() << "playalong: " << message << Qt::endl;
    return 1;
}

// Runs loadScoreXml to completion.
QByteArray load(const QString &museScore, const QString &path, QString *error) {
    QEventLoop loop;
    QByteArray result;
    loadScoreXml(&loop, museScore, path, [&](const QByteArray &xml, const QString &message) {
        result = xml;
        *error = message;
        loop.quit();
    });
    if (result.isEmpty() && error->isEmpty())
        loop.exec();
    return result;
}

QString option(QStringList *arguments, const QString &name, const QString &fallback = QString()) {
    const qsizetype at = arguments->indexOf(name);
    if (at < 0 || at + 1 >= arguments->size())
        return fallback;
    const QString value = arguments->at(at + 1);
    arguments->remove(at, 2);
    return value;
}

int parts(QStringList arguments) {
    const bool json = arguments.removeAll("--json") > 0;
    if (arguments.size() != 1)
        return fail("parts takes one score file.\n\n" + usage);
    QString error;
    const QByteArray xml = load(Tools::findMuseScore(), arguments.first(), &error);
    if (xml.isEmpty())
        return fail(error);
    const ScoreXml::Info info = ScoreXml::read(xml, &error);
    if (!error.isEmpty())
        return fail(error);

    if (json) {
        QJsonArray list;
        for (const ScoreXml::Part &part : info.parts)
            list << QJsonObject{{"id", part.id}, {"name", part.name}};
        out() << QJsonDocument(QJsonObject{{"title", info.title}, {"tempo", info.tempo}, {"parts", list}}).toJson();
    } else {
        if (!info.title.isEmpty())
            out() << info.title << '\n';
        out() << "Tempo: " << (info.tempo > 0 ? QString::number(info.tempo) : QStringLiteral("none (MuseScore plays 120)")) << '\n';
        for (const ScoreXml::Part &part : info.parts)
            out() << part.id << '\t' << part.name << '\n';
    }
    return 0;
}

int render(QStringList arguments) {
    const bool json = arguments.removeAll("--json") > 0;
    ScoreXml::Extras extras;
    extras.countIn = arguments.removeAll("--count-in") > 0;
    extras.click = arguments.removeAll("--click") > 0;
    const QString wanted = option(&arguments, "--parts");
    const QString temposText = option(&arguments, "--tempos", Backend::defaultTempos());
    QString outFolder = option(&arguments, "--out");
    QString name = option(&arguments, "--name");
    const QString phone = option(&arguments, "--phone");
    if (arguments.size() != 1)
        return fail("render takes one score file and the options below.\n\n" + usage);
    const QString path = arguments.first();

    const QString museScore = Tools::findMuseScore();
    if (museScore.isEmpty())
        return fail("MuseScore is not installed (or set PLAYALONG_MUSESCORE).");
    const QList<int> tempos = Backend::parseTempos(temposText);
    if (tempos.isEmpty())
        return fail("--tempos takes percentages from 10 to 200, such as 50,75,100.");

    QString error;
    const QByteArray xml = load(museScore, path, &error);
    if (xml.isEmpty())
        return fail(error);
    const ScoreXml::Info info = ScoreXml::read(xml, &error);
    if (!error.isEmpty())
        return fail(error);

    QStringList keep, names;
    const QStringList requested = wanted.split(',', Qt::SkipEmptyParts);
    for (const ScoreXml::Part &part : info.parts) {
        bool match = requested.isEmpty();
        for (const QString &entry : requested)
            match = match || entry.trimmed().compare(part.name, Qt::CaseInsensitive) == 0 || entry.trimmed() == part.id;
        if (match) {
            keep << part.id;
            names << part.name;
        }
    }
    if (keep.isEmpty())
        return fail("No part matches " + wanted + ". Run `playalong parts` to see them.");
    if (keep.size() < requested.size())
        return fail("Some of the parts in " + wanted + " are not in the score.");

    if (name.isEmpty())
        name = info.title.isEmpty() ? QFileInfo(path).completeBaseName() : info.title;
    name = Exporter::safeName(name);
    if (outFolder.isEmpty())
        outFolder = Backend::pcFolderFor(name);

    Phones phones(Tools::findGio());
    if (!phone.isEmpty() && !phones.available())
        return fail("gio is not installed, so the phone can't be reached.");

    Exporter::Job job;
    job.museScore = museScore;
    job.xml = xml;
    job.keep = keep;
    job.extras = extras;
    job.suffix = Backend::fileSuffix(keep.size() == info.parts.size() ? QStringList() : names, extras.click);
    job.tempos = tempos;
    job.scoreTempo = info.tempo > 0 ? info.tempo : ScoreXml::defaultTempo;
    job.pcFolder = QFileInfo(outFolder).absoluteFilePath();
    job.phoneFolder = phone.isEmpty() ? QString() : Backend::songLocation(phone, name);

    Exporter exporter(&phones);
    QEventLoop loop;
    QString result;
    QObject::connect(&exporter, &Exporter::stepChanged, &loop, [&](int index, Exporter::State state) {
        if (!json && state == Exporter::Done)
            err() << Exporter::fileName(job.suffix, Exporter::bpm(job.scoreTempo, tempos[index])) << Qt::endl;
    });
    QObject::connect(&exporter, &Exporter::finished, &loop, [&](const QString &message) {
        result = message;
        loop.quit();
    });
    exporter.start(job);
    if (exporter.running())
        loop.exec();
    if (!result.isEmpty())
        return fail(result);

    QJsonArray files;
    for (int tempo : tempos)
        files << QFileInfo(job.pcFolder + '/' + Exporter::fileName(job.suffix, Exporter::bpm(job.scoreTempo, tempo))).absoluteFilePath();
    if (json)
        out() << QJsonDocument(QJsonObject{{"folder", job.pcFolder}, {"phone", job.phoneFolder}, {"files", files}}).toJson();
    else
        out() << "Saved " << files.size() << " MP3s in " << job.pcFolder << (phone.isEmpty() ? "" : " and copied them to the phone") << '\n';
    return 0;
}

} // namespace

bool Cli::isCommand(const QStringList &arguments) {
    static const QStringList commands{"parts", "render", "help", "--help", "-h", "--version", "-v"};
    return !arguments.isEmpty() && commands.contains(arguments.first());
}

int Cli::run(const QStringList &arguments) {
    const QString command = arguments.first();
    if (command == "--version" || command == "-v") {
        out() << "playalong " << QCoreApplication::applicationVersion() << '\n';
        return 0;
    }
    if (command == "help" || command == "--help" || command == "-h") {
        out() << usage;
        return 0;
    }
    if (command == "parts")
        return parts(arguments.mid(1));
    return render(arguments.mid(1));
}
