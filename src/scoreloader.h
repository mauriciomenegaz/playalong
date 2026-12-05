#pragma once

#include <QByteArray>
#include <QString>
#include <functional>

class QObject;

// Reads a score as uncompressed MusicXML: a .musicxml or .xml file as it is,
// and anything else (.mscz, .mscx, .mxl) converted by MuseScore first, so one
// reader serves them all. Calls done with the XML, or with an error.
void loadScoreXml(QObject *context, const QString &museScore, const QString &path,
                  std::function<void(const QByteArray &xml, const QString &error)> done);

// Whether loading path needs MuseScore (and takes a few seconds).
bool scoreNeedsMuseScore(const QString &path);
