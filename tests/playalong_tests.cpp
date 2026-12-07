#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "exporter.h"
#include "filepicker.h"
#include "phones.h"
#include "scorexml.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}


// A clarinet and piano duet at 100 BPM, as MusicXML.
const QByteArray duet = R"(<?xml version="1.0" encoding="UTF-8"?>
<score-partwise version="4.0">
  <work><work-title>Test Duet</work-title></work>
  <part-list>
    <part-group type="start" number="1"/>
    <score-part id="P1"><part-name>Clarinet in B♭</part-name></score-part>
    <score-part id="P2"><part-name>Piano</part-name></score-part>
    <part-group type="stop" number="1"/>
  </part-list>
  <part id="P1">
    <measure number="1">
      <attributes><divisions>1</divisions><transpose><diatonic>-1</diatonic><chromatic>-2</chromatic></transpose></attributes>
      <direction><direction-type><metronome><beat-unit>quarter</beat-unit><per-minute>c. 100</per-minute></metronome></direction-type><sound tempo="100"/></direction>
      <note><pitch><step>C</step><octave>5</octave></pitch><duration>4</duration><type>whole</type></note>
    </measure>
    <measure number="2">
      <direction><direction-type><words>rit.</words></direction-type><sound tempo="90"/></direction>
      <note><pitch><step>D</step><octave>5</octave></pitch><duration>4</duration><type>whole</type></note>
    </measure>
  </part>
  <part id="P2">
    <measure number="1"><note><pitch><step>C</step><octave>3</octave></pitch><duration>4</duration><type>whole</type></note></measure>
    <measure number="2"><note><pitch><step>G</step><octave>2</octave></pitch><duration>4</duration><type>whole</type></note></measure>
  </part>
</score-partwise>
)";

// A 3/4 tune with a pickup, a change to 6/8, and a repeat back to the start.
const QByteArray waltz = R"(<?xml version="1.0" encoding="UTF-8"?>
<score-partwise version="4.0">
  <part-list><score-part id="P1"><part-name>Flute</part-name></score-part></part-list>
  <part id="P1">
    <measure number="0" implicit="yes">
      <attributes><divisions>2</divisions><time><beats>3</beats><beat-type>4</beat-type></time><clef><sign>G</sign><line>2</line></clef></attributes>
      <sound tempo="120"/>
      <note><pitch><step>G</step><octave>4</octave></pitch><duration>2</duration><type>quarter</type></note>
    </measure>
    <measure number="1">
      <note><pitch><step>C</step><octave>5</octave></pitch><duration>4</duration><type>half</type></note>
      <note><pitch><step>E</step><octave>5</octave></pitch><duration>2</duration><type>quarter</type></note>
      <note><chord/><pitch><step>G</step><octave>5</octave></pitch><duration>2</duration><type>quarter</type></note>
    </measure>
    <measure number="2">
      <attributes><time><beats>6</beats><beat-type>8</beat-type></time></attributes>
      <note><pitch><step>C</step><octave>5</octave></pitch><duration>6</duration><type>half</type><dot/></note>
      <barline location="right"><bar-style>light-heavy</bar-style><repeat direction="backward"/></barline>
    </measure>
  </part>
</score-partwise>
)";

// The measures of a part, by its id.
QList<QDomElement> measuresOf(const QByteArray &xml, const QString &id) {
    QDomDocument document;
    document.setContent(xml);
    QList<QDomElement> measures;
    for (QDomElement part = document.documentElement().firstChildElement("part"); !part.isNull();
         part = part.nextSiblingElement("part")) {
        if (part.attribute("id") != id)
            continue;
        for (QDomElement m = part.firstChildElement("measure"); !m.isNull(); m = m.nextSiblingElement("measure"))
            measures << m;
    }
    return measures;
}

// A measure's notes as "H2 L2 R1": high or low click, or rest, and duration.
QString beatsOf(const QDomElement &measure) {
    QStringList beats;
    for (QDomElement note = measure.firstChildElement("note"); !note.isNull(); note = note.nextSiblingElement("note")) {
        const QString duration = note.firstChildElement("duration").text();
        if (!note.firstChildElement("rest").isNull())
            beats << "R" + duration;
        else
            beats << (note.firstChildElement("instrument").attribute("id").endsWith("-I1") ? "H" : "L") + duration;
    }
    return beats.join(' ');
}

