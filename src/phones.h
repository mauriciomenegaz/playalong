#pragma once

#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVariantList>
#include <functional>

class QProcess;

// Android phones connected by USB in "File transfer" mode, through gvfs's MTP
// support and its gio command. Phones don't show up as a disk: gvfs talks MTP
// to them, mounts them on demand, and copies files the way MTP allows (no
// write-then-rename, so no QSaveFile on the phone).
class Phones : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)

public:
    struct Device {
        QString name;
        QString uri; // mtp://host/
    };

    explicit Phones(const QString &gio, QObject *parent = nullptr);
    ~Phones() override;

    bool available() const { return !m_gio.isEmpty(); }
    QVariantList devices() const;
    QList<Device> deviceList() const { return m_devices; }

    // Follows phones being plugged in and out, from gio's own events.
    void start();
    void refresh();

    // The folders in uri, mounting its phone first.
    void list(const QString &uri, std::function<void(const QStringList &folders, const QString &error)> done);
    void makeFolder(const QString &uri, std::function<void(const QString &error)> done);
    // Makes the folder unless it is there already.
    void ensureFolder(const QString &uri, std::function<void(const QString &error)> done);
    // Copies a local file into the folder at uri, replacing one of the same name.
    void copy(const QString &file, const QString &folderUri, std::function<void(const QString &error)> done);

    // "motorola edge 50 neo › Music › Duets" for a folder on a phone.
    QString label(const QString &uri) const;
    // The phone a folder is on, or an empty uri when it isn't connected.
    Device deviceFor(const QString &uri) const;

    static QList<Device> parse(const QString &mountList);
    static QString root(const QString &uri);

signals:
    void devicesChanged();

private:
    void mount(const QString &uri, std::function<void(const QString &error)> done);

    QString m_gio;
    QList<Device> m_devices;
    QPointer<QProcess> m_monitor;
    bool m_refreshing = false;
    bool m_refreshAgain = false;
};
