
#ifndef HAOMA_DEV_SCRIPT
#error "development code: only a build with HAOMA_DEV_SCRIPT=ON builds it"
#endif

#include "src/dev/script_parse.h"

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QList>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <string_view>
#include <utility>

#include "src/core/events_map.h"
#include "src/core/screens.h"

namespace haoma::desktop::dev {

constexpr auto kIndex = MakeIndex(kEventsMap);

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

std::string_view View(const QByteArray& utf8) {
    return {utf8.constData(), static_cast<std::size_t>(utf8.size())};
}

QString SourceWord(Source source) {
    switch (source) {
        case Source::Haoma:
            return QStringLiteral("haoma");
        case Source::Keeper:
            return QStringLiteral("keeper");
        case Source::System:
            return QStringLiteral("system");
        case Source::Person:
            return QStringLiteral("person");
        case Source::Disk:
            return QStringLiteral("disk");
    }
    return QStringLiteral("?");
}

bool IsLabel(const QString& word) {
    if (word.size() < 2 || word.front() != QLatin1Char('$')) {
        return false;
    }
    for (qsizetype i = 1; i < word.size(); ++i) {
        const QChar c = word.at(i);
        if (!(c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('-'))) {
            return false;
        }
    }
    return true;
}

constexpr auto kNotesCounts = std::to_array<QLatin1StringView>({
    QLatin1StringView("notes"), QLatin1StringView("imported"), QLatin1StringView("gone"),
    QLatin1StringView("trash"), QLatin1StringView("garbage"),
    QLatin1StringView("drafts"), QLatin1StringView("read-only"), QLatin1StringView("texts"),
    QLatin1StringView("tree-rev"),
});

bool IsNotesCount(const QString& key) {
    return std::ranges::any_of(kNotesCounts, [&key](QLatin1StringView count) { return key == count; });
}

constexpr auto kNotesKeyLists = std::to_array<QLatin1StringView>({
    QLatin1StringView("open"), QLatin1StringView("loading"), QLatin1StringView("active"),
    QLatin1StringView("tab-order"), QLatin1StringView("fresh"),
});

bool IsNotesKeyList(const QString& key) {
    return std::ranges::any_of(kNotesKeyLists, [&key](QLatin1StringView list) { return key == list; });
}

namespace {

bool HasRowNamed(Source source, Kind kind, const QString& name) {
    const QByteArray utf8 = name.toUtf8();
    return HasRow(kIndex, source, kind, View(utf8));
}

bool IsFixtureName(const QString& name) {
    if (name.isEmpty()) {
        return false;
    }
    for (const QChar c : name) {
        if (!(c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('-') || c == QLatin1Char('.'))) {
            return false;
        }
    }
    return !name.startsWith(QLatin1Char('.'));
}

QString Tail(const QString& line, qsizetype count) {
    qsizetype i = 0;
    for (qsizetype word = 0; word < count; ++word) {
        while (i < line.size() && line.at(i).isSpace()) {
            ++i;
        }
        while (i < line.size() && !line.at(i).isSpace()) {
            ++i;
        }
    }
    return line.mid(i).trimmed();
}

std::optional<QJsonObject> ParseObject(const QString& text) {
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        return std::nullopt;
    }
    return doc.object();
}

std::optional<Source> PeerOf(const QString& word) {
    if (word == QLatin1StringView("keeper")) {
        return Source::Keeper;
    }
    if (word == QLatin1StringView("haoma")) {
        return Source::Haoma;
    }
    if (word == QLatin1StringView("disk")) {
        return Source::Disk;
    }
    return std::nullopt;
}

std::optional<screens::Screen> ScreenOf(const QString& word) {
    for (const screens::Screen screen : screens::kScreens) {
        if (word == ToQString(screens::ScreenWord(screen))) {
            return screen;
        }
    }
    return std::nullopt;
}

bool IsCount(const QString& word) {
    bool ok = false;
    const int value = word.toInt(&ok);
    return ok && value >= 0;
}

QString CheckPair(const QString& key, const QString& value) {
    if (key == QLatin1StringView("screen")) {
        return ScreenOf(value) ? QString() : QStringLiteral("no screen is called %1").arg(value);
    }
    if (key == QLatin1StringView("mode")) {
        if (value == QLatin1StringView("none")) {
            return {};
        }
        for (const std::string_view mode : keeper::kModes) {
            if (value == ToQString(mode)) {
                return {};
            }
        }
        return QStringLiteral("no mode is called %1").arg(value);
    }
    if (key == QLatin1StringView("shown") || key == QLatin1StringView("quitting")) {
        return value == QLatin1StringView("yes") || value == QLatin1StringView("no")
                   ? QString()
                   : QStringLiteral("%1 is yes or no").arg(key);
    }
    if (key == QLatin1StringView("haoma")) {
        return value == QLatin1StringView("up") || value == QLatin1StringView("down") ? QString()
                                                                                     : QStringLiteral("haoma is up or down");
    }
    if (key == QLatin1StringView("pin-checks") || key == QLatin1StringView("locks-out") ||
        key == QLatin1StringView("strikes") ||
        key == QLatin1StringView("pending") || key == QLatin1StringView("rows") || IsNotesCount(key)) {
        return IsCount(value) ? QString() : QStringLiteral("%1 is a count").arg(key);
    }
    if (IsNotesKeyList(key)) {
        return value.isEmpty() ? QStringLiteral("%1 needs keys or none").arg(key) : QString();
    }
    if (key == QLatin1StringView("trash-old")) {
        return value == QLatin1StringView("yes") || value == QLatin1StringView("no")
                   ? QString()
                   : QStringLiteral("trash-old is yes or no");
    }
    if (key == QLatin1StringView("disk-error")) {
        return value.isEmpty() ? QStringLiteral("disk-error needs a code or none") : QString();
    }
    if (key == QLatin1StringView("refused-request")) {
        return value.isEmpty() ? QStringLiteral("refused-request needs a request name or none") : QString();
    }
    if (key == QLatin1StringView("sort")) {
        const QStringList parts = value.split(QLatin1Char(':'));
        const bool fits =
            parts.size() == 3 && std::ranges::none_of(parts, [](const QString& part) { return part.isEmpty(); });
        return fits ? QString() : QStringLiteral("sort is <folder key>:<sortby>:<order>");
    }
    if (key == QLatin1StringView("disk-changes")) {
        const qsizetype colon = value.indexOf(QLatin1Char(':'));
        return colon > 0 && colon + 1 < value.size() ? QString()
                                                     : QStringLiteral("disk-changes is <key>:<count>");
    }
    if (key == QLatin1StringView("refused")) {
        return value.isEmpty() ? QStringLiteral("refused needs a code or none") : QString();
    }
    if (key == QLatin1StringView("haoma-addr")) {
        return value == QLatin1StringView("set") || value == QLatin1StringView("empty")
                   ? QString()
                   : QStringLiteral("haoma-addr is set or empty");
    }
    if (key == QLatin1StringView("theme")) {
        return value.isEmpty() ? QStringLiteral("theme needs a word or none") : QString();
    }
    if (key == QLatin1StringView("reveal-open-note")) {
        return value == QLatin1StringView("yes") || value == QLatin1StringView("no")
                   ? QString()
                   : QStringLiteral("reveal-open-note is yes or no");
    }
    if (key == QLatin1StringView("restore-tabs")) {
        return value == QLatin1StringView("yes") || value == QLatin1StringView("no")
                   ? QString()
                   : QStringLiteral("restore-tabs is yes or no");
    }
    if (key == QLatin1StringView("zoom")) {
        bool ok = false;
        const double zoom = value.toDouble(&ok);
        return ok && zoom > 0.0 ? QString() : QStringLiteral("zoom is a number above 0");
    }
    if (key == QLatin1StringView("delivery")) {
        const qsizetype colon = value.indexOf(QLatin1Char(':'));
        return colon > 0 && colon + 1 < value.size() ? QString()
                                                     : QStringLiteral("delivery is <msg_id>:<state>");
    }
    return QStringLiteral("no key is called %1").arg(key);
}

Parsed Fail(const QString& error) { return Parsed{std::nullopt, error}; }

Parsed ParseEvent(Step step, const QStringList& words, const QString& raw) {
    if (words.size() < 2) {
        return Fail(QStringLiteral("%1 needs a name").arg(words.at(0)));
    }
    step.verb = words.at(0) == QLatin1StringView("system") ? Verb::System : Verb::Person;
    step.name = words.at(1);
    const Source source = step.verb == Verb::System ? Source::System : Source::Person;
    if (!HasRowNamed(source, Kind::Action, step.name)) {
        return Fail(QStringLiteral("no %1 action is called %2").arg(SourceWord(source), step.name));
    }
    const QString json = Tail(raw, 2);
    if (!json.isEmpty()) {
        const std::optional<QJsonObject> args = ParseObject(json);
        if (!args) {
            return Fail(QStringLiteral("the arguments are not a JSON object"));
        }
        step.json = *args;
    }
    return Parsed{std::move(step), {}};
}

Parsed ParseRequest(Step step, const QStringList& words, const QString& raw) {
    const std::optional<Source> peer = words.size() >= 3 ? PeerOf(words.at(1)) : std::nullopt;
    if (!peer) {
        return Fail(QStringLiteral("request keeper|haoma|disk <name> [json]"));
    }
    step.verb = Verb::Request;
    step.source = *peer;
    step.name = words.at(2);
    if (!HasRowNamed(step.source, Kind::Request, step.name)) {
        return Fail(QStringLiteral("no %1 request is called %2").arg(words.at(1), step.name));
    }
    const QString json = Tail(raw, 3);
    if (!json.isEmpty()) {
        const std::optional<QJsonObject> args = ParseObject(json);
        if (!args) {
            return Fail(QStringLiteral("the arguments are not a JSON object"));
        }
        step.json = *args;
    }
    return Parsed{std::move(step), {}};
}

Parsed ParseLine(Step step, const QStringList& words, const QString& raw) {
    const bool keeper = words.at(0) == QLatin1StringView("keeper");
    step.verb = keeper ? Verb::Keeper : Verb::Haoma;
    const QString rest = Tail(raw, 1);
    if (rest.startsWith(QLatin1Char('@'))) {
        if (keeper) {
            return Fail(QStringLiteral("keeper @<fixture> is not built yet: write the keeper line"));
        }
        if (words.size() > 3 || !IsFixtureName(words.at(1).mid(1))) {
            return Fail(QStringLiteral("haoma @<fixture> [$label]"));
        }
        step.fixture = true;
        step.name = words.at(1).mid(1);
        if (words.size() == 3) {
            if (!IsLabel(words.at(2))) {
                return Fail(QStringLiteral("%1 is not a $label").arg(words.at(2)));
            }
            step.label = words.at(2);
        }
        return Parsed{std::move(step), {}};
    }
    const std::optional<QJsonObject> line = ParseObject(rest);
    if (!line) {
        return Fail(QStringLiteral("the %1 line is not a JSON object").arg(words.at(0)));
    }
    step.json = *line;
    return Parsed{std::move(step), {}};
}

Parsed ParseDisk(Step step, const QString& raw) {
    step.verb = Verb::Disk;
    const std::optional<QJsonObject> line = ParseObject(Tail(raw, 1));
    if (!line) {
        return Fail(QStringLiteral("the disk line is not a JSON object"));
    }
    step.json = *line;
    return Parsed{std::move(step), {}};
}

Parsed ParseExpect(Step step, const QStringList& words, const QString& raw) {
    step.text = Tail(raw, 1);
    if (words.size() < 2) {
        return Fail(QStringLiteral("expect needs a check"));
    }
    const QString& kind = words.at(1);
    if (kind == QLatin1StringView("sent")) {
        const std::optional<Source> peer = words.size() >= 4 ? PeerOf(words.at(2)) : std::nullopt;
        if (!peer) {
            return Fail(QStringLiteral("expect sent keeper|haoma|disk <name> [as $label] [screen=<word>]"));
        }
        step.verb = Verb::ExpectSent;
        step.source = *peer;
        step.name = words.at(3);
        if (!HasRowNamed(step.source, Kind::Request, step.name)) {
            return Fail(QStringLiteral("no %1 request is called %2").arg(words.at(2), step.name));
        }
        for (qsizetype i = 4; i < words.size(); ++i) {
            const QString& word = words.at(i);
            if (word == QLatin1StringView("as") && i + 1 < words.size() && step.label.isEmpty()) {
                if (!IsLabel(words.at(i + 1))) {
                    return Fail(QStringLiteral("%1 is not a $label").arg(words.at(i + 1)));
                }
                step.label = words.at(++i);
            } else if (word.startsWith(QLatin1StringView("screen=")) && !step.sentOn) {
                step.sentOn = ScreenOf(word.mid(QLatin1StringView("screen=").size()));
                if (!step.sentOn) {
                    return Fail(QStringLiteral("no screen is called %1").arg(word));
                }
            } else if (word.startsWith(QLatin1StringView("soft_locked=")) && !step.softLocked &&
                       step.source == Source::Haoma && View(step.name.toUtf8()) == wire::kClientLockState) {
                const QString value = word.mid(QLatin1StringView("soft_locked=").size());
                if (value != QLatin1StringView("yes") && value != QLatin1StringView("no")) {
                    return Fail(QStringLiteral("soft_locked is yes or no"));
                }
                step.softLocked = value == QLatin1StringView("yes");
            } else if (word.startsWith(QLatin1StringView("reload=")) && !step.reload &&
                       step.source == Source::Disk && View(step.name.toUtf8()) == disk::kOpenNote) {
                const QString value = word.mid(QLatin1StringView("reload=").size());
                if (value != QLatin1StringView("yes") && value != QLatin1StringView("no")) {
                    return Fail(QStringLiteral("reload is yes or no"));
                }
                step.reload = value == QLatin1StringView("yes");
            } else if (word.startsWith(QLatin1StringView("check=")) && !step.check &&
                       step.source == Source::Disk && View(step.name.toUtf8()) == disk::kOpenNote) {
                const QString value = word.mid(QLatin1StringView("check=").size());
                if (value != QLatin1StringView("yes") && value != QLatin1StringView("no")) {
                    return Fail(QStringLiteral("check is yes or no"));
                }
                step.check = value == QLatin1StringView("yes");
            } else {
                return Fail(QStringLiteral("expect sent keeper|haoma|disk <name> [as $label] [screen=<word>] "
                                           "[reload=yes|no] [check=yes|no]"));
            }
        }
        return Parsed{std::move(step), {}};
    }
    if (kind == QLatin1StringView("nothing-sent")) {
        if (words.size() != 2) {
            return Fail(QStringLiteral("expect nothing-sent takes nothing more"));
        }
        step.verb = Verb::ExpectNothingSent;
        return Parsed{std::move(step), {}};
    }
    if (kind == QLatin1StringView("stale")) {
        if (words.size() != 3 || !IsLabel(words.at(2))) {
            return Fail(QStringLiteral("expect stale $label"));
        }
        step.verb = Verb::ExpectStale;
        step.label = words.at(2);
        return Parsed{std::move(step), {}};
    }
    step.verb = Verb::ExpectState;
    for (qsizetype i = 1; i < words.size(); ++i) {
        const qsizetype eq = words.at(i).indexOf(QLatin1Char('='));
        if (eq <= 0) {
            return Fail(QStringLiteral("%1 is not <key>=<value>").arg(words.at(i)));
        }
        const QString key = words.at(i).left(eq);
        const QString value = words.at(i).mid(eq + 1);
        const QString error = CheckPair(key, value);
        if (!error.isEmpty()) {
            return Fail(error);
        }
        step.pairs.append({key, value});
    }
    return Parsed{std::move(step), {}};
}

}  

Parsed ParseStep(int number, const QString& raw) {
    const QString line = raw.trimmed();
    if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
        return {};
    }
    const QStringList words = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    Step step;
    step.line = number;
    const QString& verb = words.at(0);
    if (verb == QLatin1StringView("system") || verb == QLatin1StringView("person")) {
        return ParseEvent(std::move(step), words, line);
    }
    if (verb == QLatin1StringView("request")) {
        return ParseRequest(std::move(step), words, line);
    }
    if (verb == QLatin1StringView("keeper") || verb == QLatin1StringView("haoma")) {
        if (words.size() < 2) {
            return Fail(QStringLiteral("%1 needs a JSON line or a fixture").arg(verb));
        }
        return ParseLine(std::move(step), words, line);
    }
    if (verb == QLatin1StringView("disk")) {
        if (words.size() < 2) {
            return Fail(QStringLiteral("disk needs a JSON line"));
        }
        return ParseDisk(std::move(step), line);
    }
    if (verb == QLatin1StringView("expect")) {
        return ParseExpect(std::move(step), words, line);
    }
    return Fail(QStringLiteral("no step is called %1").arg(verb));
}

}  
