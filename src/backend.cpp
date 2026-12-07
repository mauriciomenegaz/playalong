#include "backend.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

#include "filepicker.h"
#include "phones.h"
#include "scoreloader.h"
#include "tools.h"

Backend::Backend(FilePicker *picker, const QString &museScore, const QString &gio, QObject *parent)
    : QObject(parent), m_picker(picker), m_museScore(museScore), m_phones(new Phones(gio, this)),
      m_exporter(new Exporter(m_phones, this)) {
    QSettings settings;
    m_temposText = settings.value("tempos", defaultTempos()).toString();
    m_tempos = parseTempos(m_temposText);
    m_extras.countIn = settings.value("countIn", true).toBool();
    m_extras.click = settings.value("click", false).toBool();
    m_phoneFolder = settings.value("phoneFolder").toString();

    if (m_picker) {
        connect(m_picker, &FilePicker::openSelected, this, [this](const QUrl &url) { loadScore(url.toLocalFile()); });
        connect(m_picker, &FilePicker::failed, this, [this](const QString &error) { setMessage(error, true); });
    }
    connect(m_phones, &Phones::devicesChanged, this, [this] {
        findDefaultFolder();
        emit phonesChanged();
        emit phoneFolderChanged();
        emit canStartChanged();
        // The browser on a phone that was unplugged goes back to the phone list.
        if (!m_browseLocation.isEmpty() && m_phones->deviceFor(m_browseLocation).uri.isEmpty())
            browse(QString());
        else if (m_browseLocation.isEmpty())
            emit browseChanged();
    });
    connect(m_exporter, &Exporter::stepChanged, this, &Backend::setStepState);
    connect(m_exporter, &Exporter::finished, this, [this](const QString &error) {
        emit runningChanged();
        emit canStartChanged();
        if (!error.isEmpty())
            setMessage(error, true);
        else if (m_phoneFolder.isEmpty() || !phoneConnected())
            setMessage(tr("%Ln MP3s saved in %1.", "", m_steps.size()).arg(pcFolder()), false);
        else
            setMessage(tr("%Ln MP3s copied to %1.", "", m_steps.size())
                           .arg(m_phones->label(songLocation(m_phoneFolder, m_songFolder))), false);
    });
    m_phones->start();
}

QList<int> Backend::parseTempos(const QString &text) {
    QList<int> tempos;
    const QStringList pieces = QString(text).replace(';', ',').replace('%', ' ').split(QRegularExpression("[,\\s]+"), Qt::SkipEmptyParts);
    for (const QString &piece : pieces) {
        bool ok = false;
        const int tempo = piece.toInt(&ok);
        if (!ok || tempo < 10 || tempo > 200)
            return {};
        if (!tempos.contains(tempo))
            tempos << tempo;
    }
    std::sort(tempos.begin(), tempos.end());
    return tempos;
}

QString Backend::pcFolderFor(const QString &song) {
    // PLAYALONG_MUSIC_DIR stands in for ~/Music, so tests never write there.
    QString music = qEnvironmentVariable("PLAYALONG_MUSIC_DIR");
    if (music.isEmpty())
        music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    if (music.isEmpty())
        music = QDir::homePath() + "/Music";
    QString folder = music + "/Play Along";
    if (!song.isEmpty())
        folder += '/' + song;
    return folder;
}

QString Backend::songLocation(const QString &folder, const QString &song) {
    QString location = folder;
    if (!location.endsWith('/'))
        location += '/';
    return location + song + '/';
}

void Backend::findDefaultFolder() {
    // Without a folder chosen, the MP3s go to the phone's Music folder, in
    // the first storage that has one.
    if (!m_phoneFolder.isEmpty() || m_findingDefault || m_phones->deviceList().isEmpty())
        return;
    const QString phone = m_phones->deviceList().first().uri;
    m_findingDefault = true;
    m_phones->list(phone, [this, phone](const QStringList &storages, const QString &) {
        if (storages.isEmpty() || !m_phoneFolder.isEmpty()) {
            m_findingDefault = false;
            return;
        }
        const QString storage = phone + storages.first() + '/';
        m_phones->list(storage, [this, storage](const QStringList &folders, const QString &) {
            m_findingDefault = false;
            if (!m_phoneFolder.isEmpty())
                return;
            for (const QString &folder : folders) {
                if (folder.compare("Music", Qt::CaseInsensitive) == 0) {
                    m_phoneFolder = storage + folder + '/';
                    emit phoneFolderChanged();
                    emit canStartChanged();
                    return;
                }
            }
        });
    });
}

