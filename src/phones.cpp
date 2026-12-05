#include "phones.h"

#include <QProcess>
#include <QRegularExpression>
#include <QUrl>

#include "tools.h"

namespace {

// gio, with its messages in English (see Tools::gioEnvironment).
QProcess *gio(QObject *context, const QString &program, const QStringList &arguments, Tools::Done done) {
    return Tools::run(context, program, arguments, done, Tools::gioEnvironment());
}

} // namespace

Phones::Phones(const QString &gio, QObject *parent) : QObject(parent), m_gio(gio) {}

Phones::~Phones() {
    if (m_monitor) {
        m_monitor->disconnect(this);
        m_monitor->kill();
        m_monitor->waitForFinished(1000);
    }
}

QVariantList Phones::devices() const {
    QVariantList list;
    for (const Device &device : m_devices)
        list << QVariantMap{{"name", device.name}, {"uri", device.uri}};
    return list;
}

void Phones::start() {
    if (!available() || m_monitor)
        return;
    // `gio mount -o` prints a line whenever a volume or mount comes or goes,
    // so the list follows the cable without polling.
    m_monitor = new QProcess(this);
    connect(m_monitor, &QProcess::readyReadStandardOutput, this, [this] {
        m_monitor->readAllStandardOutput();
        refresh();
    });
    m_monitor->start(m_gio, {"mount", "-o"});
    refresh();
}

void Phones::refresh() {
    if (!available())
        return;
    // Events come in bursts; one listing at a time, and one more after it if
    // anything happened meanwhile.
    if (m_refreshing) {
        m_refreshAgain = true;
        return;
    }
    m_refreshing = true;
    gio(this, m_gio, {"mount", "-li"}, [this](bool, const QString &out, const QString &) {
        m_refreshing = false;
        const QList<Device> found = parse(out);
        bool same = found.size() == m_devices.size();
        for (int i = 0; same && i < found.size(); ++i)
            same = found[i].uri == m_devices[i].uri && found[i].name == m_devices[i].name;
        if (!same) {
            m_devices = found;
            emit devicesChanged();
        }
        if (m_refreshAgain) {
            m_refreshAgain = false;
            refresh();
        }
    });
}

QList<Phones::Device> Phones::parse(const QString &mountList) {
    // A phone is a volume with an mtp:// activation root while unmounted, and
    // also a mount pointing there once mounted, under a less useful name.
    static const QRegularExpression volume("^Volume\\(\\d+\\):\\s*(.*)$");
    static const QRegularExpression activation("^\\s+activation_root=(mtp://.*)$");
    static const QRegularExpression mounted("^Mount\\(\\d+\\):\\s*(.*?) -> (mtp://.*)$");
    QList<Device> devices;
    auto add = [&](const QString &name, const QString &uri, bool preferName) {
        const QString key = root(uri);
        for (Device &device : devices) {
            if (device.uri == key) {
                if (preferName)
                    device.name = name;
                return;
            }
        }
        devices << Device{name, key};
    };
    QString volumeName;
    for (const QString &line : mountList.split('\n')) {
        if (auto match = volume.match(line); match.hasMatch()) {
            volumeName = match.captured(1).trimmed();
        } else if (auto match = activation.match(line); match.hasMatch()) {
            add(volumeName, match.captured(1).trimmed(), true);
        } else if (auto match = mounted.match(line); match.hasMatch()) {
            const QString uri = match.captured(2).trimmed();
            add(QUrl(uri).host().replace('_', ' '), uri, false);
        } else if (!line.startsWith(' ')) {
            volumeName.clear();
        }
    }
    return devices;
}

QString Phones::root(const QString &uri) {
    const qsizetype start = uri.indexOf("://");
    if (start < 0)
        return uri;
    const qsizetype slash = uri.indexOf('/', start + 3);
    return (slash < 0 ? uri : uri.left(slash)) + '/';
}

Phones::Device Phones::deviceFor(const QString &uri) const {
    const QString key = root(uri);
    for (const Device &device : m_devices)
        if (device.uri == key)
            return device;
    return {};
}

QString Phones::label(const QString &uri) const {
    const Device device = deviceFor(uri);
    QString name = device.name;
    if (name.isEmpty())
        name = QUrl(root(uri)).host().replace('_', ' ');
    QStringList parts{name};
    parts << uri.mid(root(uri).size()).split('/', Qt::SkipEmptyParts);
    return parts.join(QStringLiteral(" › "));
}

void Phones::mount(const QString &uri, std::function<void(const QString &error)> done) {
    // A folder on this computer needs no mounting.
    if (!uri.contains("://") || uri.startsWith("file://")) {
        done(QString());
        return;
    }
    gio(this, m_gio, {"mount", root(uri)}, [done](bool ok, const QString &, const QString &err) {
        // Mounting what is already mounted is the usual case, not an error.
        if (ok || err.contains("already mounted", Qt::CaseInsensitive))
            done(QString());
        else
            done(Tools::tail(err));
    });
}

void Phones::list(const QString &uri, std::function<void(const QStringList &, const QString &)> done) {
    if (!available()) {
        done({}, tr("gio is not installed, so phones can't be reached."));
        return;
    }
    mount(uri, [this, uri, done](const QString &error) {
        if (!error.isEmpty()) {
            done({}, error);
            return;
        }
        gio(this, m_gio, {"list", "-l", uri}, [done](bool ok, const QString &out, const QString &err) {
            if (!ok) {
                done({}, Tools::tail(err));
                return;
            }
            // Each line is: name <tab> size <tab> (type).
            QStringList folders;
            for (const QString &line : out.split('\n', Qt::SkipEmptyParts)) {
                const QStringList fields = line.split('\t');
                if (fields.size() >= 3 && fields.last() == QLatin1String("(directory)") && !fields.first().startsWith('.'))
                    folders << fields.first();
            }
            folders.sort(Qt::CaseInsensitive);
            done(folders, QString());
        });
    });
}

void Phones::makeFolder(const QString &uri, std::function<void(const QString &)> done) {
    gio(this, m_gio, {"mkdir", uri}, [done](bool ok, const QString &, const QString &err) {
        done(ok ? QString() : Tools::tail(err));
    });
}

void Phones::ensureFolder(const QString &uri, std::function<void(const QString &)> done) {
    mount(uri, [this, uri, done](const QString &error) {
        if (!error.isEmpty()) {
            done(error);
            return;
        }
        gio(this, m_gio, {"mkdir", uri}, [done](bool ok, const QString &, const QString &err) {
            done(ok || err.contains("exists", Qt::CaseInsensitive) ? QString() : Tools::tail(err));
        });
    });
}

void Phones::copy(const QString &file, const QString &folderUri, std::function<void(const QString &)> done) {
    // gvfs replaces a file of the same name on the phone, which is what
    // making the same tempo again wants.
    QString target = folderUri;
    if (!target.endsWith('/'))
        target += '/';
    mount(folderUri, [this, file, target, done](const QString &error) {
        if (!error.isEmpty()) {
            done(error);
            return;
        }
        gio(this, m_gio, {"copy", file, target}, [done](bool ok, const QString &, const QString &err) {
            done(ok ? QString() : Tools::tail(err));
        });
    });
}
