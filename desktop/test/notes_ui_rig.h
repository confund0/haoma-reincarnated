
#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringView>

#include <functional>
#include <string_view>

#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/store.h"
#include "src/ui/notes/notes_tree_model.h"

namespace notes_rig {

namespace em = haoma::desktop;

inline QString Word(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

constexpr QLatin1StringView kNotes{"notes"};
constexpr QLatin1StringView kTrash{"trash"};

inline em::NotesRoots Roots() { return {QString(kNotes), QString(kTrash)}; }

struct Spec {
    QString key{};
    QString parent{};
    QString id{};
    QString title{};
    QString name{};
    QString created{};
    QString modified{};
    QString trashed{};
    QString sortBy{};
    QString order{};
    qint64 size = 0;
    bool draft = false;
    bool container = false;
    bool opens = true;
};

inline QJsonObject ItemJson(const Spec& spec, std::string_view kind) {
    QJsonObject o{{QStringLiteral("key"), spec.key}, {QStringLiteral("kind"), Word(kind)}};
    const auto put = [&o](const char* field, const QString& value) {
        if (!value.isEmpty()) {
            o.insert(QLatin1StringView(field), value);
        }
    };
    put("parent", spec.parent);
    put("id", spec.id);
    put("title", spec.title);
    put("name", spec.name);
    put("created", spec.created);
    put("modified", spec.modified);
    put("trashed", spec.trashed);
    put("sortby", spec.sortBy);
    put("order", spec.order);
    o.insert(QStringLiteral("size"), spec.size);
    o.insert(QStringLiteral("draft"), spec.draft);
    if (spec.container) {
        o.insert(QStringLiteral("container"), true);
    }
    if (!spec.opens) {
        o.insert(QStringLiteral("opens"), false);
    }
    return o;
}

inline QJsonObject Note(const Spec& spec) { return ItemJson(spec, em::disk::kKindNote); }

inline QJsonObject Folder(Spec spec) {
    spec.container = true;
    return ItemJson(spec, em::disk::kKindFolder);
}

inline QJsonObject Imported(const Spec& spec) { return ItemJson(spec, em::disk::kKindImported); }

inline QJsonArray WithRoots(const QJsonArray& items, const Spec& notesSort = {}) {
    Spec notes{.key = kNotes};
    notes.sortBy = notesSort.sortBy.isEmpty() ? Word(em::disk::kSortName) : notesSort.sortBy;
    notes.order = notesSort.order.isEmpty() ? Word(em::disk::kOrderAsc) : notesSort.order;
    QJsonArray all{Folder(notes), Folder({.key = kTrash})};
    for (const QJsonValue& item : items) {
        all.append(item);
    }
    return all;
}

inline QJsonObject Moved(const QString& from, const QString& to) {
    return {{QStringLiteral("from"), from}, {QStringLiteral("to"), to}};
}

inline QString SendSecret(em::Dispatcher& dispatcher, std::string_view verb, QStringView text) {
    em::SecretText secret(verb == em::keeper::kCheckPin ? em::SecretText::kPinBytes : em::SecretText::kPassphraseBytes);
    if (!secret.Append(text)) {
        return {};
    }
    return dispatcher.RequestSecret(verb, secret);
}

class DiskOutbox final : public em::Outbox {
   public:
    void ToHaoma(const QByteArray& frame) override { haoma.append(QJsonDocument::fromJson(frame).object()); }
    void ToKeeper(const QByteArray& line) override { keeper.append(QByteArray(line.constData(), line.size())); }
    void ToDisk(const QJsonObject& request) override { disk.append(request); }

    QList<QJsonObject> disk;
    QList<QByteArray> keeper;
    QList<QJsonObject> haoma;
};

class Core {
   public:
    Core() : dispatcher(&store, &outbox) {
        dispatcher.SetNoteKeyRule([this](const QString& folder, const QSet<QString>&  ) {
            ++keys;
            const QString id = QStringLiteral("new-%1").arg(keys);
            return em::NoteKey{folder + QLatin1Char('/') + id + QStringLiteral(".md"), id};
        });
        dispatcher.SetListener([this](em::PartSet parts, em::ViewSet  ) {
            if (parts.Has(em::Part::Settings) && onSettings) {
                onSettings();
            }
            if (parts.Has(em::Part::CoverNotes) && onChange) {
                onChange();
            }
            if (parts.Has(em::Part::Lock) && onLock) {
                onLock();
            }
            if ((parts.Has(em::Part::Chats) || parts.Has(em::Part::Contacts) || parts.Has(em::Part::Calls)) &&
                onChats) {
                onChats();
            }
            if ((parts.Has(em::Part::Session) || parts.Has(em::Part::Settings)) && onSelf) {
                onSelf();
            }
            if (parts.Has(em::Part::Timeline) && onTimeline) {
                onTimeline();
            }
            if (parts.Has(em::Part::Drafts) && onDrafts) {
                onDrafts();
            }
            if (parts.Has(em::Part::Status) && onStatus) {
                onStatus();
            }
            if (parts.Has(em::Part::Links) && onLinks) {
                onLinks();
            }
            if (parts.Has(em::Part::LinkedDevices) && onLinked) {
                onLinked();
            }
            if (parts.Has(em::Part::Invites) && onInvites) {
                onInvites();
            }
            if (parts.Has(em::Part::Erase) && onErase) {
                onErase();
            }
            if (parts.Has(em::Part::Files) && onFiles) {
                onFiles();
            }
        });
        dispatcher.SetNotesSink(
            {.opened = [this](const QJsonObject& note) {
                 if (onText) {
                     onText(note);
                 }
             },
             .saved = {},
             .refused = {},
             .reloadRefused = [this](const QJsonObject& refused) {
                 if (onReloadRefused) {
                     onReloadRefused(refused);
                 }
             },
             .draft = {},
             .read = {},
             .restored = {},
             .search = {},
             .attached = {},
             .foundAttachment = {}});
    }
    Core(const Core&) = delete;
    Core& operator=(const Core&) = delete;
    Core(Core&&) = delete;
    Core& operator=(Core&&) = delete;
    ~Core() = default;

    void Start(const QJsonArray& items) {
        System(em::system_events::kNotesStart);
        Reply(LastId(), Tree(items));
    }
    void Scan(const QJsonArray& items) {
        System(em::system_events::kNotesScanTimer);
        Reply(LastId(), Tree(items));
    }
    void ScanNothing() {
        System(em::system_events::kNotesScanTimer);
        Reply(LastId(), {{QStringLiteral("changed"), false}});
    }
    static QJsonObject Tree(const QJsonArray& items) {
        return {{QStringLiteral("changed"), true}, {QStringLiteral("items"), items}, {QStringLiteral("garbage"), QJsonObject()}};
    }
    void Act(std::string_view name, const QJsonObject& args = {}) { dispatcher.OnAction(em::Source::Person, name, args); }
    void System(std::string_view name, const QJsonObject& args = {}) {
        dispatcher.OnAction(em::Source::System, name, args);
    }
    [[nodiscard]] QString LastId() const { return outbox.disk.last().value(QStringLiteral("id")).toString(); }
    [[nodiscard]] QString LastVerb() const { return outbox.disk.last().value(QStringLiteral("verb")).toString(); }
    [[nodiscard]] QString IdOf(std::string_view verb) const {
        for (auto it = outbox.disk.crbegin(); it != outbox.disk.crend(); ++it) {
            if (it->value(QStringLiteral("verb")).toString() == Word(verb)) {
                return it->value(QStringLiteral("id")).toString();
            }
        }
        return {};
    }
    void Reply(const QString& id, const QJsonObject& fields = {}) {
        QJsonObject reply = fields;
        reply.insert(QStringLiteral("id"), id);
        reply.insert(QStringLiteral("ok"), true);
        dispatcher.OnDiskReply(reply);
    }
    void Refuse(const QString& id, std::string_view code, const QJsonObject& fields = {}) {
        QJsonObject reply = fields;
        reply.insert(QStringLiteral("id"), id);
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"), Word(code));
        dispatcher.OnDiskReply(reply);
    }
    void Opened(const QString& id, const QString& key, const QString& text) {
        Reply(id, {{QStringLiteral("key"), key}, {QStringLiteral("text"), text}, {QStringLiteral("hash"), QStringLiteral("h")}});
    }
    void Messenger() {
        const auto keeper = [this](const char* line) { dispatcher.OnKeeperLine(QByteArray(line)); };
        keeper(R"({"event":"started","first_run":false,"vault_exists":true,"mode":"hard-lock"})");
        System(em::system_events::kArmKeys);
        Act(em::person_actions::kSubmitUnlockPin);
        SendSecret(dispatcher, em::keeper::kCheckPin, u"0000");
        keeper(R"({"id":"k-1","ok":true,"match":true})");
        Act(em::person_actions::kSubmitPassphrase);
        SendSecret(dispatcher, em::keeper::kUnlock, u"p");
        keeper(R"({"event":"mode_changed","mode":"unlocked","reason":"person"})");
    }
    [[nodiscard]] em::NotesPart& Notes() { return store.coverNotes; }

    em::Store store;
    DiskOutbox outbox;
    em::Dispatcher dispatcher;
    std::function<void()> onChange;
    std::function<void()> onSettings;
    std::function<void()> onLock;
    std::function<void()> onChats;
    std::function<void()> onTimeline;
    std::function<void()> onDrafts;
    std::function<void()> onStatus;
    std::function<void()> onSelf;
    std::function<void()> onLinks;
    std::function<void()> onLinked;
    std::function<void()> onInvites;
    std::function<void()> onErase;
    std::function<void()> onFiles;
    std::function<void(const QJsonObject&)> onText;
    std::function<void(const QJsonObject&)> onReloadRefused;
    int keys = 0;
};

}  
