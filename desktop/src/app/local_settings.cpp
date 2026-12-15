
#include "src/app/local_settings.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

#include <cmath>
#include <utility>

#include "src/core/events_map.h"

namespace haoma::desktop {
namespace {

constexpr QLatin1StringView kTheme("theme");
constexpr QLatin1StringView kZoom("zoom");
constexpr QLatin1StringView kRevealOpenNote("reveal_open_note");
constexpr QLatin1StringView kReveal("reveal");
constexpr QLatin1StringView kRestoreTabs("restore_tabs");
constexpr QLatin1StringView kRestore("restore");
constexpr QLatin1StringView kNoteMaxWidth("note_max_width");
constexpr QLatin1StringView kWidth("width");
constexpr QLatin1StringView kNoteFont("note_font");
constexpr QLatin1StringView kFont("font");
constexpr QLatin1StringView kDebugLog("debug_log");
constexpr QLatin1StringView kTrashTtlDays("trash_ttl_days");

}  

Paths Paths::Standard() {
    const QString stateDir = QStandardPaths::writableLocation(QStandardPaths::StateLocation);
    return {
        QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + QStringLiteral("/settings.ini"),
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation),
        stateDir + QStringLiteral("/haoma-notes.log"),
        stateDir,
    };
}

Paths Paths::Under(const QString& root) {
    return {
        root + QStringLiteral("/config/settings.ini"),
        root + QStringLiteral("/data"),
        root + QStringLiteral("/state/haoma-notes.log"),
        root + QStringLiteral("/state"),
    };
}

LocalSettings::LocalSettings(QString path) : path_(std::move(path)) {}

QJsonObject LocalSettings::Read() const {
    const QSettings ini(path_, QSettings::IniFormat);
    QJsonObject out;
    const QVariant theme = ini.value(kTheme);
    if (theme.isValid()) {
        out.insert(kTheme, theme.toString());
    }
    const QVariant zoom = ini.value(kZoom);
    bool ok = false;
    const double value = zoom.toDouble(&ok);
    if (zoom.isValid() && ok && std::isfinite(value)) {
        out.insert(kZoom, value);
    }
    const QVariant reveal = ini.value(kRevealOpenNote);
    if (reveal.isValid()) {
        out.insert(kReveal, reveal.toString().trimmed().compare(QLatin1StringView("true"), Qt::CaseInsensitive) == 0);
    }
    const QVariant restore = ini.value(kRestoreTabs);
    if (restore.isValid()) {
        out.insert(kRestore,
                   restore.toString().trimmed().compare(QLatin1StringView("false"), Qt::CaseInsensitive) != 0);
    }
    const QVariant width = ini.value(kNoteMaxWidth);
    bool widthOk = false;
    const int widthValue = width.toInt(&widthOk);
    if (width.isValid() && widthOk) {
        out.insert(kWidth, widthValue);
    }
    const QVariant font = ini.value(kNoteFont);
    if (font.typeId() == QMetaType::QString) {
        out.insert(kFont, font.toString());
    }
    return out;
}

bool LocalSettings::DebugLog() const {
    const QSettings ini(path_, QSettings::IniFormat);
    return ini.value(kDebugLog, false).toBool();
}

int LocalSettings::TrashTtlDays() const {
    const QSettings ini(path_, QSettings::IniFormat);
    bool ok = false;
    const qint64 days = ini.value(kTrashTtlDays).toString().trimmed().toLongLong(&ok);
    if (!ok || days <= 0) {
        return 0;
    }
    return days > disk::kTrashTtlDaysMax ? disk::kTrashTtlDaysMax : static_cast<int>(days);
}

bool LocalSettings::Write(const Saved& saved) {
    if (!QDir().mkpath(QFileInfo(path_).absolutePath())) {
        return false;
    }
    QSettings ini(path_, QSettings::IniFormat);
    ini.setValue(kTheme, saved.theme);
    ini.setValue(kZoom, saved.zoom);
    ini.setValue(kRevealOpenNote, saved.revealOpenNote);
    ini.setValue(kRestoreTabs, saved.restoreTabs);
    ini.setValue(kNoteMaxWidth, saved.noteMaxWidth);
    ini.setValue(kNoteFont, saved.noteFont);
    ini.sync();
    return ini.status() == QSettings::NoError;
}

}  
