
#include "src/app/open_tabs.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QSaveFile>

#include <utility>

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcTabs, "haoma.app.tabs")

constexpr QChar kActiveMark = QLatin1Char('*');

bool HasControl(const QString& key) {
    for (const QChar c : key) {
        if (c.category() == QChar::Other_Control) {
            return true;
        }
    }
    return false;
}

bool Unfit(const QString& key) {
    if (key.isEmpty() || HasControl(key)) {
        return true;
    }
    const QStringList parts = key.split(QLatin1Char('/'));
    for (const QString& part : parts) {
        if (part.isEmpty() || part == QLatin1StringView(".") || part == QLatin1StringView("..")) {
            return true;
        }
    }
    return false;
}

}  

OpenTabs::OpenTabs(QString path) : path_(std::move(path)) {}

OpenTabsRead OpenTabs::Read() const {
    OpenTabsRead read;
    QFile file(path_);
    if (!file.exists()) {
        qCDebug(lcTabs) << "open tabs: no file";
        return read;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        qCDebug(lcTabs).noquote() << "open tabs: cannot read:" << file.errorString();
        return read;
    }
    const QString text = QString::fromUtf8(file.readAll());
    const QStringList lines = text.split(QLatin1Char('\n'));
    int left = 0;
    for (const QString& line : lines) {
        if (line.isEmpty()) {
            continue;
        }
        const bool marked = line.startsWith(kActiveMark);
        const QString key = marked ? line.mid(1) : line;
        if (Unfit(key)) {
            ++left;
            qCDebug(lcTabs).noquote() << "open tabs: line left out:" << key.toUtf8().toPercentEncoding("/");
            continue;
        }
        if (read.keys.contains(key)) {
            qCDebug(lcTabs).noquote() << "open tabs: a second line of a key left out:" << key;
            continue;
        }
        read.keys.append(key);
        if (marked && read.active.isEmpty()) {
            read.active = key;
        }
    }
    qCDebug(lcTabs) << "open tabs: read" << read.keys.size() << "left out" << left;
    return read;
}

bool OpenTabs::Write(const QStringList& keys, const QString& active) const {
    QByteArray bytes;
    for (const QString& key : keys) {
        if (Unfit(key)) {
            qCDebug(lcTabs).noquote() << "open tabs: key not written:" << key.toUtf8().toPercentEncoding("/");
            continue;
        }
        if (key == active) {
            bytes.append('*');
        }
        bytes.append(key.toUtf8());
        bytes.append('\n');
    }
    QDir().mkpath(QFileInfo(path_).absolutePath());
    QSaveFile file(path_);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        qCDebug(lcTabs).noquote() << "open tabs: cannot write:" << file.errorString();
        return false;
    }
    qCDebug(lcTabs) << "open tabs: written" << keys.size();
    return true;
}

void OpenTabs::Delete() const {
    if (QFile::exists(path_) && !QFile::remove(path_)) {
        qCDebug(lcTabs) << "open tabs: cannot delete";
        return;
    }
    qCDebug(lcTabs) << "open tabs: deleted";
}

}  
