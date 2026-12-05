#include "scorexml.h"

#include <QCoreApplication>
#include <QDomDocument>
#include <QRegularExpression>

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

QByteArray ScoreXml::rewrite(const QByteArray &xml, const QStringList &keep, double factor, QString *error) {
    QDomDocument document;
    if (!parse(&document, xml, error))
        return {};

    for (const QString &tag : {QStringLiteral("score-part"), QStringLiteral("part")}) {
        for (QDomElement &element : elements(document, tag)) {
            if (!keep.contains(element.attribute("id")))
                element.parentNode().removeChild(element);
        }
    }
    if (elements(document, "part").isEmpty()) {
        if (error)
            *error = QObject::tr("Pick at least one part.");
        return {};
    }

    bool hasTempo = false;
    for (QDomElement &sound : elements(document, "sound")) {
        bool ok = false;
        const double tempo = sound.attribute("tempo").toDouble(&ok);
        if (ok && tempo > 0) {
            sound.setAttribute("tempo", number(tempo * factor));
            hasTempo = true;
        }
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
        hasTempo = true;
    }

    if (!hasTempo) {
        // <sound> may stand directly in a measure; the first measure of the
        // first part is where a score's starting tempo belongs.
        QDomElement measure = document.documentElement().firstChildElement("part").firstChildElement("measure");
        if (!measure.isNull()) {
            QDomElement sound = document.createElement("sound");
            sound.setAttribute("tempo", number(defaultTempo * factor));
            QDomNode before = measure.firstChildElement("attributes");
            if (before.isNull())
                measure.insertBefore(sound, measure.firstChild());
            else
                measure.insertAfter(sound, before);
        }
    }

    return document.toByteArray(-1);
}