const QString mountList = QStringLiteral(
    "Drive(0): SKHynix_HFS256GEJ9X113N\n"
    "  Type: GProxyDrive (GProxyVolumeMonitorUDisks2)\n"
    "  is_removable=0\n"
    "Volume(0): motorola edge 50 neo\n"
    "  Type: GProxyVolume (GProxyVolumeMonitorMTP)\n"
    "  activation_root=mtp://motorola_edge_50_neo_0088/\n"
    "  can_mount=1\n"
    "Mount(1): mtp -> mtp://motorola_edge_50_neo_0088/\n"
    "  Type: GDaemonMount\n"
    "Mount(2): Pixel -> mtp://Google_Pixel_7_1234/\n");

bool makeExecutable(const QString &path, const QByteArray &script) {
    return write(path, script) && QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}

// A MuseScore that writes the tempos it was asked to play into its "MP3",
// and turns anything else into the duet.
QString fakeMuseScore(const QString &directory) {
    const QString command = directory + "/mscore";
    makeExecutable(command, "#!/bin/bash\n"
                            "case \"$2\" in\n"
                            "  *.mp3) { echo MP3; grep -o 'tempo=\"[^\"]*\"' \"$3\"; grep -o '<part-name>[^<]*' \"$3\"; } > \"$2\" ;;\n"
                            "  *) cp '" + directory.toUtf8() + "/duet.musicxml' \"$2\" ;;\n"
                            "esac\n");
    write(directory + "/duet.musicxml", duet);
    return command;
}

// A gio with one phone, whose storage is the folder phone/ beside it.
QString fakeGio(const QString &directory) {
    const QString command = directory + "/gio";
    QDir(directory).mkpath("phone/Internal storage/Music");
    QDir(directory).mkpath("phone/Internal storage/Download");
    makeExecutable(command, "#!/bin/bash\n"
                            "root='" + directory.toUtf8() + "/phone/'\n"
                            "local() { echo \"${1/mtp:\\/\\/phone_1\\//$root}\"; }\n"
                            "case \"$1 $2\" in\n"
                            "  'mount -o') exit 0 ;;\n"
                            "  'mount -li') printf 'Volume(0): Test Phone\\n  activation_root=mtp://phone_1/\\n' ;;\n"
                            "  mount*) exit 0 ;;\n"
                            "  'list -l') for f in \"$(local \"$3\")\"*/; do [ -d \"$f\" ] && printf '%s\\t0\\t(directory)\\n' \"$(basename \"$f\")\"; done; exit 0 ;;\n"
                            "  mkdir*) d=\"$(local \"$2\")\"; [ -d \"$d\" ] && { echo 'Target file already exists' >&2; exit 1; }; mkdir \"$d\" ;;\n"
                            "  copy*) cp \"$2\" \"$(local \"$3\")\" ;;\n"
                            "esac\n");
    return command;
}

QString readAll(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

class FakePicker : public FilePicker {
public:
    using FilePicker::FilePicker;
    void openScore() override { ++opened; }
    int opened = 0;
};

} // namespace

class PlayAlongTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Material");
        // Settings and the Music folder in temp places, never the user's.
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(m_music.isValid());
        qputenv("PLAYALONG_MUSIC_DIR", m_music.path().toUtf8());
    }

    void init() { QSettings().clear(); }

    void scoreReadsPartsAndTempo() {
        QString error;
        const ScoreXml::Info info = ScoreXml::read(duet, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(info.title, QString("Test Duet"));
        QCOMPARE(info.parts.size(), 2);
        QCOMPARE(info.parts[0].id, QString("P1"));
        QCOMPARE(info.parts[0].name, QString("Clarinet in B♭"));
        QCOMPARE(info.parts[1].name, QString("Piano"));
        QCOMPARE(info.tempo, 100.0);
    }

    void scoreRejectsOtherFiles() {
        QString error;
        ScoreXml::read("<html/>", &error);
        QVERIFY(!error.isEmpty());
        error.clear();
        ScoreXml::read("not xml", &error);
        QVERIFY(!error.isEmpty());
    }

    void rewriteKeepsPartsAndScalesEveryTempo() {
        QString error;
        const QByteArray half = ScoreXml::rewrite(duet, {"P1"}, 0.5, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const ScoreXml::Info info = ScoreXml::read(half, &error);
        QCOMPARE(info.parts.size(), 1);
        QCOMPARE(info.parts[0].id, QString("P1"));
        QVERIFY(!half.contains("<part id=\"P2\""));
        QVERIFY(half.contains("tempo=\"50\""));
        QVERIFY(half.contains("tempo=\"45\""));
        QVERIFY(half.contains("<per-minute>c. 50</per-minute>"));
        // A clarinet sounds a tone lower than written; that stays.
        QVERIFY(half.contains("<chromatic>-2</chromatic>"));

        const QByteArray odd = ScoreXml::rewrite(duet, {"P1", "P2"}, 0.75, &error);
        QVERIFY(odd.contains("tempo=\"75\""));
        QVERIFY(odd.contains("tempo=\"67.5\""));
        QCOMPARE(ScoreXml::read(odd, &error).parts.size(), 2);
    }

    void rewriteNeedsAPart() {
        QString error;
        QVERIFY(ScoreXml::rewrite(duet, {}, 1, &error).isEmpty());
        QVERIFY(!error.isEmpty());
    }

    void rewriteGivesAScoreWithoutTempoOne() {
        QByteArray plain = duet;
        plain.replace("<sound tempo=\"100\"/>", "").replace("<sound tempo=\"90\"/>", "");
        plain.replace("<per-minute>c. 100</per-minute>", "<per-minute/>");
        QString error;
        QCOMPARE(ScoreXml::read(plain, &error).tempo, 0.0);
        const QByteArray slow = ScoreXml::rewrite(plain, {"P1"}, 0.5, &error);
        QVERIFY(slow.contains("<sound tempo=\"60\"/>"));
        QCOMPARE(ScoreXml::read(slow, &error).tempo, 60.0);
    }

    void rewriteKeepsTheTempoOfAPartThatGoes() {
        // The duet's tempo marks are all in the clarinet's part.
        QString error;
        const QByteArray piano = ScoreXml::rewrite(duet, {"P2"}, 0.5, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const QList<QDomElement> measures = measuresOf(piano, "P2");
        QCOMPARE(measures.size(), 2);
        QCOMPARE(measures[0].elementsByTagName("sound").at(0).toElement().attribute("tempo"), QString("50"));
        QCOMPARE(measures[1].elementsByTagName("sound").at(0).toElement().attribute("tempo"), QString("45"));
        QCOMPARE(ScoreXml::read(piano, &error).tempo, 50.0);
    }

    void rewriteAddsAClickOnEveryBeat() {
        QString error;
        ScoreXml::Extras extras;
        extras.click = true;
        const QByteArray clicked = ScoreXml::rewrite(waltz, {"P1"}, 1, &error, extras);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(ScoreXml::read(clicked, &error).parts.size(), 2);
        const QList<QDomElement> measures = measuresOf(clicked, "PLAYALONG-CLICK");
        QCOMPARE(measures.size(), 3);
        // The pickup's one beat is the bar's last, so it isn't accented.
        QCOMPARE(beatsOf(measures[0]), QString("L2"));
        QCOMPARE(measures[0].attribute("implicit"), QString("yes"));
        // A chord doesn't make the bar longer.
        QCOMPARE(beatsOf(measures[1]), QString("H2 L2 L2"));
        // 6/8 in dotted quarters, and the repeat comes along.
        QCOMPARE(beatsOf(measures[2]), QString("H3 L3"));
        QCOMPARE(measures[2].firstChildElement("attributes").firstChildElement("time").firstChildElement("beats").text(), QString("6"));
        QCOMPARE(measures[2].firstChildElement("barline").firstChildElement("repeat").attribute("direction"), QString("backward"));
        // A score's own part ids are never taken.
        QByteArray taken = waltz;
        taken.replace("\"P1\"", "\"PLAYALONG-CLICK\"");
        const QByteArray again = ScoreXml::rewrite(taken, {"PLAYALONG-CLICK"}, 1, &error, extras);
        QCOMPARE(measuresOf(again, "PLAYALONG-CLICK2").size(), 3);
    }

    void rewriteAddsACountIn() {
        QString error;
        ScoreXml::Extras extras;
        extras.countIn = true;
        const QByteArray counted = ScoreXml::rewrite(duet, {"P1", "P2"}, 0.5, &error, extras);
        QVERIFY2(error.isEmpty(), qPrintable(error));

        // A bar of rests in each part, in front of the music.
        const QList<QDomElement> clarinet = measuresOf(counted, "P1");
        QCOMPARE(clarinet.size(), 3);
        QCOMPARE(clarinet[0].attribute("number"), QString("0"));
        QCOMPARE(beatsOf(clarinet[0]), QString("R4"));
        // It takes the first bar's attributes and its tempo, so it isn't
        // played at MuseScore's default.
        QVERIFY(!clarinet[0].firstChildElement("attributes").isNull());
        QVERIFY(clarinet[1].firstChildElement("attributes").isNull());
        QCOMPARE(clarinet[0].elementsByTagName("sound").at(0).toElement().attribute("tempo"), QString("50"));
        QCOMPARE(beatsOf(measuresOf(counted, "P2")[0]), QString("R4"));

        // Clicks in the count-in only, without the metronome.
        const QList<QDomElement> clicks = measuresOf(counted, "PLAYALONG-CLICK");
        QCOMPARE(clicks.size(), 3);
        QCOMPARE(beatsOf(clicks[0]), QString("H1 L1 L1 L1"));
        QCOMPARE(beatsOf(clicks[1]), QString("R4"));
        QCOMPARE(beatsOf(clicks[2]), QString("R4"));
    }

    void countInIsntRepeated() {
        QString error;
        ScoreXml::Extras extras;
        extras.countIn = true;
        extras.click = true;
        const QByteArray counted = ScoreXml::rewrite(waltz, {"P1"}, 1, &error, extras);
        const QList<QDomElement> flute = measuresOf(counted, "P1");
        QCOMPARE(flute.size(), 4);
        // The repeat went back to the start, which is now the count-in, so
        // the old first bar starts the repeat.
        QCOMPARE(flute[1].firstChildElement("barline").firstChildElement("repeat").attribute("direction"), QString("forward"));
        QVERIFY(flute[0].firstChildElement("barline").isNull());
        // A whole 3/4 bar of clicks, then the pickup.
        const QList<QDomElement> clicks = measuresOf(counted, "PLAYALONG-CLICK");
        QCOMPARE(beatsOf(clicks[0]), QString("H2 L2 L2"));
        QCOMPARE(beatsOf(clicks[1]), QString("L2"));
        QCOMPARE(clicks[1].firstChildElement("barline").firstChildElement("repeat").attribute("direction"), QString("forward"));
    }

    void temposAreParsed() {
        QCOMPARE(Backend::parseTempos(Backend::defaultTempos()), (QList<int>{50, 60, 70, 80, 90, 100}));
        QCOMPARE(Backend::parseTempos("100 75,50%; 75"), (QList<int>{50, 75, 100}));
        QVERIFY(Backend::parseTempos("").isEmpty());
        QVERIFY(Backend::parseTempos("50, fast").isEmpty());
        QVERIFY(Backend::parseTempos("5").isEmpty());
        QVERIFY(Backend::parseTempos("250").isEmpty());
    }

    void fileNamesSortAndSuitAndroid() {
        QCOMPARE(Exporter::fileName(QString(), 33), QString("033 BPM.mp3"));
        QCOMPARE(Exporter::fileName("Clarinet in B♭", 132), QString("132 BPM (Clarinet in B♭).mp3"));
        QCOMPARE(Exporter::fileName("A/B", 66), QString("066 BPM (A-B).mp3"));
        // Named by the metronome setting: the serenade starts at 66.
        QCOMPARE(Exporter::bpm(66, 50), 33);
        QCOMPARE(Exporter::bpm(66, 75), 50);
        QCOMPARE(Exporter::bpm(66, 100), 66);
        QCOMPARE(Exporter::safeName("Duet: \"A/B\"?"), QString("Duet- -A-B--"));
        QCOMPARE(Backend::songLocation("mtp://p/S/Music", "Song"), QString("mtp://p/S/Music/Song/"));
        QCOMPARE(Backend::songLocation("mtp://p/S/Music/", "Song"), QString("mtp://p/S/Music/Song/"));
    }

    void phonesAreFoundInTheMountList() {
        const QList<Phones::Device> devices = Phones::parse(mountList);
        QCOMPARE(devices.size(), 2);
        // The volume's name wins over the mount's.
        QCOMPARE(devices[0].name, QString("motorola edge 50 neo"));
        QCOMPARE(devices[0].uri, QString("mtp://motorola_edge_50_neo_0088/"));
        QCOMPARE(devices[1].uri, QString("mtp://Google_Pixel_7_1234/"));
        QCOMPARE(Phones::root("mtp://host/Storage/Music/"), QString("mtp://host/"));
        QVERIFY(Phones::parse("Drive(0): disk\n  is_removable=0\n").isEmpty());
    }

    void exporterRendersEachTempoAndCopiesIt() {
        QTemporaryDir dir;
        Phones phones(fakeGio(dir.path()));
        Exporter exporter(&phones);
        QList<QPair<int, Exporter::State>> states;
        QString result = "unfinished";
        connect(&exporter, &Exporter::stepChanged, this, [&](int index, Exporter::State state) { states << qMakePair(index, state); });
        connect(&exporter, &Exporter::finished, this, [&](const QString &error) { result = error; });

        Exporter::Job job;
        job.museScore = fakeMuseScore(dir.path());
        job.xml = duet;
        job.keep = {"P1"};
        job.suffix = "Clarinet";
        job.tempos = {50, 100};
        job.scoreTempo = 100;
        job.pcFolder = dir.filePath("pc/Duet");
        job.phoneFolder = "mtp://phone_1/Internal storage/Music/Duet/";
        exporter.start(job);
        QTRY_COMPARE_WITH_TIMEOUT(result, QString(), 10000);

        const QString slow = readAll(dir.filePath("pc/Duet/050 BPM (Clarinet).mp3"));
        QVERIFY2(slow.contains("tempo=\"50\"") && slow.contains("tempo=\"45\""), qPrintable(slow));
        QVERIFY(!slow.contains("Piano"));
        QVERIFY(readAll(dir.filePath("pc/Duet/100 BPM (Clarinet).mp3")).contains("tempo=\"100\""));
        // The song's folder was made on the phone, and both files went in.
        QCOMPARE(readAll(dir.filePath("phone/Internal storage/Music/Duet/050 BPM (Clarinet).mp3")), slow);
        QVERIFY(QFile::exists(dir.filePath("phone/Internal storage/Music/Duet/100 BPM (Clarinet).mp3")));
        QVERIFY(states.contains(qMakePair(0, Exporter::Rendering)));
        QVERIFY(states.contains(qMakePair(0, Exporter::Copying)));
        QCOMPARE(states.last(), qMakePair(1, Exporter::Done));

        // Again, into the folder that now exists, replacing the files.
        result = "unfinished";
        exporter.start(job);
        QTRY_COMPARE_WITH_TIMEOUT(result, QString(), 10000);
    }

    void exporterCanBeDestroyedMidRender() {
        // The app quitting while MuseScore runs must not report to a
        // half-destroyed exporter.
        QTemporaryDir dir;
        const QString slow = dir.filePath("slow");
        QVERIFY(makeExecutable(slow, "#!/bin/bash\nsleep 5\n"));
        Phones phones(fakeGio(dir.path()));
        bool finished = false;
        {
            Exporter exporter(&phones);
            connect(&exporter, &Exporter::finished, this, [&] { finished = true; });
            Exporter::Job job;
            job.museScore = slow;
            job.xml = duet;
            job.keep = {"P1"};
            job.tempos = {50};
                job.pcFolder = dir.filePath("pc");
            exporter.start(job);
            QTest::qWait(200);
            QVERIFY(exporter.running());
        }
        QVERIFY(!finished);
    }

    void exporterSaysWhatFailed() {
        QTemporaryDir dir;
        const QString broken = dir.filePath("broken");
        QVERIFY(makeExecutable(broken, "#!/bin/bash\necho 'cannot render' >&2\nexit 3\n"));
        Phones phones(fakeGio(dir.path()));
        Exporter exporter(&phones);
        QString result = "unfinished";
        connect(&exporter, &Exporter::finished, this, [&](const QString &error) { result = error; });
        Exporter::Job job;
        job.museScore = broken;
        job.xml = duet;
        job.keep = {"P1"};
        job.tempos = {50};
        job.pcFolder = dir.filePath("pc");
        exporter.start(job);
        QTRY_VERIFY(result != "unfinished");
        QVERIFY2(result.contains("cannot render"), qPrintable(result));
        QVERIFY(!exporter.running());
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowMakesTheMp3s() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        FakePicker picker;
        Backend backend(&picker, fakeMuseScore(dir.path()), fakeGio(dir.path()));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // The phone's Music folder is the default.
        QTRY_COMPARE(backend.phoneFolder(), QString("mtp://phone_1/Internal storage/Music/"));
        QCOMPARE(backend.phoneFolderLabel(), QString("Test Phone › Internal storage › Music"));

        QTest::keyClick(window, Qt::Key_O);
        QCOMPARE(picker.opened, 1);
        emit picker.openSelected(QUrl::fromLocalFile(dir.filePath("duet.musicxml")));
        QTRY_COMPARE(backend.scoreTitle(), QString("Test Duet"));
        QCOMPARE(backend.songFolder(), QString("Test Duet"));
        QCOMPARE(backend.scoreTempo(), 100.0);
        QCOMPARE(backend.parts().size(), 2);

        // 2 takes the piano out.
        QTest::keyClick(window, Qt::Key_2);
        QVERIFY(!backend.parts()[1].toMap().value("selected").toBool());
        auto *part = item(window->contentItem(), "part1");
        QVERIFY(part);
        QVERIFY(!part->property("checked").toBool());

        // T edits the tempos; typing a 2 there doesn't toggle a part.
        QTest::keyClick(window, Qt::Key_T);
        auto *tempos = item(window->contentItem(), "tempoField");
        QVERIFY(tempos->hasActiveFocus());
        QTest::keySequence(window, QKeySequence::SelectAll);
        for (const char key : QByteArray("50, 75, 100"))
            QTest::keyClick(window, key);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(backend.tempos(), (QVariantList{50, 75, 100}));
        QVERIFY(backend.parts()[0].toMap().value("selected").toBool());
        auto *hint = item(window->contentItem(), "tempoHint");
        QCOMPARE(hint->property("text").toString(), QString("3 MP3s, at 50 · 75 · 100 BPM."));

        // The count-in is on to begin with; C and M switch it and the click.
        auto *countIn = item(window->contentItem(), "countIn");
        auto *click = item(window->contentItem(), "click");
        QVERIFY(backend.countIn());
        QVERIFY(countIn->property("checked").toBool());
        QTest::keyClick(window, Qt::Key_C);
        QVERIFY(!backend.countIn());
        QVERIFY(!countIn->property("checked").toBool());
        QTest::keyClick(window, Qt::Key_C);
        QVERIFY(backend.countIn());
        QVERIFY(!backend.click());
        QTest::keyClick(window, Qt::Key_M);
        QVERIFY(backend.click());
        QVERIFY(click->property("checked").toBool());
        QCOMPARE(QSettings().value("click").toBool(), true);

        auto *start = item(window->contentItem(), "startButton");
        QCOMPARE(start->property("text").toString(), QString("Create 3 MP3s"));
        QTRY_VERIFY(backend.canStart());
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.running(), 10000);
        QCOMPARE(backend.messageIsError(), false);
        QCOMPARE(backend.message(), QString("3 MP3s copied to Test Phone › Internal storage › Music › Test Duet."));
        const QString song = dir.filePath("phone/Internal storage/Music/Test Duet/");
        for (const char *tempo : {"050", "075", "100"})
            QVERIFY2(QFile::exists(song + tempo + " BPM (Clarinet in B♭, click).mp3"), tempo);
        const QString kept = m_music.filePath("Play Along/Test Duet/075 BPM (Clarinet in B♭, click).mp3");
        QFile rendered(kept);
        QVERIFY(rendered.open(QIODevice::ReadOnly));
        // The fake MuseScore writes down the parts it was given.
        QVERIFY(rendered.readAll().contains("<part-name>Click"));
        QTest::keyClick(window, Qt::Key_M);
        QVERIFY(!backend.click());

        // The folder popup lists the phone's folders.
        auto *popup = window->findChild<QObject *>("folderPopup");
        QTest::keyClick(window, Qt::Key_F);
        QTRY_VERIFY(popup->property("opened").toBool());
        QTRY_COMPARE(backend.browseLocation(), QString("mtp://phone_1/Internal storage/Music/"));
        QTRY_COMPARE(backend.browseFolders(), QStringList{"Test Duet"});
        QTest::keyClick(window, Qt::Key_Backspace);
        QTRY_COMPARE(backend.browseFolders(), (QStringList{"Download", "Music"}));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!popup->property("visible").toBool());

        // N edits the song's folder; a score opened afterwards still names it.
        auto *songField = item(window->contentItem(), "songField");
        QTest::keyClick(window, Qt::Key_N);
        QVERIFY(songField->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_X);
        QCOMPARE(backend.songFolder(), QString("Test Duetx"));
        QTest::keyClick(window, Qt::Key_Return);
        QVERIFY(!songField->hasActiveFocus());
        QByteArray other = duet;
        write(dir.filePath("other.musicxml"), other.replace("Test Duet", "Other Song"));
        emit picker.openSelected(QUrl::fromLocalFile(dir.filePath("other.musicxml")));
        QTRY_COMPARE(backend.songFolder(), QString("Other Song"));
        QCOMPARE(songField->property("text").toString(), QString("Other Song"));

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

private:
    QTemporaryDir m_music;
};

QTEST_MAIN(PlayAlongTests)
#include "playalong_tests.moc"
