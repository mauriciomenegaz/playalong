#pragma once

// Adapted from Omacut (https://github.com/omacom/omacut, src/filepicker.h):
// the open dialog behind an interface, so tests can inject a fake.

#include <QList>
#include <QObject>
#include <QUrl>

class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    virtual ~FilePicker() = default;

    virtual void openScore() = 0;

signals:
    void openSelected(const QUrl &url);
    void failed(const QString &message);
};
