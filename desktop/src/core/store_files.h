
#pragma once

#include <QHash>
#include <QImage>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <cstdint>

namespace haoma::desktop {

struct PendingFile {
    QString requestId;  
    QString chatId;
    qint64 size = 0;
    std::int64_t at = 0;  
    QString failReason;

    bool operator==(const PendingFile&) const = default;
};

struct FileAsk {
    QString chatId;
    QString path;
    QString caption;
    qint64 size = 0;
    bool compressed = true;

    bool operator==(const FileAsk&) const = default;
};

struct FileOpen {
    QString chatId;
    QString requestId;
    std::uint64_t visit = 0;

    bool operator==(const FileOpen&) const = default;
};

struct FileSave {
    QString chatId;
    QString msgId;
    QString wantedName;

    bool operator==(const FileSave&) const = default;
};

struct OpenReady {
    QString chatId;
    QString msgId;
    QString path;
    QString sniffedMime;
    QString declaredMime;
    bool mimeMatches = false;
    std::uint64_t count = 0;

    bool operator==(const OpenReady&) const = default;
};

struct ImageOut {
    QString chatId;
    QString msgId;
    QString requestId;

    bool operator==(const ImageOut&) const = default;
};

struct ImageView {
    QString chatId;
    QString msgId;
    int maxSide = 0;
    bool asked = false;
    QString requestId;
    QImage image;
    bool failed = false;

    bool operator==(const ImageView&) const = default;
};

struct ImageCopy {
    QString chatId;
    QString msgId;
    bool asked = false;
    QString requestId;

    bool operator==(const ImageCopy&) const = default;
};

struct FileEntry {
    QString msgId;
    QString direction;  
    QString originalName;
    QString mime;
    qint64 size = 0;
    std::int64_t displayTs = 0;  
    QString state;
    QString deliveryState;
    bool deletable = false;

    bool operator==(const FileEntry&) const = default;
};

struct FilesList {
    QString chatId;
    bool asked = false;
    QString requestId;
    bool loaded = false;
    bool failed = false;
    QList<FileEntry> rows;

    bool operator==(const FilesList&) const = default;
};

struct FilesPart {
    QHash<QString, FileOpen> opens;
    QStringList transients;
    QStringList wipeAsk;
    QHash<QString, FileSave> saves;
    OpenReady ready;
    QString words;
    std::uint64_t wordsCount = 0;
    std::uint64_t visit = 0;

    QHash<QString, QImage> images;
    QStringList heldOrder;
    std::uint64_t imagesCount = 0;
    ImageOut imageOut;
    QSet<QString> noImage;
    QStringList inView;
    ImageView view;
    ImageCopy copy;
    FilesList list;
    QSet<QString> sendsOut;

    bool operator==(const FilesPart&) const = default;
};

}  
