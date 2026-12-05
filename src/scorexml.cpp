#include "scorexml.h"

#include <QCoreApplication>
#include <QDomDocument>
#include <QRegularExpression>
#include <algorithm>

namespace {

bool parse(QDomDocument *document, const QByteArray &xml, QString *error) {
    const QDomDocument::ParseResult result = document->setContent(xml);
    if (!result) {
        if (error)
            *error = QObject::tr("This is not a MusicXML file: %1")
                         .arg(result.errorMessage);
        return false;
    }
    if (document->documentElement().tagName() != QLatin1String("score-partwise")) {
        if (error)
            *error = QObject::tr("This MusicXML layout is not supported.");
        return false;
    }
    return true;
}

QList<QDomElement> elements(const QDomDocument &document, const QString &tag) {
    QList<QDomElement> found;
    const QDomNodeList nodes = document.elementsByTagName(tag);
    for (int i = 0; i < nodes.size(); ++i)
        found << nodes.at(i).toElement();
    return found;
}

QString number(double value) {
    return QString::number(value, 'f', 2).remove(QRegularExpression("\\.?0+$"));
}


QList<QDomElement> children(const QDomElement &parent, const QString &tag) {
    QList<QDomElement> found;
    for (QDomElement child = parent.firstChildElement(tag); !child.isNull(); child = child.nextSiblingElement(tag))
        found << child;
    return found;
}

QDomElement textElement(QDomDocument &document, const QString &tag, const QString &text) {
    QDomElement element = document.createElement(tag);
    element.appendChild(document.createTextNode(text));
    return element;
}

// The elements in a measure that set its tempo: a <sound tempo>, or a
// metronome mark, which MuseScore plays when there is no <sound tempo>. The
// whole <direction> when they are in one, so a copy keeps the mark.
QList<QDomElement> tempoMarks(const QDomElement &measure) {
    QList<QDomElement> marks;
    const auto add = [&](QDomElement element) {
        for (QDomNode up = element.parentNode(); !up.isNull() && up != measure; up = up.parentNode()) {
            if (up.nodeName() == QLatin1String("direction")) {
                element = up.toElement();
                break;
            }
        }
        if (!marks.contains(element))
            marks << element;
    };
    const QDomNodeList sounds = measure.elementsByTagName("sound");
    for (int i = 0; i < sounds.size(); ++i)
        if (sounds.at(i).toElement().attribute("tempo").toDouble() > 0)
            add(sounds.at(i).toElement());
    const QDomNodeList perMinutes = measure.elementsByTagName("per-minute");
    static const QRegularExpression digit("[0-9]");
    for (int i = 0; i < perMinutes.size(); ++i)
        if (perMinutes.at(i).toElement().text().contains(digit))
            add(perMinutes.at(i).toElement());
    return marks;
}

// Puts node at the start of a measure, after its <attributes>, which is
// where a measure's tempo belongs.
void insertAtStart(QDomElement measure, const QDomNode &node) {
    const QDomElement attributes = measure.firstChildElement("attributes");
    if (attributes.isNull())
        measure.insertBefore(node, measure.firstChild());
    else
        measure.insertAfter(node, attributes);
}

struct Meter {
    int divisions = 1;
    int beats = 4;
    int beatType = 4;
    // A whole bar of this meter, in divisions.
    int bar() const { return beatType > 0 ? divisions * 4 * beats / beatType : 0; }
    // 6/8, 9/8 and 12/8 are counted in dotted quarters, everything else in
    // the time signature's lower number.
    int beat() const {
        if (beatType == 8 && beats > 3 && beats % 3 == 0)
            return divisions * 3 / 2;
        return beatType > 0 ? divisions * 4 / beatType : 0;
    }
    bool operator==(const Meter &other) const {
        return divisions == other.divisions && beats == other.beats && beatType == other.beatType;
    }
};

void readMeter(const QDomElement &attributes, Meter *meter) {
    bool ok = false;
    const int divisions = attributes.firstChildElement("divisions").text().toInt(&ok);
    if (ok && divisions > 0)
        meter->divisions = divisions;
    const QDomElement time = attributes.firstChildElement("time");
    if (time.isNull() || time.firstChildElement("beats").isNull())
        return;
    // "3+2" is five beats.
    int beats = 0;
    for (const QString &piece : time.firstChildElement("beats").text().split('+'))
        beats += piece.trimmed().toInt();
    const int beatType = time.firstChildElement("beat-type").text().toInt();
    if (beats > 0 && beatType > 0) {
        meter->beats = beats;
        meter->beatType = beatType;
    }
}

// How long a measure really is, which is shorter than its time signature in
// a pickup bar.
int measureLength(const QDomElement &measure) {
    int position = 0, length = 0;
    for (QDomElement child = measure.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
        const int duration = child.firstChildElement("duration").text().toInt();
        const QString tag = child.tagName();
        if (tag == QLatin1String("note")) {
            if (child.firstChildElement("chord").isNull() && child.firstChildElement("grace").isNull()
                && child.firstChildElement("cue").isNull())
                position += duration;
        } else if (tag == QLatin1String("backup")) {
            position -= duration;
        } else if (tag == QLatin1String("forward")) {
            position += duration;
        }
        length = std::max(length, position);
    }
    return length;
}

// The written note value of a duration, so the click part reads as music;
// nothing when it has none.
void addType(QDomDocument &document, QDomElement note, int duration, int divisions) {
    static const struct { double quarters; const char *type; int dots; } values[] = {
        {6, "whole", 1}, {4, "whole", 0}, {3, "half", 1}, {2, "half", 0}, {1.5, "quarter", 1},
        {1, "quarter", 0}, {0.75, "eighth", 1}, {0.5, "eighth", 0}, {0.375, "16th", 1},
        {0.25, "16th", 0}, {0.125, "32nd", 0},
    };
    const double quarters = double(duration) / divisions;
    for (const auto &value : values) {
        if (qFuzzyCompare(quarters, value.quarters)) {
            note.appendChild(textElement(document, "type", value.type));
            for (int i = 0; i < value.dots; ++i)
                note.appendChild(document.createElement("dot"));
            return;
        }
    }
}

QDomElement rest(QDomDocument &document, int duration, int divisions, int staff = 0) {
    QDomElement note = document.createElement("note");
    note.appendChild(document.createElement("rest"));
    note.appendChild(textElement(document, "duration", QString::number(duration)));
    note.appendChild(textElement(document, "voice", "1"));
    addType(document, note, duration, divisions);
    if (staff > 0)
        note.appendChild(textElement(document, "staff", QString::number(staff)));
    return note;
}

const QString clickHigh = QStringLiteral("-I1");
const QString clickLow = QStringLiteral("-I2");

QDomElement click(QDomDocument &document, const QString &partId, const QString &instrument, int duration, int divisions) {
    QDomElement note = document.createElement("note");
    QDomElement unpitched = document.createElement("unpitched");
    unpitched.appendChild(textElement(document, "display-step", "E"));
    unpitched.appendChild(textElement(document, "display-octave", "4"));
    note.appendChild(unpitched);
    note.appendChild(textElement(document, "duration", QString::number(duration)));
    QDomElement use = document.createElement("instrument");
    use.setAttribute("id", partId + instrument);
    note.appendChild(use);
    note.appendChild(textElement(document, "voice", "1"));
    addType(document, note, duration, divisions);
    return note;
}

// Fills a measure of the click part: a click per beat, or silence. A bar
// shorter than the time signature (a pickup) is counted from its end, so its
// clicks fall on the beats it really starts on, and its first one isn't
// accented.
void fillClicks(QDomDocument &document, QDomElement measure, const QString &partId, int length,
                const Meter &meter, bool clicks) {
    const int beat = meter.beat();
    if (length <= 0)
        return;
    if (!clicks || beat <= 0) {
        QDomElement silence = rest(document, length, meter.divisions);
        silence.firstChildElement("rest").setAttribute("measure", "yes");
        measure.appendChild(silence);
        return;
    }
    const bool whole = length == meter.bar();
    int position = whole ? 0 : length % beat;
    if (position > 0)
        measure.appendChild(rest(document, position, meter.divisions));
    for (; position + beat <= length; position += beat)
        measure.appendChild(click(document, partId, whole && position == 0 ? clickHigh : clickLow,
                                  beat, meter.divisions));
    if (position < length)
        measure.appendChild(rest(document, length - position, meter.divisions));
}

QString unusedPartId(const QDomDocument &document) {
    QStringList used;
    for (const QString &tag : {QStringLiteral("score-part"), QStringLiteral("part")})
        for (const QDomElement &element : elements(document, tag))
            used << element.attribute("id");
    QString id = QStringLiteral("PLAYALONG-CLICK");
    for (int n = 2; used.contains(id); ++n)
        id = QStringLiteral("PLAYALONG-CLICK%1").arg(n);
    return id;
}

// A wood block part, bar for bar with the first part: its measures, time
// signatures and barlines (repeats among them), with a click on every beat
// when clicks is true and silence otherwise.
QString addClickPart(QDomDocument &document, bool clicks) {
    QDomElement root = document.documentElement();
    const QString id = unusedPartId(document);

    QDomElement scorePart = document.createElement("score-part");
    scorePart.setAttribute("id", id);
    scorePart.appendChild(textElement(document, "part-name", "Click"));
    // General MIDI's high and low wood blocks, numbered from 1 as MusicXML
    // does.
    const QList<std::pair<QString, QString>> blocks{{clickHigh, "Hi Wood Block"}, {clickLow, "Low Wood Block"}};
    for (const auto &[suffix, name] : blocks) {
        QDomElement instrument = document.createElement("score-instrument");
        instrument.setAttribute("id", id + suffix);
        instrument.appendChild(textElement(document, "instrument-name", name));
        scorePart.appendChild(instrument);
    }
    for (const auto &[suffix, name] : blocks) {
        QDomElement midi = document.createElement("midi-instrument");
        midi.setAttribute("id", id + suffix);
        midi.appendChild(textElement(document, "midi-channel", "10"));
        midi.appendChild(textElement(document, "midi-unpitched", suffix == clickHigh ? "77" : "78"));
        scorePart.appendChild(midi);
    }
    root.firstChildElement("part-list").appendChild(scorePart);

    QDomElement part = document.createElement("part");
    part.setAttribute("id", id);
    Meter meter;
    bool first = true;
    for (const QDomElement &source : children(root.firstChildElement("part"), "measure")) {
        const Meter before = meter;
        QDomElement time;
        for (const QDomElement &attributes : children(source, "attributes")) {
            readMeter(attributes, &meter);
            if (!attributes.firstChildElement("time").isNull())
                time = attributes.firstChildElement("time");
        }

        QDomElement measure = document.createElement("measure");
        for (const QString &name : {QStringLiteral("number"), QStringLiteral("implicit")})
            if (source.hasAttribute(name))
                measure.setAttribute(name, source.attribute(name));
        const QList<QDomElement> barlines = children(source, "barline");
        for (const QDomElement &barline : barlines)
            if (barline.attribute("location") == QLatin1String("left"))
                measure.appendChild(barline.cloneNode());

        if (first || !(meter == before)) {
            QDomElement attributes = document.createElement("attributes");
            attributes.appendChild(textElement(document, "divisions", QString::number(meter.divisions)));
            if (!time.isNull()) {
                attributes.appendChild(time.cloneNode());
            } else if (first) {
                QDomElement common = document.createElement("time");
                common.appendChild(textElement(document, "beats", QString::number(meter.beats)));
                common.appendChild(textElement(document, "beat-type", QString::number(meter.beatType)));
                attributes.appendChild(common);
            }
            if (first) {
                QDomElement clef = document.createElement("clef");
                clef.appendChild(textElement(document, "sign", "percussion"));
                attributes.appendChild(clef);
                QDomElement staff = document.createElement("staff-details");
                staff.appendChild(textElement(document, "staff-lines", "1"));
                attributes.appendChild(staff);
            }
            measure.appendChild(attributes);
        }
        if (first) {
            // Forte: clear over a duet without drowning it.
            QDomElement direction = document.createElement("direction");
            QDomElement type = document.createElement("direction-type");
            QDomElement dynamics = document.createElement("dynamics");
            dynamics.appendChild(document.createElement("f"));
            type.appendChild(dynamics);
            direction.appendChild(type);
            QDomElement sound = document.createElement("sound");
            sound.setAttribute("dynamics", "100");
            direction.appendChild(sound);
            measure.appendChild(direction);
        }

        const int length = measureLength(source);
        fillClicks(document, measure, id, length > 0 ? length : meter.bar(), meter, clicks);
        for (const QDomElement &barline : barlines)
            if (barline.attribute("location") != QLatin1String("left"))
                measure.appendChild(barline.cloneNode());
        part.appendChild(measure);
        first = false;
    }
    root.appendChild(part);
    return id;
}

// Whether a repeat goes back to the very start of the music, which is a
// backward repeat with no forward one before it. With a count-in bar in
// front, the start would then be the count-in.
bool repeatsFromStart(const QDomElement &part) {
    for (const QDomElement &measure : children(part, "measure")) {
        for (const QDomElement &barline : children(measure, "barline")) {
            const QString direction = barline.firstChildElement("repeat").attribute("direction");
            if (direction == QLatin1String("forward"))
                return false;
            if (direction == QLatin1String("backward"))
                return true;
        }
    }
    return false;
}

// A bar before the first one in every part: rests, clicks in the click part,
// and the first bar's attributes and tempo, so it plays in the starting
// time signature and tempo.
void addCountIn(QDomDocument &document, const QString &clickId) {
    QDomElement root = document.documentElement();
    const bool addForwardRepeat = repeatsFromStart(root.firstChildElement("part"));
    for (QDomElement &part : children(root, "part")) {
        QDomElement first = part.firstChildElement("measure");
        if (first.isNull())
            continue;
        QDomElement countIn = document.createElement("measure");
        countIn.setAttribute("number", "0");
        countIn.setAttribute("implicit", "yes");

        Meter meter;
        int staves = 1;
        const QDomElement attributes = first.firstChildElement("attributes");
        if (!attributes.isNull()) {
            readMeter(attributes, &meter);
            staves = std::max(1, attributes.firstChildElement("staves").text().toInt());
            countIn.appendChild(first.removeChild(attributes));
        }
        for (const QDomElement &mark : tempoMarks(first))
            countIn.appendChild(mark.cloneNode());
        // The click part's loudness comes first, so the count-in has it too.
        if (part.attribute("id") == clickId)
            for (const QDomElement &direction : children(first, "direction"))
                countIn.appendChild(first.removeChild(direction));

        if (part.attribute("id") == clickId) {
            fillClicks(document, countIn, clickId, meter.bar(), meter, true);
        } else {
            for (int staff = 1; staff <= staves; ++staff) {
                if (staff > 1) {
                    QDomElement backup = document.createElement("backup");
                    backup.appendChild(textElement(document, "duration", QString::number(meter.bar())));
                    countIn.appendChild(backup);
                }
                QDomElement silence = rest(document, meter.bar(), meter.divisions, staves > 1 ? staff : 0);
                silence.firstChildElement("rest").setAttribute("measure", "yes");
                countIn.appendChild(silence);
            }
        }

        if (addForwardRepeat) {
            QDomElement barline = document.createElement("barline");
            barline.setAttribute("location", "left");
            barline.appendChild(textElement(document, "bar-style", "heavy-light"));
            QDomElement repeat = document.createElement("repeat");
            repeat.setAttribute("direction", "forward");
            barline.appendChild(repeat);
            first.insertBefore(barline, first.firstChild());
        }
        part.insertBefore(countIn, first);
    }
}

} // namespace

