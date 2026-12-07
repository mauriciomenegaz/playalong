#include "exporter.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>

#include "phones.h"
#include "scorexml.h"
#include "tools.h"

Exporter::Exporter(Phones *phones, QObject *parent) : QObject(parent), m_phones(phones) {}

QString Exporter::safeName(const QString &name) {
    static const QRegularExpression unsafe("[<>:\"/\\\\|?*\\x00-\\x1f]");
    return QString(name).replace(unsafe, QStringLiteral("-")).simplified();
}

int Exporter::bpm(double scoreTempo, int percent) {
    return qRound(scoreTempo * percent / 100.0);
}

QString Exporter::fileName(const QString &suffix, int bpm) {
    QString name = QStringLiteral("%1 BPM").arg(bpm, 3, 10, QChar('0'));
    if (!suffix.isEmpty())
        name += QStringLiteral(" (%1)").arg(suffix);
    name += QStringLiteral(".mp3");
    return safeName(name);
}

void Exporter::start(const Job &job) {
    if (m_running)
        return;
    m_job = job;
    m_index = 0;
    m_phoneFolderReady = false;
    m_work = std::make_unique<QTemporaryDir>();
    if (!m_work->isValid() || !QDir().mkpath(job.pcFolder)) {
        m_running = true;
        fail(tr("Could not create the folder %1.").arg(job.pcFolder));
        return;
    }
    m_running = true;
    ++m_generation;
    for (int i = 0; i < job.tempos.size(); ++i)
        emit stepChanged(i, Waiting);
    next();
}

void Exporter::cancel() {
    if (!m_running)
        return;
    ++m_generation;
    if (m_process)
        m_process->kill();
    m_running = false;
    m_work.reset();
    emit finished(tr("Stopped."));
}

void Exporter::fail(const QString &error) {
    emit stepChanged(m_index, Failed);
    ++m_generation;
    m_running = false;
    m_work.reset();
    emit finished(error);
}

void Exporter::next() {
    if (m_index >= m_job.tempos.size()) {
        m_running = false;
        m_work.reset();
        emit finished(QString());
        return;
    }

    const int tempo = m_job.tempos[m_index];
    QString error;
    const QByteArray xml = ScoreXml::rewrite(m_job.xml, m_job.keep, tempo / 100.0, &error, m_job.extras);
    if (xml.isEmpty()) {
        fail(error);
        return;
    }
    const QString input = m_work->filePath(QStringLiteral("score-%1.musicxml").arg(tempo));
    const QString rendered = m_work->filePath(QStringLiteral("score-%1.mp3").arg(tempo));
    QFile file(input);
    if (!file.open(QIODevice::WriteOnly) || file.write(xml) != xml.size()) {
        fail(tr("Could not write a temporary file."));
        return;
    }
    file.close();

    emit stepChanged(m_index, Rendering);
    const int generation = m_generation;
    m_process = Tools::museScore(this, m_job.museScore, input, rendered,
                                 [this, generation, rendered, tempo](bool ok, const QString &, const QString &err) {
        if (generation != m_generation)
            return;
        QFile mp3(rendered);
        if (!ok || !mp3.open(QIODevice::ReadOnly) || mp3.size() == 0) {
            const QString detail = Tools::tail(err);
            fail(detail.isEmpty() ? tr("MuseScore could not make the MP3.")
                                  : tr("MuseScore could not make the MP3: %1").arg(detail));
            return;
        }

        // Saved whole or not at all, so an MP3 cut short never replaces a good one.
        const QString kept = QDir(m_job.pcFolder).filePath(fileName(m_job.suffix, bpm(m_job.scoreTempo, tempo)));
        QSaveFile save(kept);
        save.setDirectWriteFallback(false);
        if (!save.open(QIODevice::WriteOnly) || save.write(mp3.readAll()) != mp3.size() || !save.commit()) {
            fail(tr("Could not save %1.").arg(kept));
            return;
        }

        if (m_job.phoneFolder.isEmpty()) {
            emit stepChanged(m_index, Done);
            ++m_index;
            next();
            return;
        }
        emit stepChanged(m_index, Copying);
        if (m_phoneFolderReady) {
            copy(kept, generation);
            return;
        }
        m_phones->ensureFolder(m_job.phoneFolder, [this, generation, kept](const QString &error) {
            if (generation != m_generation)
                return;
            if (!error.isEmpty()) {
                fail(tr("Could not make the folder on the phone: %1").arg(error));
                return;
            }
            m_phoneFolderReady = true;
            copy(kept, generation);
        });
    });
}

void Exporter::copy(const QString &file, int generation) {
    m_phones->copy(file, m_job.phoneFolder, [this, generation](const QString &error) {
        if (generation != m_generation)
            return;
        if (!error.isEmpty()) {
            fail(tr("Could not copy to the phone: %1").arg(error));
            return;
        }
        emit stepChanged(m_index, Done);
        ++m_index;
        next();
    });
}
