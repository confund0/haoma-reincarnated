
#include "src/notes/notes_disk.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QMimeDatabase>
#include <QUrl>

#include <algorithm>
#include <array>

#include "src/core/events_map.h"
#include "src/notes/notes_picture.h"

namespace haoma::desktop::notes {
namespace {

Q_LOGGING_CATEGORY(lcNotes, "haoma.notes")

QString Join(const QString& dir, const QString& name) { return dir + QLatin1Char('/') + name; }

QString Arg(const QJsonObject& args, QLatin1StringView key) { return args.value(key).toString(); }

constexpr QLatin1StringView kKeyKey{"key"};

bool ExistsAbs(const QString& absolutePath) {
    const QFileInfo info(absolutePath);
    return info.exists() || info.isSymLink();
}

bool SymlinkBelow(const QString& base, const QString& file) {
    if (QFileInfo(base).isSymLink()) {
        return true;
    }
    QString current = base;
    for (const QString& part : file.mid(base.size() + 1).split(QLatin1Char('/'))) {
        current += QLatin1Char('/') + part;
        if (QFileInfo(current).isSymLink()) {
            return true;
        }
    }
    return false;
}

constexpr std::array<QLatin1StringView, 9> kRunsCodeMimeTypes = {
    QLatin1StringView("application/x-executable"), QLatin1StringView("application/x-sharedlib"),
    QLatin1StringView("application/x-desktop"),    QLatin1StringView("application/x-ms-dos-executable"),
    QLatin1StringView("application/x-java-archive"), QLatin1StringView("application/x-bat"),
    QLatin1StringView("application/x-msi"),        QLatin1StringView("application/x-ms-shortcut"),
    QLatin1StringView("application/x-mswinurl"),
};

bool DotPartBelow(const QString& base, const QString& file) {
    const QStringList parts = file.mid(base.size() + 1).split(QLatin1Char('/'));
    return std::ranges::any_of(parts, [](const QString& part) { return part.startsWith(QLatin1Char('.')); });
}

bool RunsCode(const QMimeType& type) {
    return std::ranges::any_of(kRunsCodeMimeTypes,
                                [&type](QLatin1StringView name) { return type.inherits(QString(name)); });
}

}  

NotesDisk::Result NotesDisk::AttachFile(const QJsonObject& args) {
    const QString path = Arg(args, kKeyKey);
    const std::optional<Item> item = Lookup(path);
    if (!item || item->kind == ItemKind::Folder || !InNotes(path) || !IsFileOnDisk(path)) {
        return NotFound(QLatin1StringView("is no note under notes/"), path);
    }
    const QString mode = Arg(args, QLatin1StringView("mode"));
    const bool wantsPicture = mode == QLatin1StringView("picture");
    if (!wantsPicture && mode != QLatin1StringView("file")) {
        qCDebug(lcNotes).noquote() << "refused attach: unknown mode" << mode;
        return Refused(disk::kCodeNotSupported);
    }
    const QString source = Arg(args, QLatin1StringView("source"));
    const QFileInfo src(source);
    if (!src.exists() || !src.isFile() || src.isSymLink() || !src.isAbsolute() || !src.isReadable()) {
        return NotFound(QLatin1StringView("is no file to attach"), source);
    }
    if (src.size() > options_.attachCap) {
        return Refused(disk::kCodeTooLarge);
    }
    if (!SafePath(Join(NoteDir(path), src.fileName()))) {
        qCDebug(lcNotes).noquote() << "refused attach:" << source << "has no safe name";
        return Refused(disk::kCodeNotSupported);
    }
    if (src.suffix().compare(QLatin1StringView("md"), Qt::CaseInsensitive) == 0) {
        qCDebug(lcNotes).noquote() << "refused attach:" << source << "is a .md file";
        return Refused(disk::kCodeNotSupported);
    }
    const Snapshot before = snapshot_;
    const DirResult dir = EnsureNoteDir(path);
    if (dir == DirResult::Failed || dir == DirResult::None) {
        return RefusedSince(before, disk::kCodeIo);
    }
    const QString noteDir = NoteDir(path);

    bool isImage = false;
    std::optional<Picture> compressed;
    if (wantsPicture) {
        const QString mimeType = QMimeDatabase().mimeTypeForFile(source, QMimeDatabase::MatchContent).name();
        if (mimeType == QLatin1StringView("image/gif") || mimeType == QLatin1StringView("image/svg+xml")) {
            isImage = true;
        } else if (mimeType.startsWith(QLatin1StringView("image/"))) {
            compressed = CompressPicture(source, options_.pictureGoal);
            if (compressed.has_value()) {
                isImage = true;
            } else {
                qCDebug(lcNotes).noquote() << "attach:" << source << "did not decode; attached as a file";
            }
        }
    }

    if (compressed.has_value()) {
        const Picture picture = compressed.value_or(Picture{});
        const QString name = UniqueName(noteDir, QFileInfo(src.completeBaseName() + QStringLiteral(".jpg")));
        const QString dest = Join(noteDir, name);
        if (!WriteFile(dest, picture.jpeg)) {
            return RefusedSince(before, disk::kCodeIo);
        }
        qCDebug(lcNotes).noquote() << "compressed" << src.size() << "bytes to" << picture.jpeg.size()
                                    << "bytes, quality" << picture.quality << ", long side" << picture.longSide
                                    << ":" << source << "to" << dest;
        const QString link = Join(NameOf(noteDir), name);
        const QString label = QFileInfo(name).completeBaseName();
        return Done({{QLatin1StringView("path"), dest},
                     {QLatin1StringView("link"), link},
                     {QLatin1StringView("label"), label},
                     {QLatin1StringView("image"), true}});
    }

    const QString name = UniqueName(noteDir, src);
    const QString dest = Join(noteDir, name);
    QFile file(src.absoluteFilePath());
    if (!file.copy(Abs(dest))) {
        return RefusedSince(before, disk::kCodeIo);
    }
    QFile::setPermissions(Abs(dest), QFile::permissions(Abs(dest)) & ~(QFileDevice::ExeOwner | QFileDevice::ExeUser |
                                                                        QFileDevice::ExeGroup | QFileDevice::ExeOther));
    Touch(dest);
    const QString link = Join(NameOf(noteDir), name);
    const QString label = isImage ? QFileInfo(name).completeBaseName() : name;
    qCDebug(lcNotes).noquote() << "attached" << source << "to" << dest;
    return Done({{QLatin1StringView("path"), dest},
                 {QLatin1StringView("link"), link},
                 {QLatin1StringView("label"), label},
                 {QLatin1StringView("image"), isImage}});
}

NotesDisk::Result NotesDisk::FindAttachment(const QJsonObject& args) {
    const QString key = Arg(args, kKeyKey);
    const std::optional<Item> item = Lookup(key);
    if (!item || item->kind == ItemKind::Folder || !IsFileOnDisk(key)) {
        return NotFound(QLatin1StringView("is no note"), key);
    }
    const QString url = Arg(args, QLatin1StringView("url"));
    if (url.isEmpty()) {
        qCDebug(lcNotes) << "refused find_attachment: not_supported (no url)";
        return Refused(disk::kCodeNotSupported);
    }
    const QString fileDir = Abs(ParentOf(key));
    const QString noteDir = QDir::cleanPath(Abs(NoteDir(key)));
    QString candidate = QDir::cleanPath(Join(fileDir, url));
    if (!ExistsAbs(candidate)) {
        const QString decodedUrl = QUrl::fromPercentEncoding(url.toUtf8());
        if (decodedUrl != url) {
            const QString decoded = QDir::cleanPath(Join(fileDir, decodedUrl));
            if (ExistsAbs(decoded)) {
                candidate = decoded;
            }
        }
    }
    if (!ExistsAbs(candidate)) {
        qCDebug(lcNotes) << "refused find_attachment: not_found";
        return Refused(disk::kCodeNotFound);
    }
    if (!candidate.startsWith(noteDir + QLatin1Char('/'))) {
        qCDebug(lcNotes) << "refused find_attachment: outside";
        return Refused(disk::kCodeNotSupported);
    }
    if (SymlinkBelow(noteDir, candidate)) {
        qCDebug(lcNotes) << "refused find_attachment: symlink";
        return Refused(disk::kCodeNotSupported);
    }
    if (DotPartBelow(noteDir, candidate)) {
        qCDebug(lcNotes) << "refused find_attachment: hidden";
        return Refused(disk::kCodeNotSupported);
    }
    const QFileInfo info(candidate);
    if (!info.isFile()) {
        qCDebug(lcNotes) << "refused find_attachment: not_file";
        return Refused(disk::kCodeNotSupported);
    }
    if (info.permissions() &
        (QFileDevice::ExeOwner | QFileDevice::ExeUser | QFileDevice::ExeGroup | QFileDevice::ExeOther)) {
        qCDebug(lcNotes) << "refused find_attachment: exec_bit";
        return Refused(disk::kCodeNotSupported);
    }
    const QMimeDatabase db;
    const QMimeType byName = db.mimeTypeForFile(candidate, QMimeDatabase::MatchExtension);
    if (RunsCode(byName)) {
        qCDebug(lcNotes).noquote() << "refused find_attachment: mime" << byName.name();
        return Refused(disk::kCodeNotSupported);
    }
    const QMimeType byContent = db.mimeTypeForFile(candidate, QMimeDatabase::MatchContent);
    if (RunsCode(byContent)) {
        qCDebug(lcNotes).noquote() << "refused find_attachment: mime" << byContent.name();
        return Refused(disk::kCodeNotSupported);
    }
    return Done({{QLatin1StringView("open"), QUrl::fromLocalFile(candidate).toString(QUrl::FullyEncoded)}});
}

}  
