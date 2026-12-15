
#include "src/app/log.h"

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <memory>

namespace haoma::desktop::log {
namespace {

struct State {
    QMutex mutex;
    Options options;
    std::unique_ptr<QFile> file;
    QtMessageHandler previous = nullptr;
    bool installed = false;
};

State& Global() {
    static State state;
    return state;
}

thread_local bool tInHandler = false;

QLatin1StringView LevelWord(QtMsgType type) {
    switch (type) {
        case QtDebugMsg:
            return QLatin1StringView("debug");
        case QtInfoMsg:
            return QLatin1StringView("info");
        case QtWarningMsg:
            return QLatin1StringView("warning");
        case QtCriticalMsg:
            return QLatin1StringView("critical");
        case QtFatalMsg:
            return QLatin1StringView("fatal");
    }
    return QLatin1StringView("unknown");
}

QString Escape(const QString& text) {
    constexpr char16_t kSpace = 0x20;
    constexpr char16_t kDelete = 0x7F;
    constexpr int kHexWidth = 2;
    constexpr int kHexBase = 16;
    QString out;
    out.reserve(text.size());
    for (const QChar c : text) {
        const char16_t u = c.unicode();
        if (c == QLatin1Char('\\')) {
            out += QLatin1StringView(R"(\\)");
        } else if (c == QLatin1Char('"')) {
            out += QLatin1StringView(R"(\")");
        } else if (c == QLatin1Char('\n')) {
            out += QLatin1StringView(R"(\n)");
        } else if (c == QLatin1Char('\r')) {
            out += QLatin1StringView(R"(\r)");
        } else if (c == QLatin1Char('\t')) {
            out += QLatin1StringView(R"(\t)");
        } else if (u < kSpace || u == kDelete || c.category() == QChar::Other_Control) {
            out += QStringLiteral("\\x%1").arg(static_cast<uint>(u), kHexWidth, kHexBase, QLatin1Char('0'));
        } else {
            out += c;
        }
    }
    return out;
}

constexpr int kPrefixLen = 6;

bool IsOurs(const char* category) {
    return category != nullptr && qstrncmp(category, "haoma.", kPrefixLen) == 0;
}

int LevelRank(Level level) {
    return static_cast<int>(level);
}

int MessageRank(QtMsgType type) {
    switch (type) {
        case QtDebugMsg:
            return LevelRank(Level::Debug);
        case QtInfoMsg:
            return LevelRank(Level::Info);
        case QtWarningMsg:
            return LevelRank(Level::Warn);
        case QtCriticalMsg:
        case QtFatalMsg:
            return LevelRank(Level::Error);
    }
    return LevelRank(Level::Error);
}

bool IsStderrOnly(const QString& path) {
    return path == QLatin1StringView("-");
}

bool OpenFile(State& state) {
    state.file = std::make_unique<QFile>(state.options.path);
    constexpr QFileDevice::Permissions kOwnerOnly = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
    if (!state.file->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text, kOwnerOnly)) {
        state.file.reset();
        return false;
    }
    return true;
}

void WriteErr(const QByteArray& bytes) {
    static_cast<void>(std::fwrite(bytes.constData(), 1, static_cast<std::size_t>(bytes.size()), stderr));
    static_cast<void>(std::fflush(stderr));
}

void RotateOrReopen(State& state) {
    const QFileInfo info(state.options.path);
    if (info.exists() && info.size() <= state.options.maxBytes &&
        state.file->size() == info.size()) {
        return;
    }
    state.file->close();
    RotateIfLarge(state.options.path, state.options.maxBytes);
    if (!OpenFile(state)) {
        WriteErr(QByteArrayLiteral("log: the log file cannot be opened again\n"));
    }
}

void Handler(QtMsgType type, const QMessageLogContext& context, const QString& given) {
    State& state = Global();
    const QString msg = TextWithheld() ? QStringLiteral("text withheld") : given;
    if (tInHandler) {
        WriteErr(FormatLine(type, context.category, msg, QDateTime::currentDateTimeUtc()).toUtf8());
        return;
    }
    tInHandler = true;
    {
        const QMutexLocker locker(&state.mutex);
        const bool isOurs = IsOurs(context.category);
        const bool passes = type == QtFatalMsg || (isOurs ? LevelRank(state.options.level) <= MessageRank(type)
                                                            : state.options.level == Level::Debug);
        if (passes) {
            const QDateTime when = QDateTime::currentDateTimeUtc();
            const QByteArray line = (state.options.format == Format::Json
                                          ? FormatJsonLine(type, context.category, msg, when)
                                          : FormatLine(type, context.category, msg, when))
                                         .toUtf8();
            if (state.options.alsoStderr || !state.file) {
                WriteErr(line);
            }
            if (state.file) {
                state.file->write(line);
                state.file->flush();
                RotateOrReopen(state);
            }
        }
    }
    tInHandler = false;
    if (type == QtFatalMsg) {
        std::abort();
    }
}

}  