ScoreXml::Info ScoreXml::read(const QByteArray &xml, QString *error) {
    Info info;
    QDomDocument document;
    if (!parse(&document, xml, error))
        return info;

    const QDomElement root = document.documentElement();
    info.title = root.firstChildElement("work").firstChildElement("work-title").text().trimmed();
    if (info.title.isEmpty())
        info.title = root.firstChildElement("movement-title").text().trimmed();

    for (const QDomElement &part : elements(document, "score-part")) {
        QString name = part.firstChildElement("part-name").text().simplified();
        if (name.isEmpty())
            name = part.firstChildElement("score-instrument").firstChildElement("instrument-name").text().simplified();
        if (name.isEmpty())
            name = part.attribute("id");
        info.parts << Part{part.attribute("id"), name};
    }

    // MuseScore plays a <sound tempo> when there is one, and the metronome
    // mark otherwise.
    for (const QDomElement &sound : elements(document, "sound")) {
        bool ok = false;
        const double tempo = sound.attribute("tempo").toDouble(&ok);
        if (ok && tempo > 0) {
            info.tempo = tempo;
            return info;
        }
    }
    static const QRegularExpression digits("[0-9]+(\\.[0-9]+)?");
    for (const QDomElement &perMinute : elements(document, "per-minute")) {
        const QRegularExpressionMatch match = digits.match(perMinute.text());
        if (match.hasMatch()) {
            info.tempo = match.captured().toDouble();
            break;
        }
    }
    return info;
}

