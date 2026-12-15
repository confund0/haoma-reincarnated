
#pragma once

#include <QDateTime>
#include <QString>
#include <QtGlobal>

#include "src/core/withheld_text.h"

namespace haoma::desktop::log {

inline constexpr qint64 kMaxBytes = 1024 * 1024;

enum class Level { Debug, Info, Warn, Error };

enum class Format { Text, Json };

struct Options {
    QString path;
    Level level = Level::Warn;
    Format format = Format::Text;
    bool alsoStderr = false;
    qint64 maxBytes = kMaxBytes;
};

[[nodiscard]] QString FormatLine(QtMsgType type, const char* category, const QString& msg, const QDateTime& when);

[[nodiscard]] QString FormatJsonLine(QtMsgType type, const char* category, const QString& msg,
                                     const QDateTime& when);

bool RotateIfLarge(const QString& path, qint64 maxBytes);

bool Install(const Options& options);

bool Clear();

void Uninstall();

}  
