#include "src/ui/messenger/paste_dir.h"

#include <QBuffer>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLatin1StringView>
#include <QLoggingCategory>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <cmath>

#include "src/core/image_decode.h"

namespace haoma::desktop::paste_dir {
namespace {

Q_LOGGING_CATEGORY(lcPaste, "haoma.paste")

constexpr QLatin1StringView kPrefix("haoma-paste-");
constexpr QLatin1StringView kName("image.png");
constexpr int kMaxShrinks = 6;
constexpr double kShrinkMargin = 0.9;
constexpr QFile::Permissions kOwnerOnly = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner;

struct State {
    QString root;
    bool any = false;
};

State& Current() {
    static State state;
    return state;
}

QString Base() {
#if defined(Q_OS_LINUX)
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (!runtime.isEmpty()) {
        return runtime;
    }
#endif
    return QStandardPaths::writableLocation(QStandardPaths::TempLocation);
}

bool MakeRoot(const QString& root) {
    const QFileInfo info(root);
    if (info.isSymLink()) {
        qCWarning(lcPaste) << "paste dir is a symlink; nothing written";
        return false;
    }
    if (!info.exists()) {
        const bool made = QDir().mkdir(root, kOwnerOnly);
        qCDebug(lcPaste) << "paste dir" << (made ? "made" : "could not be made");
        return made;
    }
    return info.isDir() && QFile::setPermissions(root, kOwnerOnly);
}

QByteArray Png(const QImage& image) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) {
        return {};
    }
    return bytes;
}

}  

void InitAt(const QString& root) {
    Current() = State{.root = root, .any = false};
    Empty();
}

void Init(const QString& instance) {
    const QString base = Base();
    InitAt(base.isEmpty() ? QString() : base + QLatin1Char('/') + kPrefix + instance);
}

QString Write(const QImage& image, qint64 maxBytes) {
    State& state = Current();
    if (state.root.isEmpty() || image.isNull() || !MakeRoot(state.root)) {
        qCDebug(lcPaste) << "pasted image: no paste dir or no picture; nothing written";
        return {};
    }
    QImage pixels = image_decode::PixelsOnly(image);
    QByteArray bytes = Png(pixels);
    for (int shrink = 0; bytes.size() > maxBytes && shrink < kMaxShrinks && !pixels.isNull(); ++shrink) {
        const double factor =
            std::sqrt(static_cast<double>(maxBytes) / static_cast<double>(bytes.size())) * kShrinkMargin;
        qCDebug(lcPaste) << "pasted image of" << bytes.size() << "bytes over the cap; scaled by" << factor;
        pixels = pixels.scaled(pixels.size() * factor, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        bytes = Png(pixels);
    }
    if (bytes.isEmpty() || bytes.size() > maxBytes) {
        qCDebug(lcPaste) << "pasted image: no PNG under the cap; nothing written";
        return {};
    }
    QTemporaryDir dir(state.root + QStringLiteral("/XXXXXX"));
    dir.setAutoRemove(false);
    if (!dir.isValid()) {
        qCDebug(lcPaste) << "pasted image: no subdir; nothing written";
        return {};
    }
    const QString path = dir.filePath(kName);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly) || file.write(bytes) != bytes.size()) {
        file.close();
        QDir(dir.path()).removeRecursively();
        qCDebug(lcPaste) << "pasted image: not written";
        return {};
    }
    file.close();
    state.any = true;
    qCDebug(lcPaste) << "pasted image written:" << bytes.size() << "bytes," << pixels.size();
    return path;
}

bool Holds(const QString& path) {
    const QString& root = Current().root;
    return !root.isEmpty() && path.startsWith(root + QLatin1Char('/'));
}

bool Any() { return Current().any; }

void Empty() {
    State& state = Current();
    state.any = false;
    const QFileInfo info(state.root);
    if (state.root.isEmpty() || !info.isDir() || info.isSymLink()) {
        return;
    }
    int removed = 0;
    for (const QFileInfo& entry :
         QDir(state.root).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
        if (entry.isDir() && !entry.isSymLink()) {
            QDir(entry.absoluteFilePath()).removeRecursively();
        } else {
            QFile::remove(entry.absoluteFilePath());
        }
        ++removed;
    }
    if (removed > 0) {
        qCDebug(lcPaste) << "paste dir emptied:" << removed << "pastes";
    }
}

}  