QString FormatLine(QtMsgType type, const char* category, const QString& msg, const QDateTime& when) {
    const QLatin1StringView cat = (category != nullptr && *category != '\0') ? QLatin1StringView(category)
                                                                             : QLatin1StringView("default");
    return QStringLiteral("ts=%1 level=%2 cat=%3 msg=\"%4\"\n")
        .arg(when.toUTC().toString(Qt::ISODateWithMs), LevelWord(type), cat, Escape(msg));
}

QString FormatJsonLine(QtMsgType type, const char* category, const QString& msg, const QDateTime& when) {
    const QLatin1StringView cat = (category != nullptr && *category != '\0') ? QLatin1StringView(category)
                                                                             : QLatin1StringView("default");
    QJsonObject object;
    object.insert(QStringLiteral("ts"), when.toUTC().toString(Qt::ISODateWithMs));
    object.insert(QStringLiteral("level"), QString(LevelWord(type)));
    object.insert(QStringLiteral("cat"), QString(cat));
    object.insert(QStringLiteral("msg"), msg);
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)) + QLatin1Char('\n');
}

bool RotateIfLarge(const QString& path, qint64 maxBytes) {
    const QFileInfo info(path);
    if (!info.exists() || info.size() <= maxBytes) {
        return false;
    }
    const QByteArray from = QFile::encodeName(path);
    const QByteArray to = QFile::encodeName(path + QStringLiteral(".1"));
    return std::rename(from.constData(), to.constData()) == 0;
}

bool Install(const Options& options) {
    State& state = Global();
    bool opened = false;
    {
        const QMutexLocker locker(&state.mutex);
        state.options = options;
        if (IsStderrOnly(options.path)) {
            state.file.reset();
            opened = true;
        } else {
            QDir().mkpath(QFileInfo(options.path).absolutePath());
            RotateIfLarge(options.path, options.maxBytes);
            opened = OpenFile(state);
        }
    }
    QtMessageHandler previous = qInstallMessageHandler(Handler);
    if (!state.installed) {
        state.previous = previous;
        state.installed = true;
    }
    if (!opened) {
        WriteErr(QByteArrayLiteral("log: the log file cannot be opened; writing to standard error only\n"));
    }
    return opened;
}

bool Clear() {
    State& state = Global();
    const QMutexLocker locker(&state.mutex);
    if (!state.installed || IsStderrOnly(state.options.path)) {
        return true;
    }
    if (state.file != nullptr) {
        state.file->close();
    }
    bool cleared = QFile::resize(state.options.path, 0) || !QFileInfo::exists(state.options.path);
    const QString old = state.options.path + QStringLiteral(".1");
    cleared = (QFile::remove(old) || !QFileInfo::exists(old)) && cleared;
    if (!OpenFile(state)) {
        WriteErr(QByteArrayLiteral("log: the log file cannot be opened again\n"));
    }
    return cleared;
}

void Uninstall() {
    State& state = Global();
    if (state.installed) {
        qInstallMessageHandler(state.previous);
        state.previous = nullptr;
        state.installed = false;
    }
    const QMutexLocker locker(&state.mutex);
    state.file.reset();
}

}  