bool Backend::gioFound() const {
    return m_phones->available();
}

QString Backend::scoreFile() const {
    return QFileInfo(m_scorePath).fileName();
}

QVariantList Backend::parts() const {
    QVariantList list;
    for (int i = 0; i < m_info.parts.size(); ++i)
        list << QVariantMap{{"id", m_info.parts[i].id}, {"name", m_info.parts[i].name}, {"selected", m_selected.value(i)}};
    return list;
}

QVariantList Backend::tempos() const {
    QVariantList list;
    for (int tempo : m_tempos)
        list << tempo;
    return list;
}

QVariantList Backend::phones() const {
    return m_phones->devices();
}

QString Backend::phoneFolderLabel() const {
    return m_phoneFolder.isEmpty() ? QString() : m_phones->label(m_phoneFolder);
}

bool Backend::phoneConnected() const {
    return !m_phoneFolder.isEmpty() && !m_phones->deviceFor(m_phoneFolder).uri.isEmpty();
}

QString Backend::browseLabel() const {
    return m_browseLocation.isEmpty() ? QString() : m_phones->label(m_browseLocation);
}

bool Backend::running() const {
    return m_exporter->running();
}

bool Backend::canStart() const {
    return museScoreFound() && !m_xml.isEmpty() && !m_loading && !running() && temposValid()
        && m_selected.contains(true) && phoneConnected() && !m_songFolder.isEmpty();
}

void Backend::setMessage(const QString &message, bool error) {
    if (m_message == message && m_messageIsError == error)
        return;
    m_message = message;
    m_messageIsError = error;
    emit messageChanged();
}

void Backend::openScore() {
    if (m_picker && !running())
        m_picker->openScore();
}

void Backend::loadScore(const QString &path) {
    if (path.isEmpty() || running())
        return;
    const int generation = ++m_loadGeneration;
    const QString absolute = QFileInfo(path).absoluteFilePath();
    if (scoreNeedsMuseScore(path) && museScoreFound()) {
        m_loading = true;
        emit loadingChanged();
        emit canStartChanged();
        setMessage(tr("Reading %1…").arg(QFileInfo(path).fileName()), false);
    }
    loadScoreXml(this, m_museScore, absolute, [this, generation, absolute](const QByteArray &xml, const QString &error) {
        // A score opened while this one was still being read wins.
        if (generation != m_loadGeneration)
            return;
        if (m_loading) {
            m_loading = false;
            emit loadingChanged();
            emit canStartChanged();
        }
        if (!error.isEmpty())
            setMessage(error, true);
        else
            setScore(absolute, xml);
    });
}

void Backend::setScore(const QString &path, const QByteArray &xml) {
    QString error;
    const ScoreXml::Info info = ScoreXml::read(xml, &error);
    if (!error.isEmpty() || info.parts.isEmpty()) {
        setMessage(error.isEmpty() ? tr("This score has no parts.") : error, true);
        return;
    }
    m_scorePath = path;
    m_xml = xml;
    m_info = info;
    if (m_info.title.isEmpty())
        m_info.title = QFileInfo(path).completeBaseName();
    // Every part starts out in the MP3; the user takes out their own.
    m_selected = QList<bool>(m_info.parts.size(), true);
    m_songFolder = Exporter::safeName(m_info.title);
    emit songFolderChanged();
    m_steps.clear();
    emit scoreChanged();
    emit partsChanged();
    emit stepsChanged();
    emit canStartChanged();
    setMessage(QString(), false);
}

void Backend::setPartSelected(int index, bool selected) {
    if (index < 0 || index >= m_selected.size() || m_selected[index] == selected || running())
        return;
    m_selected[index] = selected;
    emit partsChanged();
    emit canStartChanged();
}

void Backend::togglePart(int index) {
    if (index >= 0 && index < m_selected.size())
        setPartSelected(index, !m_selected[index]);
}

void Backend::setTempos(const QString &text) {
    if (text == m_temposText)
        return;
    m_temposText = text;
    m_tempos = parseTempos(text);
    if (temposValid())
        QSettings().setValue("tempos", text);
    emit temposChanged();
    emit canStartChanged();
}

void Backend::setSongFolder(const QString &name) {
    const QString folder = Exporter::safeName(name);
    if (folder == m_songFolder)
        return;
    m_songFolder = folder;
    emit songFolderChanged();
    emit canStartChanged();
}

