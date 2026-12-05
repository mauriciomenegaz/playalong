#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>

#include "exporter.h"
#include "scorexml.h"

class FilePicker;
class Phones;

// The window's state: the score and its parts, the tempos, the phone folder,
// and the MP3s being made.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool museScoreFound READ museScoreFound CONSTANT)
    Q_PROPERTY(bool gioFound READ gioFound CONSTANT)

    Q_PROPERTY(QString scorePath READ scorePath NOTIFY scoreChanged)
    Q_PROPERTY(QString scoreFile READ scoreFile NOTIFY scoreChanged)
    Q_PROPERTY(QString scoreTitle READ scoreTitle NOTIFY scoreChanged)
    Q_PROPERTY(double scoreTempo READ scoreTempo NOTIFY scoreChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QVariantList parts READ parts NOTIFY partsChanged)

    Q_PROPERTY(QString temposText READ temposText NOTIFY temposChanged)
    Q_PROPERTY(QVariantList tempos READ tempos NOTIFY temposChanged)
    Q_PROPERTY(bool temposValid READ temposValid NOTIFY temposChanged)
    // A bar of clicks before the music, and a click on every beat.
    Q_PROPERTY(bool countIn READ countIn WRITE setCountIn NOTIFY extrasChanged)
    Q_PROPERTY(bool click READ click WRITE setClick NOTIFY extrasChanged)

    Q_PROPERTY(QVariantList phones READ phones NOTIFY phonesChanged)
    Q_PROPERTY(QString phoneFolder READ phoneFolder NOTIFY phoneFolderChanged)
    Q_PROPERTY(QString phoneFolderLabel READ phoneFolderLabel NOTIFY phoneFolderChanged)
    Q_PROPERTY(bool phoneConnected READ phoneConnected NOTIFY phoneFolderChanged)
    // The folder the song's MP3s get, inside the phone folder and on the PC,
    // which also names the files. It starts as the score's title.
    Q_PROPERTY(QString songFolder READ songFolder NOTIFY songFolderChanged)
    Q_PROPERTY(QString pcFolder READ pcFolder NOTIFY songFolderChanged)

    // The folder browser: an empty location lists the phones themselves.
    Q_PROPERTY(QString browseLocation READ browseLocation NOTIFY browseChanged)
    Q_PROPERTY(QString browseLabel READ browseLabel NOTIFY browseChanged)
    Q_PROPERTY(QStringList browseFolders READ browseFolders NOTIFY browseChanged)
    Q_PROPERTY(bool browsing READ browsing NOTIFY browseChanged)
    Q_PROPERTY(QString browseError READ browseError NOTIFY browseChanged)

    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QVariantList steps READ steps NOTIFY stepsChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(bool messageIsError READ messageIsError NOTIFY messageChanged)
    Q_PROPERTY(bool canStart READ canStart NOTIFY canStartChanged)

public:
    explicit Backend(FilePicker *picker, const QString &museScore, const QString &gio, QObject *parent = nullptr);

    static QString defaultTempos() { return QStringLiteral("50, 60, 70, 80, 90, 100"); }
    // "50, 60, 70" as percentages from 10 to 200, sorted and without repeats;
    // empty when any piece of it isn't one.
    static QList<int> parseTempos(const QString &text);
    // Where the MP3s of a song are kept on the PC.
    static QString pcFolderFor(const QString &song);
    // A phone folder with the song's folder in it.
    static QString songLocation(const QString &folder, const QString &song);

    bool museScoreFound() const { return !m_museScore.isEmpty(); }
    bool gioFound() const;
    QString scorePath() const { return m_scorePath; }
    QString scoreFile() const;
    QString scoreTitle() const { return m_info.title; }
    double scoreTempo() const { return m_info.tempo > 0 ? m_info.tempo : ScoreXml::defaultTempo; }
    bool loading() const { return m_loading; }
    QVariantList parts() const;
    QString temposText() const { return m_temposText; }
    QVariantList tempos() const;
    bool temposValid() const { return !m_tempos.isEmpty(); }
    bool countIn() const { return m_extras.countIn; }
    bool click() const { return m_extras.click; }
    void setCountIn(bool on);
    void setClick(bool on);
    // The file names' note of what is in them: the parts when not all, and
    // the click. The count-in only adds a bar, so it isn't named.
    static QString fileSuffix(const QStringList &parts, bool click);
    QVariantList phones() const;
    QString phoneFolder() const { return m_phoneFolder; }
    QString phoneFolderLabel() const;
    bool phoneConnected() const;
    QString songFolder() const { return m_songFolder; }
    QString pcFolder() const { return pcFolderFor(m_songFolder); }
    QString browseLocation() const { return m_browseLocation; }
    QString browseLabel() const;
    QStringList browseFolders() const { return m_browseFolders; }
    bool browsing() const { return m_browsing; }
    QString browseError() const { return m_browseError; }
    bool running() const;
    QVariantList steps() const { return m_steps; }
    QString message() const { return m_message; }
    bool messageIsError() const { return m_messageIsError; }
    bool canStart() const;

    Q_INVOKABLE void openScore();
    Q_INVOKABLE void loadScore(const QString &path);
    Q_INVOKABLE void setPartSelected(int index, bool selected);
    Q_INVOKABLE void togglePart(int index);
    Q_INVOKABLE void setTempos(const QString &text);
    Q_INVOKABLE void setSongFolder(const QString &name);
    Q_INVOKABLE void browse(const QString &location);
    Q_INVOKABLE void browseInto(const QString &folder);
    Q_INVOKABLE void browseUp();
    Q_INVOKABLE void makeFolder(const QString &name);
    Q_INVOKABLE void useBrowsedFolder();
    Q_INVOKABLE void start();
    Q_INVOKABLE void cancel();

    Phones *phoneList() const { return m_phones; }

signals:
    void scoreChanged();
    void loadingChanged();
    void partsChanged();
    void temposChanged();
    void extrasChanged();
    void phonesChanged();
    void phoneFolderChanged();
    void songFolderChanged();
    void browseChanged();
    void runningChanged();
    void stepsChanged();
    void messageChanged();
    void canStartChanged();

private:
    void setMessage(const QString &message, bool error);
    void setScore(const QString &path, const QByteArray &xml);
    void setStepState(int index, Exporter::State state);
    void findDefaultFolder();
    QString partsSuffix() const;

    FilePicker *m_picker;
    QString m_museScore;
    Phones *m_phones;
    Exporter *m_exporter;

    QString m_scorePath;
    QByteArray m_xml;
    ScoreXml::Info m_info;
    QList<bool> m_selected;
    bool m_loading = false;
    int m_loadGeneration = 0;

    QString m_temposText;
    QList<int> m_tempos;
    ScoreXml::Extras m_extras;
    QString m_phoneFolder;
    QString m_songFolder;
    bool m_findingDefault = false;

    QString m_browseLocation;
    QStringList m_browseFolders;
    bool m_browsing = false;
    QString m_browseError;
    int m_browseGeneration = 0;

    QVariantList m_steps;
    QString m_message;
    bool m_messageIsError = false;
};
