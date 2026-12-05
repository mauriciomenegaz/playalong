#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

// Reading and rewriting uncompressed MusicXML (score-partwise). Pure functions,
// so the tempo and part handling is tested without MuseScore.
namespace ScoreXml {

struct Part {
    QString id;
    QString name;
};

struct Info {
    QString title;
    QList<Part> parts;
    // The first tempo the score plays at, in quarter notes per minute; 0 when
    // the score has none, and MuseScore then plays it at 120.
    double tempo = 0;
};

// The tempo MuseScore plays a score without any tempo marking at.
constexpr double defaultTempo = 120;

// What rewrite adds to a score besides choosing parts and tempo.
struct Extras {
    // One bar of clicks before the music starts, at the starting tempo and
    // in the first time signature.
    bool countIn = false;
    // A wood block on every beat, higher on the first beat of each bar. A
    // beat is the time signature's lower number, except in 6/8, 9/8 and
    // 12/8, where it is a dotted quarter.
    bool click = false;
};

Info read(const QByteArray &xml, QString *error);

// The score with only the parts in keep, and every tempo multiplied by factor
// (0.5 plays it at half speed). A score with no tempo gets one, so it plays
// at factor times MuseScore's default rather than at the default itself.
// The clicks are a part of their own, added last.
QByteArray rewrite(const QByteArray &xml, const QStringList &keep, double factor, QString *error,
                   const Extras &extras = {});

} // namespace ScoreXml