void Backend::browse(const QString &location) {
    const int generation = ++m_browseGeneration;
    m_browseLocation = location;
    m_browseFolders.clear();
    m_browseError.clear();
    if (location.isEmpty()) {
        m_browsing = false;
        emit browseChanged();
        return;
    }
    m_browsing = true;
    emit browseChanged();
    m_phones->list(location, [this, generation](const QStringList &folders, const QString &error) {
        if (generation != m_browseGeneration)
            return;
        m_browsing = false;
        m_browseFolders = folders;
        m_browseError = error;
        emit browseChanged();
    });
}

void Backend::browseInto(const QString &folder) {
    if (m_browseLocation.isEmpty()) {
        browse(folder); // a phone's location
        return;
    }
    QString location = m_browseLocation;
    if (!location.endsWith('/'))
        location += '/';
    browse(location + folder + '/');
}

void Backend::browseUp() {
    if (m_browseLocation.isEmpty())
        return;
    const QString root = Phones::root(m_browseLocation);
    QString location = m_browseLocation;
    if (location.endsWith('/'))
        location.chop(1);
    if (location.size() + 1 <= root.size()) {
        browse(QString());
        return;
    }
    browse(location.left(location.lastIndexOf('/') + 1));
}

void Backend::makeFolder(const QString &name) {
    const QString folder = name.trimmed();
    if (m_browseLocation.isEmpty() || folder.isEmpty() || folder.contains('/'))
        return;
    QString location = m_browseLocation;
    if (!location.endsWith('/'))
        location += '/';
    const QString created = location + folder + '/';
    m_browsing = true;
    emit browseChanged();
    m_phones->makeFolder(created, [this, created](const QString &error) {
        if (!error.isEmpty()) {
            m_browsing = false;
            m_browseError = error;
            emit browseChanged();
            return;
        }
        browse(created);
    });
}

void Backend::useBrowsedFolder() {
    // A phone's own root holds only its storages; files go inside one of them.
    if (m_browseLocation.isEmpty() || m_browseLocation == Phones::root(m_browseLocation))
        return;
    m_phoneFolder = m_browseLocation;
    QSettings().setValue("phoneFolder", m_phoneFolder);
    emit phoneFolderChanged();
    emit canStartChanged();
}

void Backend::setCountIn(bool on) {
    if (on == m_extras.countIn)
        return;
    m_extras.countIn = on;
    QSettings().setValue("countIn", on);
    emit extrasChanged();
}

void Backend::setClick(bool on) {
    if (on == m_extras.click)
        return;
    m_extras.click = on;
    QSettings().setValue("click", on);
    emit extrasChanged();
}

QString Backend::fileSuffix(const QStringList &parts, bool click) {
    // "click" stays English, so the same choice always makes the same file
    // names, whatever language the app is in.
    QStringList pieces = parts;
    if (click)
        pieces << QStringLiteral("click");
    return pieces.join(QStringLiteral(", "));
}

QString Backend::partsSuffix() const {
    // All parts need no mention; otherwise the file names say which, so a
    // run with other parts makes other files.
    QStringList names;
    if (m_selected.contains(false))
        for (int i = 0; i < m_info.parts.size(); ++i)
            if (m_selected[i])
                names << m_info.parts[i].name;
    return fileSuffix(names, m_extras.click);
}

void Backend::start() {
    if (!canStart())
        return;
    Exporter::Job job;
    job.museScore = m_museScore;
    job.xml = m_xml;
    for (int i = 0; i < m_info.parts.size(); ++i)
        if (m_selected[i])
            job.keep << m_info.parts[i].id;
    job.extras = m_extras;
    job.suffix = partsSuffix();
    job.tempos = m_tempos;
    job.scoreTempo = scoreTempo();
    job.pcFolder = pcFolder();
    job.phoneFolder = songLocation(m_phoneFolder, m_songFolder);

    m_steps.clear();
    for (int tempo : m_tempos)
        m_steps << QVariantMap{{"tempo", tempo},
                               {"bpm", Exporter::bpm(job.scoreTempo, tempo)},
                               {"file", Exporter::fileName(job.suffix, Exporter::bpm(job.scoreTempo, tempo))},
                               {"state", int(Exporter::Waiting)}};
    emit stepsChanged();
    setMessage(QString(), false);
    m_exporter->start(job);
    emit runningChanged();
    emit canStartChanged();
}

void Backend::cancel() {
    m_exporter->cancel();
}

void Backend::setStepState(int index, Exporter::State state) {
    if (index < 0 || index >= m_steps.size())
        return;
    QVariantMap step = m_steps[index].toMap();
    step["state"] = int(state);
    m_steps[index] = step;
    emit stepsChanged();
}
