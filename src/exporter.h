#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTemporaryDir>
#include <memory>

#include "scorexml.h"

class Phones;
class QProcess;

// Makes one MP3 per tempo: rewrites the score with the chosen parts at that
// tempo, has MuseScore render it, saves it on the PC, and copies it to the
// phone. One file at a time, so each step reports as it goes.
class Exporter : public QObject {
    Q_OBJECT

public:
    struct Job {
        QString museScore;
        QByteArray xml;       // the score as uncompressed MusicXML
        QStringList keep;     // part ids
        ScoreXml::Extras extras;
        QString suffix;       // the parts, for the file name; empty for all
        QList<int> tempos;    // percentages
        QString baseName;
        QString pcFolder;     // where the MP3s are kept on the PC
        QString phoneFolder;  // a gio location, made if missing; empty keeps them on the PC only
    };

    enum State { Waiting, Rendering, Copying, Done, Failed };
    Q_ENUM(State)

    explicit Exporter(Phones *phones, QObject *parent = nullptr);

    bool running() const { return m_running; }
    void start(const Job &job);
    void cancel();

    // "o-tannenbaum (Clarinet) - 050%.mp3": zero-padded so the files sort by
    // tempo, and without the characters Android's storage refuses.
    static QString fileName(const QString &baseName, const QString &suffix, int tempo);
    // A file or folder name Android's storage takes.
    static QString safeName(const QString &name);

signals:
    void stepChanged(int index, Exporter::State state);
    // An empty error means every file was made (and copied).
    void finished(const QString &error);

private:
    void next();
    void copy(const QString &file, int generation);
    void fail(const QString &error);

    Phones *m_phones;
    Job m_job;
    int m_index = 0;
    bool m_phoneFolderReady = false;
    bool m_running = false;
    std::unique_ptr<QTemporaryDir> m_work;
    QPointer<QProcess> m_process;
    // Bumped per job, so a late callback from a cancelled one is ignored.
    int m_generation = 0;
};
