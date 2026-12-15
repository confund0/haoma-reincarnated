
#include "src/core/settings_draft.h"

#include <QDir>
#include <QLatin1StringView>
#include <QLoggingCategory>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

#include "src/core/chat_details.h"
#include "src/core/events_map.h"

namespace haoma::desktop::settings_draft {
namespace {

Q_LOGGING_CATEGORY(lcSettings, "haoma.settings")

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

bool InSave(SaveStep step) { return step == SaveStep::Held || step == SaveStep::Due || step == SaveStep::Out; }

SavePart& PartOf(SettingsDraft& draft, Where part) { return draft.parts.at(static_cast<std::size_t>(part)); }

const SavePart& PartOf(const SettingsDraft& draft, Where part) {
    return draft.parts.at(static_cast<std::size_t>(part));
}

bool IsKeeperPart(Where part) { return part == Where::Preset || part == Where::Vault; }

std::string_view RequestOf(Where part) {
    switch (part) {
        case Where::Preset:
            return keeper::kApplyPreset;
        case Where::Vault:
            return keeper::kWriteSettings;
        case Where::Nick:
            return wire::kSetNick;
        case Where::ChatDefaults:
            return wire::kSetChatDefaults;
    }
    return {};
}

QString PartWord(Where part) { return ToQString(RequestOf(part)); }

QStringList IdsOut(const SettingsDraft& draft) {
    QStringList ids;
    for (const SavePart& part : draft.parts) {
        if (part.step == SaveStep::Out) {
            ids.append(part.id);
        }
    }
    return ids;
}

QString SentTier(const SettingsDraft& draft) { return draft.sent.value(ToQString(kThreatProfileKey)).toString(); }

QJsonValue TierValue(const Store& store, const QString& tier, const QString& key) {
    return store.settings.presets.value(tier).toObject().value(key);
}

Where KeyPart(const Store& store, const Field& field) {
    const SettingsDraft& draft = store.drafts.settings;
    const QString key = ToQString(field.key);
    const QString tier = SentTier(draft);
    if (field.where == Where::Vault && !tier.isEmpty() && TierValue(store, tier, key) == draft.sent.value(key)) {
        return Where::Preset;
    }
    return field.where;
}

QStringList KeysSent(const Store& store, Where part) {
    QStringList keys;
    for (const QString& key : store.drafts.settings.sent.keys()) {
        const Field* field = FindField(key);
        if (field != nullptr && KeyPart(store, *field) == part) {
            keys.append(key);
        }
    }
    return keys;
}

void DropSaved(SettingsDraft& draft, const QStringList& keys) {
    for (const QString& key : keys) {
        if (draft.fields.contains(key) && draft.fields.value(key) == draft.sent.value(key)) {
            draft.fields.remove(key);
        }
    }
}

void RefuseSent(Store& store, Where part, const QString& code) {
    for (const QString& key : KeysSent(store, part)) {
        store.drafts.settings.refused.insert(key, code);
    }
}

void PartDone(SettingsDraft& draft, Where part) {
    SavePart& done = PartOf(draft, part);
    done.step = SaveStep::Done;
    done.id.clear();
}

void KeeperDone(SettingsDraft& draft, Where part) {
    PartDone(draft, part);
    SavePart& vault = PartOf(draft, Where::Vault);
    if (vault.step == SaveStep::Held) {
        vault.step = SaveStep::Due;
        return;
    }
    for (SavePart& held : draft.parts) {
        if (held.step == SaveStep::Held) {
            held.step = SaveStep::Due;
        }
    }
}

void StopAfterPreset(Store& store, const QString& code) {
    SettingsDraft& draft = store.drafts.settings;
    RefuseSent(store, Where::Preset, code);
    PartDone(draft, Where::Preset);
    for (const Where where : kParts) {
        if (InSave(PartOf(draft, where).step)) {
            qCDebug(lcSettings) << PartWord(where) << ": the preset was not saved; not sent";
            RefuseSent(store, where, ToQString(kWithRefused));
            PartDone(draft, where);
        }
    }
}

void EndIfDone(SettingsDraft& draft) {
    if (Waiting(draft)) {
        return;
    }
    if (std::ranges::any_of(draft.parts, [](const SavePart& part) { return part.step != SaveStep::None; })) {
        qCDebug(lcSettings) << "save ended; reasons" << draft.refused.keys();
    }
    draft.parts = {};
    draft.sent = QJsonObject();
}

bool Busy(const SettingsDraft& draft, const char* what) {
    if (!Waiting(draft)) {
        return false;
    }
    qCDebug(lcSettings) << what << ": a save waits for" << IdsOut(draft) << "; dropped";
    return true;
}

void Finish(Store& store) {
    EndIfDone(store.drafts.settings);
    Follow(store);
}

bool KindFits(const Store& store, const Field& field, const QJsonValue& value) {
    switch (field.control) {
        case Control::Switch:
            return value.isBool();
        case Control::Text:
            return value.isString();
        case Control::Retention:
            return value.isDouble() &&
                   (value == Saved(store, field) ||
                    std::ranges::any_of(chatdetails::kLevels, [&value](const chatdetails::Level& level) {
                        return value == QJsonValue(level.seconds);
                    }));
        case Control::Choice:
            return value.isString() &&
                   (value == Saved(store, field) || std::ranges::any_of(Choices(field), [&value](const Choice& choice) {
                        return value.toString() == ToQString(choice.value);
                    }));
        case Control::Seconds: {
            const double number = value.toDouble(-1);
            return value.isDouble() && std::trunc(number) == number &&
                   (value == Saved(store, field) ||
                    (number >= Least(field) && number <= std::numeric_limits<int>::max()));
        }
        case Control::Folder:
            return value.isString() && (value.toString().isEmpty() || QDir::isAbsolutePath(value.toString()));
    }
    return false;
}

QJsonValue SentOrSaved(const Store& store, std::string_view key) {
    const QString name = ToQString(key);
    const QJsonObject& sent = store.drafts.settings.sent;
    return sent.contains(name) ? sent.value(name) : Saved(store, *FindField(name));
}

bool Pinned(const Store& store, const Field& field, const QJsonValue& value) {
    const QString tier = store.drafts.settings.fields.value(ToQString(kThreatProfileKey)).toString();
    if (field.where != Where::Vault || tier.isEmpty()) {
        return false;
    }
    const QJsonObject values = store.settings.presets.value(tier).toObject();
    const QString key = ToQString(field.key);
    return values.contains(key) && values.value(key) != value;
}

bool SelfDestructRefused(const Store& store, const Field& field, const QJsonValue& value) {
    if (field.key != kPanicActionKey || value.toString() != ToQString(keeper::kPanicActionSelfDestruct) ||
        Saved(store, field) == value) {
        return false;
    }
    qCDebug(lcSettings) << "refused: self-destruct goes into the draft only through the consent dialog";
    return true;
}

bool HoldValue(Store& store, const Field& field, const QJsonValue& value) {
    QJsonObject& held = store.drafts.settings.fields;
    const QString key = ToQString(field.key);
    if (value == Saved(store, field) && !Pinned(store, field, value)) {
        if (!held.contains(key)) {
            return false;
        }
        held.remove(key);
        return true;
    }
    if (held.contains(key) && held.value(key) == value) {
        return false;
    }
    held.insert(key, value);
    return true;
}

bool Hold(Store& store, const Field& field, const QJsonValue& value) {
    return !SelfDestructRefused(store, field, value) && HoldValue(store, field, value);
}

bool FillPreset(Store& store, const QString& tier) {
    const QJsonObject values = store.settings.presets.value(tier).toObject();
    bool changed = false;
    QStringList filled;
    QStringList unknown;
    for (const Field& field : kFields) {
        const QString key = ToQString(field.key);
        if (field.where == Where::Preset || !values.contains(key)) {
            continue;
        }
        if (!Known(store, field)) {
            unknown.append(key);
            continue;
        }
        changed = Hold(store, field, values.value(key)) || changed;
        filled.append(key);
    }
    qCDebug(lcSettings) << "preset filled" << filled << "not known, kept" << unknown;
    return changed;
}

bool TakeBackTier(SettingsDraft& draft, const QJsonObject& values) {
    bool changed = false;
    for (const QString& key : draft.fields.keys()) {
        if (key != ToQString(kThreatProfileKey) && values.contains(key) &&
            draft.fields.value(key) == values.value(key)) {
            draft.fields.remove(key);
            draft.refused.remove(key);
            changed = true;
        }
    }
    return changed;
}

}  

const Field* FindField(const QString& key) {
    const auto* found = std::ranges::find_if(kFields, [&key](const Field& field) { return ToQString(field.key) == key; });
    return found == kFields.end() ? nullptr : found;
}

QString SectionWord(Section section) {
    switch (section) {
        case Section::Profile:
            return QStringLiteral("Profile");
        case Section::ChatDefaults:
            return QStringLiteral("Chat defaults");
        case Section::Notifications:
            return QStringLiteral("Notifications");
        case Section::Security:
            return QStringLiteral("Security");
        case Section::Appearance:
            return QStringLiteral("Appearance");
        case Section::Files:
            return QStringLiteral("Files");
        case Section::Tor:
            return QStringLiteral("Tor");
        case Section::LinkedDevices:
            return QStringLiteral("Linked devices");
        case Section::Advanced:
            return QStringLiteral("Advanced");
    }
    return {};
}

TorStatus TorStatusOf(const Store& store) {
    const bool set = store.settings.torPasswordSet;
    if (!store.settings.vaultFieldsRead) {
        return {.head = store.session.systemTor ? "System tor — control-port password" : "Embedded tor — cookie auth",
                .line = ""};
    }
    if (!store.session.systemTor) {
        return {.head = "Embedded tor — cookie auth",
                .line = set ? "Password override: set, and not used: haomad runs its own tor. It is used with "
                              "--system-tor only."
                            : "Password override: not set."};
    }
    if (set) {
        return {.head = "System tor — control-port password", .line = "Password: configured."};
    }
    return {.head = "System tor — control-port password",
            .line = "Password: not set — the system tor must accept its cookie, or haomad cannot reach it.",
            .warn = true};
}

std::span<const Choice> Choices(const Field& field) {
    if (field.key == kIdleActionKey) {
        return kIdleActions;
    }
    if (field.key == kPanicActionKey) {
        return kPanicActions;
    }
    if (field.key == kThreatProfileKey) {
        return kPresets;
    }
    return {};
}

int Least(const Field& field) { return field.key == kIdleTimeoutKey ? 1 : 0; }

bool Known(const Store& store, const Field& field) {
    switch (field.where) {
        case Where::Preset:
            return store.settings.vaultFieldsRead && !store.settings.presets.isEmpty();
        case Where::Vault:
            return store.settings.vaultFieldsRead;
        case Where::Nick:
        case Where::ChatDefaults:
            break;
    }
    return store.settings.welcomed;
}

QString PresetStatus(const Store& store) {
    const QString tier = store.settings.vaultFields.value(ToQString(kThreatProfileKey)).toString();
    if (tier.isEmpty()) {
        return QStringLiteral("Not picked yet");
    }
    const auto* choice =
        std::ranges::find_if(kPresets, [&tier](const Choice& item) { return ToQString(item.value) == tier; });
    const QString word = choice == kPresets.end() ? tier : QString::fromUtf8(choice->label);
    const QJsonObject values = store.settings.presets.value(tier).toObject();
    const bool drifted = std::ranges::any_of(kFields, [&store, &values](const Field& field) {
        const QString key = ToQString(field.key);
        return field.where == Where::Vault && values.contains(key) && Saved(store, field) != values.value(key);
    });
    return drifted ? word + QStringLiteral(" — changed since") : word;
}

QJsonValue Saved(const Store& store, const Field& field) {
    const QJsonValue vault = store.settings.vaultFields.value(ToQString(field.key));
    switch (field.control) {
        case Control::Text:
            return store.settings.selfNick;
        case Control::Retention:
            return static_cast<qint64>(store.settings.defaultRetentionSec);
        case Control::Choice:
            if (field.key == kIdleActionKey && vault.toString().isEmpty()) {
                return ToQString(kIdleActions.front().value);
            }
            return vault.toString();
        case Control::Seconds:
            if (field.key == kIdleTimeoutKey && vault.toInteger() <= 0) {
                return kDefaultIdleSeconds;
            }
            return vault.toInteger();
        case Control::Folder:
            return vault.toString();
        case Control::Switch:
            break;
    }
    if (field.key == kReceiptsKey) {
        return store.settings.defaultSendReceipts;
    }
    return vault.toBool();
}

QJsonValue Value(const Store& store, const Field& field) {
    const QJsonObject& held = store.drafts.settings.fields;
    const QString key = ToQString(field.key);
    return held.contains(key) ? held.value(key) : Saved(store, field);
}

bool Changed(const Store& store, const Field& field) {
    const QJsonObject& held = store.drafts.settings.fields;
    const QString key = ToQString(field.key);
    if (!held.contains(key)) {
        return false;
    }
    if (field.control == Control::Text) {
        return held.value(key).toString().trimmed() != Saved(store, field).toString();
    }
    return held.value(key) != Saved(store, field) || Pinned(store, field, held.value(key));
}

int ChangedCount(const Store& store) {
    return static_cast<int>(
        std::ranges::count_if(kFields, [&store](const Field& field) { return Changed(store, field); }));
}

bool Saveable(const Store& store) {
    return std::ranges::any_of(
        kFields, [&store](const Field& field) { return Changed(store, field) && Known(store, field); });
}

bool SectionChanged(const Store& store, Section section) {
    return std::ranges::any_of(
        kFields, [&](const Field& field) { return field.section == section && Changed(store, field); });
}

QStringList ChangedFields(const Store& store) {
    QStringList lines;
    for (const Field& field : kFields) {
        if (Changed(store, field)) {
            lines.append(SectionWord(field.section) + QStringLiteral(": ") + QString::fromUtf8(field.label));
        }
    }
    return lines;
}

bool Waiting(const SettingsDraft& draft) {
    return std::ranges::any_of(draft.parts, [](const SavePart& part) { return InSave(part.step); });
}

QString Refused(const Store& store, const Field& field) {
    if (!Changed(store, field)) {
        return {};
    }
    return store.drafts.settings.refused.value(ToQString(field.key)).toString();
}

QStringList BarReasons(const Store& store) {
    QStringList lines;
    const QJsonObject& refused = store.drafts.settings.refused;
    for (auto it = refused.begin(); it != refused.end(); ++it) {
        if (FindField(it.key()) == nullptr) {
            lines.append(Reason(it.value().toString()) + QStringLiteral(" (") + it.key() + QLatin1Char(')'));
        }
    }
    const QJsonObject& stored = store.drafts.settings.storedRefused;
    for (auto it = stored.begin(); it != stored.end(); ++it) {
        const Field* field = FindField(it.key());
        const QString name = field != nullptr ? QString::fromUtf8(field->label) : it.key();
        lines.append(Reason(it.value().toString()) + QStringLiteral(" (") + name + QLatin1Char(')'));
    }
    return lines;
}

QString Reason(const QString& code) {
    struct Sentence {
        std::string_view code;
        const char* text;
    };
    static constexpr auto kSentences = std::to_array<Sentence>({
        {keeper::kBadFieldInvalidValue, "Not saved: the vault does not take this value."},
        {keeper::kBadFieldUnknownField, "Not saved: the vault does not know this field."},
        {kWithRefused, "Not saved: another field in this save was refused."},
        {kNotSent, "Not saved: no answer came. Try again."},
        {keeper::kCodeLocked, "Not saved: the messenger was locked."},
        {keeper::kCodeResealFailed, "Not saved: the vault could not be written."},
        {keeper::kCodeRestorePending, "Not saved: a restore of the vault did not finish."},
        {keeper::kCodeBadRequest, "Not saved: the request was refused."},
        {keeper::kCodeVaultFailed, "The vault may not have saved it. The page shows what the vault holds now."},
        {"bad_nick", "Not saved: the nick is empty or too long, or haoma could not store it."},
        {"persist_failed", "Not saved: haoma could not store it."},
    });
    const auto* found =
        std::ranges::find_if(kSentences, [&code](const Sentence& sentence) { return ToQString(sentence.code) == code; });
    return found == kSentences.end() ? QStringLiteral("Not saved. Try again.") : QString::fromUtf8(found->text);
}

bool Edit(Store& store, const QJsonObject& args) {
    const QString key = args.value(QLatin1StringView("key")).toString();
    const Field* field = FindField(key);
    if (field == nullptr) {
        qCDebug(lcSettings) << "edit of" << key << ": no field; dropped";
        return false;
    }
    if (!Known(store, *field)) {
        qCDebug(lcSettings) << "edit of" << key << ": its saved value is not known; dropped";
        return false;
    }
    if (Busy(store.drafts.settings, "edit")) {
        return false;
    }
    const QJsonValue value = args.value(QLatin1StringView("value"));
    if (!KindFits(store, *field, value)) {
        qCDebug(lcSettings) << "edit of" << key << ": a value of another kind; dropped";
        return false;
    }
    if (field->where != Where::Preset) {
        return Hold(store, *field, value);
    }
    SettingsDraft& draft = store.drafts.settings;
    const QString before = draft.fields.value(key).toString();
    const QString tier = value.toString();
    bool changed = !before.isEmpty() && before != tier &&
                   TakeBackTier(draft, store.settings.presets.value(before).toObject());
    changed = Hold(store, *field, value) || changed;
    if (!tier.isEmpty()) {
        changed = FillPreset(store, tier) || changed;
    }
    return Follow(store) || changed;
}

bool Reset(Store& store, const QJsonObject& args) {
    const QString key = args.value(QLatin1StringView("key")).toString();
    SettingsDraft& draft = store.drafts.settings;
    if (Busy(draft, "reset") || (!draft.fields.contains(key) && !draft.refused.contains(key))) {
        return false;
    }
    if (key == ToQString(kThreatProfileKey)) {
        TakeBackTier(draft, store.settings.presets.value(draft.fields.value(key).toString()).toObject());
    }
    draft.fields.remove(key);
    draft.refused.remove(key);
    if (const Field* field = FindField(key); field != nullptr && Known(store, *field)) {
        Hold(store, *field, Saved(store, *field));
    }
    Follow(store);
    qCDebug(lcSettings) << "reset" << key;
    return true;
}

bool Revert(Store& store) {
    SettingsDraft& draft = store.drafts.settings;
    if (Busy(draft, "revert") ||
        (draft.fields.isEmpty() && draft.refused.isEmpty() && draft.storedRefused.isEmpty())) {
        return false;
    }
    qCDebug(lcSettings) << "revert" << draft.fields.keys();
    draft.fields = QJsonObject();
    draft.refused = QJsonObject();
    draft.storedRefused = QJsonObject();
    return true;
}

bool StartSave(Store& store) {
    SettingsDraft& draft = store.drafts.settings;
    if (Waiting(draft)) {
        qCDebug(lcSettings) << "save: one waits for" << IdsOut(draft) << "; not started";
        return false;
    }
    QJsonObject sent;
    for (const Field& field : kFields) {
        if (!Changed(store, field) || !Known(store, field)) {
            continue;
        }
        const QString key = ToQString(field.key);
        sent.insert(key, draft.fields.value(key));
    }
    if (sent.isEmpty()) {
        qCDebug(lcSettings) << (ChangedCount(store) > 0 ? "save: no change whose saved value is known; not started"
                                                        : "save: nothing changed; not started");
        return false;
    }
    draft.sent = sent;
    draft.refused = QJsonObject();
    draft.storedRefused = QJsonObject();
    std::array<bool, kParts.size()> in{};
    for (const QString& key : sent.keys()) {
        in.at(static_cast<std::size_t>(KeyPart(store, *FindField(key)))) = true;
    }
    const bool keeper = in.at(static_cast<std::size_t>(Where::Preset)) || in.at(static_cast<std::size_t>(Where::Vault));
    bool keeperFirst = true;
    for (const Where where : kParts) {
        SavePart& part = PartOf(draft, where);
        part.id.clear();
        if (!in.at(static_cast<std::size_t>(where))) {
            part.step = SaveStep::None;
        } else if (IsKeeperPart(where)) {
            part.step = keeperFirst ? SaveStep::Due : SaveStep::Held;
            keeperFirst = false;
        } else {
            part.step = keeper ? SaveStep::Held : SaveStep::Due;
        }
    }
    qCDebug(lcSettings) << "save started; keys" << sent.keys() << "with the preset" << KeysSent(store, Where::Preset);
    return true;
}

bool Follow(Store& store) {
    SettingsDraft& draft = store.drafts.settings;
    bool changed = false;
    for (const QString& key : draft.fields.keys()) {
        const Field* field = FindField(key);
        if (field == nullptr || (Known(store, *field) && draft.fields.value(key) == Saved(store, *field) &&
                                 !Pinned(store, *field, draft.fields.value(key)))) {
            draft.fields.remove(key);
            changed = true;
        }
    }
    for (const QString& key : draft.refused.keys()) {
        const Field* field = FindField(key);
        if (field != nullptr && !Changed(store, *field)) {
            draft.refused.remove(key);
            changed = true;
        }
    }
    return changed;
}

bool HoldSelfDestruct(Store& store) {
    const Field* field = FindField(ToQString(kPanicActionKey));
    if (field == nullptr || !Known(store, *field)) {
        qCDebug(lcSettings) << "self-destruct consented, but the panic action's saved value is not known; dropped";
        return false;
    }
    if (Busy(store.drafts.settings, "self-destruct")) {
        return false;
    }
    return HoldValue(store, *field, QJsonValue(ToQString(keeper::kPanicActionSelfDestruct)));
}

namespace {

const Where* KeeperPartOut(const SettingsDraft& draft, const QString& id) {
    const auto* part = std::ranges::find_if(kParts, [&draft, &id](Where where) {
        const SavePart& out = PartOf(draft, where);
        return IsKeeperPart(where) && !id.isEmpty() && out.id == id && out.step == SaveStep::Out;
    });
    return part == kParts.end() ? nullptr : part;
}

}  

bool KeeperSaved(Store& store, const QString& id) {
    SettingsDraft& draft = store.drafts.settings;
    const Where* part = KeeperPartOut(draft, id);
    if (part == nullptr) {
        return false;
    }
    qCDebug(lcSettings) << PartWord(*part) << "saved; id" << id;
    draft.storedRefused = QJsonObject();
    DropSaved(draft, KeysSent(store, *part));
    KeeperDone(draft, *part);
    Finish(store);
    return true;
}

bool KeeperRefused(Store& store, const KeeperRefusal& refusal) {
    SettingsDraft& draft = store.drafts.settings;
    const Where* part = KeeperPartOut(draft, refusal.id);
    if (part == nullptr) {
        return false;
    }
    qCDebug(lcSettings) << PartWord(*part) << "refused; id" << refusal.id << "code" << refusal.code << "bad fields"
                        << refusal.badFields.keys();
    if (*part == Where::Preset) {
        StopAfterPreset(store, refusal.code);
        Finish(store);
        return true;
    }
    if (refusal.badFields.isEmpty()) {
        RefuseSent(store, Where::Vault, refusal.code);
    } else {
        RefuseSent(store, Where::Vault, ToQString(kWithRefused));
        for (auto it = refusal.badFields.begin(); it != refusal.badFields.end(); ++it) {
            const bool stored = FindField(it.key()) != nullptr && !draft.sent.contains(it.key());
            (stored ? draft.storedRefused : draft.refused).insert(it.key(), it.value().toString());
        }
    }
    KeeperDone(draft, Where::Vault);
    Finish(store);
    return true;
}

bool HaomaSaved(Store& store, Where part, const QString& id) {
    SettingsDraft& draft = store.drafts.settings;
    const SavePart& out = PartOf(draft, part);
    if (IsKeeperPart(part) || id.isEmpty() || id != out.id || out.step != SaveStep::Out) {
        return false;
    }
    qCDebug(lcSettings) << PartWord(part) << "saved; id" << id;
    DropSaved(draft, KeysSent(store, part));
    PartDone(draft, part);
    Finish(store);
    return true;
}

bool HaomaRefused(Store& store, const HaomaRefusal& refusal) {
    SettingsDraft& draft = store.drafts.settings;
    const auto* part = std::ranges::find_if(
        kParts, [&refusal](Where where) { return !IsKeeperPart(where) && PartWord(where) == refusal.request; });
    if (part == kParts.end()) {
        return false;
    }
    const SavePart& out = PartOf(draft, *part);
    if (refusal.id.isEmpty() || refusal.id != out.id || out.step != SaveStep::Out) {
        return false;
    }
    qCDebug(lcSettings) << refusal.request << "refused; id" << refusal.id << "code" << refusal.code;
    RefuseSent(store, *part, refusal.code);
    PartDone(draft, *part);
    Finish(store);
    return true;
}

bool HaomaConnection(Store& store) {
    SettingsPart& settings = store.settings;
    bool changed = settings.welcomed || settings.synced;
    settings.welcomed = false;
    settings.synced = false;
    SettingsDraft& draft = store.drafts.settings;
    bool ended = false;
    for (const Where where : kParts) {
        const SavePart& part = PartOf(draft, where);
        if (IsKeeperPart(where) || !InSave(part.step)) {
            continue;
        }
        qCDebug(lcSettings) << PartWord(where) << "id" << part.id << ": no reply will come";
        RefuseSent(store, where, ToQString(kNotSent));
        PartDone(draft, where);
        ended = true;
    }
    if (ended) {
        Finish(store);
    }
    return changed || ended;
}

bool KeeperGone(Store& store) {
    SettingsDraft& draft = store.drafts.settings;
    if (!InSave(PartOf(draft, Where::Preset).step) && !InSave(PartOf(draft, Where::Vault).step)) {
        return false;
    }
    qCDebug(lcSettings) << "keeper ids" << IdsOut(draft) << ": the keeper is gone; no reply will come";
    for (const Where where : kParts) {
        const SaveStep step = PartOf(draft, where).step;
        if (IsKeeperPart(where) ? InSave(step) : step == SaveStep::Held) {
            RefuseSent(store, where, ToQString(kNotSent));
            PartDone(draft, where);
        }
    }
    Finish(store);
    return true;
}

bool TakeLock(Store& store, bool haomaStops) {
    if (!haomaStops || store.drafts.settings == SettingsDraft{}) {
        return false;
    }
    qCDebug(lcSettings) << "draft and save dropped at the lock";
    store.drafts.settings = SettingsDraft{};
    return true;
}

std::optional<QJsonObject> PresetArgs(const Store& store) {
    const SettingsDraft& draft = store.drafts.settings;
    if (PartOf(draft, Where::Preset).step != SaveStep::Due) {
        return std::nullopt;
    }
    return QJsonObject{{QLatin1StringView("preset"), SentTier(draft)}};
}

std::optional<QJsonObject> WriteArgs(const Store& store) {
    const SettingsDraft& draft = store.drafts.settings;
    if (PartOf(draft, Where::Vault).step != SaveStep::Due) {
        return std::nullopt;
    }
    QJsonObject fields;
    for (const QString& key : KeysSent(store, Where::Vault)) {
        fields.insert(key, draft.sent.value(key));
    }
    return QJsonObject{{QLatin1StringView("fields"), fields}};
}

std::optional<QJsonObject> NickArgs(const Store& store) {
    const SettingsDraft& draft = store.drafts.settings;
    if (PartOf(draft, Where::Nick).step != SaveStep::Due) {
        return std::nullopt;
    }
    return QJsonObject{{QLatin1StringView("nick"), draft.sent.value(ToQString(kNickKey)).toString().trimmed()}};
}

std::optional<QJsonObject> ChatDefaultsArgs(const Store& store) {
    if (PartOf(store.drafts.settings, Where::ChatDefaults).step != SaveStep::Due) {
        return std::nullopt;
    }
    return QJsonObject{
        {QLatin1StringView("retention_sec"), SentOrSaved(store, kRetentionKey).toInteger()},
        {QLatin1StringView("send_receipts"), SentOrSaved(store, kReceiptsKey).toBool()},
    };
}

std::optional<QJsonObject> SyncArgs(const Store& store) {
    if (!store.settings.vaultFieldsRead) {
        return std::nullopt;
    }
    QJsonObject snapshot;
    for (const std::string_view key : kSyncKeys) {
        const QString name = ToQString(key);
        if (store.settings.vaultFields.contains(name)) {
            snapshot.insert(name, store.settings.vaultFields.value(name));
        }
    }
    snapshot.insert(QLatin1StringView("has_tor_password"), store.settings.torPasswordSet);
    return QJsonObject{{QLatin1StringView("settings"), snapshot}};
}

bool Sent(Store& store, std::string_view request, const QString& id) {
    SettingsDraft& draft = store.drafts.settings;
    if (request == wire::kSyncSettings) {
        qCDebug(lcSettings) << "sync_settings sent on this connection";
        store.settings.synced = true;
        return false;
    }
    const auto* where = std::ranges::find_if(kParts, [request](Where part) { return RequestOf(part) == request; });
    if (where == kParts.end()) {
        return false;
    }
    SavePart& part = PartOf(draft, *where);
    if (part.step != SaveStep::Due) {
        return false;
    }
    if (id.isEmpty()) {
        qCDebug(lcSettings) << PartWord(*where) << "not sent; its part refused";
        if (*where == Where::Preset) {
            StopAfterPreset(store, ToQString(kNotSent));
        } else {
            RefuseSent(store, *where, ToQString(kNotSent));
            if (*where == Where::Vault) {
                KeeperDone(draft, *where);
            } else {
                PartDone(draft, *where);
            }
        }
        Finish(store);
        return true;
    }
    part.step = SaveStep::Out;
    part.id = id;
    return false;
}

}  