QByteArray ScoreXml::rewrite(const QByteArray &xml, const QStringList &keep, double factor, QString *error,
                             const Extras &extras) {
    QDomDocument document;
    if (!parse(&document, xml, error))
        return {};
    QDomElement root = document.documentElement();

    QList<QDomElement> kept, removed;
    for (const QDomElement &part : children(root, "part"))
        (keep.contains(part.attribute("id")) ? kept : removed) << part;
    if (kept.isEmpty()) {
        if (error)
            *error = QObject::tr("Pick at least one part.");
        return {};
    }

    // A tempo change written only in a part that goes would go with it, so
    // it moves to the first part that stays, at the start of its measure.
    const QList<QDomElement> target = children(kept.first(), "measure");
    for (const QDomElement &part : removed) {
        const QList<QDomElement> measures = children(part, "measure");
        for (int i = 0; i < measures.size() && i < target.size(); ++i) {
            const QList<QDomElement> marks = tempoMarks(measures[i]);
            if (marks.isEmpty())
                continue;
            bool covered = false;
            for (const QDomElement &other : kept)
                covered = covered || !tempoMarks(children(other, "measure").value(i)).isEmpty();
            if (!covered)
                for (const QDomElement &mark : marks)
                    insertAtStart(target[i], mark.cloneNode());
        }
    }

    for (QDomElement &part : removed)
        root.removeChild(part);
    for (QDomElement &scorePart : elements(document, "score-part"))
        if (!keep.contains(scorePart.attribute("id")))
            scorePart.parentNode().removeChild(scorePart);

    for (QDomElement &sound : elements(document, "sound")) {
        bool ok = false;
        const double tempo = sound.attribute("tempo").toDouble(&ok);
        if (ok && tempo > 0)
            sound.setAttribute("tempo", number(tempo * factor));
    }

    // The metronome mark shows the tempo, and is what MuseScore plays when a
    // score has no <sound tempo>. Its number may come with text ("c. 100").
    static const QRegularExpression digits("[0-9]+(\\.[0-9]+)?");
    for (QDomElement &perMinute : elements(document, "per-minute")) {
        const QString text = perMinute.text();
        const QRegularExpressionMatch match = digits.match(text);
        if (!match.hasMatch())
            continue;
        QString scaled = text;
        scaled.replace(match.capturedStart(), match.capturedLength(), number(match.captured().toDouble() * factor));
        while (perMinute.hasChildNodes())
            perMinute.removeChild(perMinute.firstChild());
        perMinute.appendChild(document.createTextNode(scaled));
    }

    // MuseScore plays the start of a score at its default tempo until the
    // first tempo mark, so a score whose first bar has none gets one there.
    bool startsWithTempo = false;
    for (const QDomElement &part : kept)
        startsWithTempo = startsWithTempo || !tempoMarks(part.firstChildElement("measure")).isEmpty();
    QDomElement firstMeasure = kept.first().firstChildElement("measure");
    if (!startsWithTempo && !firstMeasure.isNull()) {
        QDomElement sound = document.createElement("sound");
        sound.setAttribute("tempo", number(defaultTempo * factor));
        insertAtStart(firstMeasure, sound);
    }

    if (extras.click || extras.countIn) {
        const QString clickId = addClickPart(document, extras.click);
        if (extras.countIn)
            addCountIn(document, clickId);
    }

    return document.toByteArray(-1);
}
