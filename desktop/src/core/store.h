
#pragma once

#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <array>
#include <cstdint>
#include <optional>

#include "src/core/screens.h"
#include "src/core/store_calls.h"
#include "src/core/store_files.h"

namespace haoma::desktop {

struct ClientFocus {
    QString chatId;
    int scrollPosition = 0;

    bool operator==(const ClientFocus&) const = default;
};

struct GateSent {
    QString heldChat;
    std::optional<ClientFocus> focus;
    std::optional<QString> markAsk;

    bool operator==(const GateSent&) const = default;
};

struct SessionPart {
    QString apiAddr;
    QString certPath;
    QString tokenPath;
    QString selfPresence;
    bool haomaConnected = false;
    GateSent gateSent;
    QString daemonVersion;
    int protocolVersion = 0;
    QString daemonDied;
    std::uint64_t daemonDiedCount = 0;
    bool keeperGone = false;
    bool systemTor = false;
    bool beingDestroyed = false;
    QString destroySentence;
    bool eraseWanted = false;
    std::uint64_t selfDestructs = 0;

    bool operator==(const SessionPart&) const = default;
};

struct LockPart {
    screens::Screen screen = screens::Screen::Cover;
    bool windowShown = true;
    bool windowActive = false;
    int pinChecks = 0;
    int passphraseStrikes = 0;
    int locksOut = 0;  
    bool quitting = false;  
    bool started = false;  
    bool firstRun = false;
    bool vaultExists = false;
    QString mode;    
    QString reason;  
    QString armKeys;
    QString refusedVerb;
    QString refusedCode;
    std::uint64_t refusedCount = 0;
    bool resetFailed = false;

    bool operator==(const LockPart&) const = default;
};

struct SettingsPart {
    QJsonObject vaultFields;
    bool pinSet = false;
    bool torPasswordSet = false;
    QJsonObject presets;
    bool vaultFieldsRead = false;
    QString readRefusedCode;
    std::uint64_t refusedCount = 0;
    std::uint64_t savedCount = 0;
    QString actionAnswerId;
    QString actionAnswerCode;
    bool actionAnswerVaultCopy = true;
    QString selfNick;
    bool selfNickIsDefault = false;
    double chatFontScale = 0.0;
    std::uint64_t defaultRetentionSec = 0;
    bool defaultSendReceipts = false;
    bool welcomed = false;
    bool synced = false;
    QString theme;
    double zoom = 1.0;
    bool revealOpenNote = false;
    bool restoreTabs = true;
    int noteMaxWidth = 0;
    QString noteFont;
    static constexpr qsizetype kMaxNoteFontLength = 256;
    static constexpr double kMinZoom = 0.5;
    static constexpr double kMaxZoom = 3.0;
    static constexpr std::array<int, 4> kNoteWidths = {0, 80, 100, 120};

    bool operator==(const SettingsPart&) const = default;
};

struct TimelineRow {
    std::uint64_t recvSeq = 0;
    QString chatId;
    QString direction;  
    QString kind;
    std::int64_t displayTs = 0;
    bool decryptFailed = false;
    QString failReason;
    QString senderPeerId;
    QString envelopeId;
    QString msgId;
    QString deliveryState;
    bool mirroredFromSibling = false;
    std::int64_t editedAt = 0;
    std::int64_t deletedAt = 0;
    QJsonObject body;

    bool operator==(const TimelineRow&) const = default;
};

struct Reaction {
    QString emoji;
    std::int64_t at = 0;  

    bool operator==(const Reaction&) const = default;
};

struct PendingText {
    QString requestId;  
    QString chatId;
    QString text;
    std::int64_t at = 0;  
    QString msgId;        
    QString failReason;
    std::uint64_t serial = 0;
    QString replyTo{};

    bool operator==(const PendingText&) const = default;
};

using Reactions = QHash<QString, QHash<QString, Reaction>>;

struct ChatTimeline {
    QList<TimelineRow> rows;
    Reactions reactions;
    QList<PendingText> pending;
    QList<PendingFile> files;

    bool operator==(const ChatTimeline&) const = default;
};

struct ChatPaging {
    enum class Out : std::uint8_t {
        None,
        Head,   
        Older,  
    };
    Out out = Out::None;
    QString requestId;
    std::int64_t headAbove = 0;
    bool hasMore = true;

    bool operator==(const ChatPaging&) const = default;
};

struct PageAsk {
    QString chatId;
    QString peerId;
    std::int64_t beforeDisplayTs = 0;

    bool operator==(const PageAsk&) const = default;
};

struct ReadGate {
    bool chatTabShown = true;
    bool atBottom = false;

    bool operator==(const ReadGate&) const = default;
};

struct SearchMatch {
    QString msgId;
    std::int64_t displayTs = 0;

    bool operator==(const SearchMatch&) const = default;
};

struct ChatSearch {
    QString chatId;
    QString query;
    bool ask = false;
    QString requestId;
    bool failed = false;
    QList<SearchMatch> matches;
    qsizetype cursor = 0;
    bool truncated = false;
    QString target;
    std::uint64_t targetCount = 0;
    int pagesAsked = 0;
    bool targetFound = false;
    bool jump = false;

    bool operator==(const ChatSearch&) const = default;
};

struct ReplyMiss {
    QString chatId;
    QString msgId;
    std::uint64_t count = 0;

    bool operator==(const ReplyMiss&) const = default;
};

struct TimelinePart {
    QHash<QString, ChatTimeline> chats;
    QString openChat;
    QHash<QString, ChatPaging> paging;
    std::optional<PageAsk> pageAsk;
    ReadGate gate;
    std::optional<ChatSearch> search;
    ReplyMiss replyMiss;
    std::uint64_t pendingSerial = 0;
    std::optional<std::uint64_t> sendAsk;
    std::optional<FileAsk> fileAsk;

    bool operator==(const TimelinePart&) const = default;
};

enum class ChatKind : std::uint8_t {
    Direct,
    Group,
};

struct ChatEntry {
    QString chatId;
    ChatKind kind = ChatKind::Direct;
    QString peerId;
    QString groupName;
    QString groupAlias;
    QString label;
    qint64 retentionTtl = 0;
    bool disableReadReceipts = false;
    bool notificationsMuted = false;
    QString nickOverride;
    QStringList members;
    qint64 createdAt = 0;
    qint64 lastActivityAt = 0;
    qint64 unreadCount = 0;
    bool accepting = false;
    bool sending = false;
    QString chatty;
    QString effective;
    bool waitingForSession = false;
    bool waitingForContact = false;
    qint64 chatStartedAt = 0;

    bool operator==(const ChatEntry&) const = default;
};

struct ChatsPart {
    QList<ChatEntry> rows;

    bool operator==(const ChatsPart&) const = default;
};

struct PeerEntry {
    QString id;
    QString chatId;
    QString nick;
    QString alias;
    QString label;
    qint64 lastActiveAt = 0;
    qint64 lastPassiveAt = 0;
    qint64 retiredAt = 0;
    bool accepting = false;
    bool sending = false;
    QString chatty;
    QString effective;
    bool sibling = false;
    bool unreachable = false;
    bool verified = false;
    bool blocked = false;
    QString fingerprint;

    bool operator==(const PeerEntry&) const = default;
};

struct ContactFingerprint {
    enum class State : std::uint8_t {
        None,
        Loading,
        Ready,
        Unavailable,
    };

    QString peerId;
    State state = State::None;
    QString hex;
    QString requestId;

    bool operator==(const ContactFingerprint&) const = default;
};

struct ContactAsk {
    QString requestId;
    QString peerId;
    QString request;
    bool verified = false;

    bool operator==(const ContactAsk&) const = default;
};

struct ContactRefusal {
    QString peerId;
    QString request;
    QString reason;

    bool operator==(const ContactRefusal&) const = default;
};

struct InheritedContact {
    QString fingerprint;
    QString nick;
    QString alias;
    QString label;
    int devices = 0;
    int paired = 0;
    int offers = 0;
    int open = 0;
    bool waiting = false;
    bool invited = false;

    bool operator==(const InheritedContact&) const = default;
};

enum class PairState : std::uint8_t {
    None,
    Waiting,
    Offering,
    Offered,
    Failed,
    Unknown,
};

struct PairingTurn {
    QString fingerprint;
    bool openOnly = false;

    bool operator==(const PairingTurn&) const = default;
};

struct LostOffer {
    QString fingerprint;
    qint64 sentAt = 0;
    quint64 sentListSeq = 0;

    bool operator==(const LostOffer&) const = default;
};

struct AskOut {
    QString id;
    qint64 sentAt = 0;

    bool operator==(const AskOut&) const = default;
};

struct InheritedPairing {
    QList<InheritedContact> rows;
    bool linked = false;
    QStringList listFailure;
    QHash<QString, PairState> states;
    QHash<QString, QStringList> details;
    QHash<QString, quint64> outcomeListSeq;
    QHash<QString, qint64> offeredUntil;
    QHash<QString, qint64> standingOut;
    quint64 appliedListSeq = 0;
    std::optional<LostOffer> lostOffer;
    QStringList queue;
    QSet<QString> openOnly;
    QString note;
    QSet<QString> offeredThisSession;
    QSet<QString> pushedDuringOffer;
    bool running = false;
    AskOut offer;
    PairingTurn offerTurn;
    quint64 offerListSeq = 0;
    std::optional<PairingTurn> wantOffer;
    bool wantInvitations = false;
    bool wantRequeueRead = false;
    AskOut read;
    bool readRequeue = false;

    bool operator==(const InheritedPairing&) const = default;
};

struct ContactsPart {
    QList<PeerEntry> rows;
    ContactFingerprint fingerprint;
    QString opening;
    QString openingId;
    QList<ContactAsk> asks;
    QList<ContactRefusal> refusals;
    InheritedPairing inherited;
    QSet<QString> fresh;

    bool operator==(const ContactsPart&) const = default;
};

struct SyncWait {
    bool full = false;
    qint64 sentAt = 0;

    bool operator==(const SyncWait&) const = default;
};

struct LinkedDevice {
    QString peerId;
    qint64 linkedAt = 0;

    bool operator==(const LinkedDevice&) const = default;
};

struct DestroyWaiting {
    QString peerId;
    qint64 deadline = 0;
    qint64 startedAt = 0;

    bool operator==(const DestroyWaiting&) const = default;
};

struct DestroyGuard {
    bool set = false;
    QSet<QString> saltHeld;
    std::optional<DestroyWaiting> waiting;

    bool operator==(const DestroyGuard&) const = default;
};

enum class LinkedActionKind : std::uint8_t {
    None,
    Verify,
    Unlink,
    Destroy,
    StopWaiting,
};

struct LinkedAction {
    LinkedActionKind kind = LinkedActionKind::None;
    QString peerId;
    QString pin;
    bool want = false;
    AskOut ask;
    QString note;
    LinkedActionKind noteKind = LinkedActionKind::None;
    bool cardGone = false;

    bool operator==(const LinkedAction&) const = default;
};

enum class LinkMode : std::uint8_t {
    Inviting,
    Joining,
    GuardOnly,
};

enum class LinkPhase : std::uint8_t {
    Collecting,
    Working,
    Done,
};

enum class LinkOutcome : std::uint8_t {
    None,
    Done,
    Warning,
    Failed,
};

struct LinkLogLine {
    QString text;
    LinkOutcome outcome = LinkOutcome::None;
    bool aside = false;
    bool torSlow = false;

    bool operator==(const LinkLogLine&) const = default;
};

enum class LinkStep : std::uint8_t {
    None,
    Offer,      
    Join,       
    SetPin,     
    SaltRead,   
    Check,      
    CloseRead,  
};

struct LinkAsk {
    LinkStep step = LinkStep::None;
    QString id;
    qint64 sentMs = 0;

    bool operator==(const LinkAsk&) const = default;
};

struct LinkRun {
    quint64 id = 0;
    LinkMode mode = LinkMode::Inviting;
    LinkPhase phase = LinkPhase::Collecting;
    QString myPin;
    QString otherPin;
    QString wordsInput;
    QStringList words;
    bool wordsReleased = false;
    QString handleId;
    QString peerId;
    QString adoptedFingerprint;
    bool contactsCleared = false;
    qint64 expiresAt = 0;
    QList<LinkLogLine> log;
    QString note;
    bool busy = false;
    bool failed = false;
    bool retryable = false;
    bool guardStepsStarted = false;
    qint64 dialStartedMs = 0;
    bool closing = false;
    int closeReads = 0;
    LinkStep want = LinkStep::None;
    LinkAsk ask;
    qint64 saltSinceMs = 0;
    qint64 nextReadMs = 0;
    bool wantSync = false;
    bool reconcile = false;
    bool reconcileDevicesRead = false;
    bool reconcileGuardRead = false;

    bool operator==(const LinkRun&) const = default;
};

struct LinkDraft {
    bool joinTab = false;
    QString myPin;
    QString otherPin;
    QString words;

    bool operator==(const LinkDraft&) const = default;
};

struct LinkedDevicesPart {
    std::optional<bool> wantSync;
    AskOut sync;
    bool syncFull = false;
    std::optional<SyncWait> syncWait;
    QString syncWords;
    quint64 syncWordsCount = 0;

    std::optional<QList<LinkedDevice>> devices;
    std::optional<DestroyGuard> guard;
    LinkDraft draft;
    std::optional<LinkRun> run;
    quint64 runSeq = 0;
    QString cancelWant;
    bool completionRead = false;
    QSet<QString> orphanOfferIds;
    QSet<QString> cancelledHandles;
    LinkedAction action;

    bool operator==(const LinkedDevicesPart&) const = default;
};

struct LiveInvite {
    QString handleId;
    QString alias;
    QStringList words;
    bool ready = false;
    qint64 expiresAt = 0;
    QString probeNote;

    bool operator==(const LiveInvite&) const = default;
};

enum class InviteOutcome : std::uint8_t {
    Paired,
    Failed,
    Cancelled,
};

struct EndedInvite {
    QString handleId;
    QString alias;
    InviteOutcome outcome = InviteOutcome::Paired;
    QString peerId;
    QString nick;
    QString reason;
    qint64 at = 0;

    bool operator==(const EndedInvite&) const = default;
};

struct PairJoin {
    QString words;
    QStringList want;
    QString outId;
    qint64 waitingSinceMs = 0;
    QString error;

    bool operator==(const PairJoin&) const = default;
};

struct OfferedInvitation {
    QString msgId;
    QString label;
    qint64 expiresAt = 0;
    QString state;

    bool operator==(const OfferedInvitation&) const = default;
};

struct AcceptOutcome {
    bool ok = false;
    QStringList lines;
    bool torSlow = false;

    bool operator==(const AcceptOutcome&) const = default;
};

struct OfferedToMe {
    QList<OfferedInvitation> rows;
    QStringList listFailure;
    QString note;
    QString acceptingMsgId;
    QString acceptingName;
    bool wantAccept = false;
    AskOut accept;
    std::optional<AcceptOutcome> outcome;

    bool operator==(const OfferedToMe&) const = default;
};

struct InvitesPart {
    quint64 listSeq = 0;
    AskOut read;
    bool startupRead = false;
    QList<LiveInvite> live;
    QList<EndedInvite> ended;
    QHash<QString, QString> cancels;
    PairJoin join;
    OfferedToMe offered;

    bool operator==(const InvitesPart&) const = default;
};
struct BackendStatus {
    bool backendReachable = false;
    int torBootstrap = 0;
    bool torReady = false;
    bool torUnreachable = false;
    int onionCount = 0;

    bool operator==(const BackendStatus&) const = default;
};

struct ReachState {
    bool ok = false;
    qint64 at = 0;

    bool operator==(const ReachState&) const = default;
};

struct SystemProcess {
    QString version;
    QString startedAt;  

    bool operator==(const SystemProcess&) const = default;
};

struct SystemInfo {
    SystemProcess haoma;
    SystemProcess haomad;
    SystemProcess tor;

    bool operator==(const SystemInfo&) const = default;
};

struct BinaryHash {
    QString name;
    QString sha256;

    bool operator==(const BinaryHash&) const = default;
};

struct NoticeSnooze {
    qint64 until = 0;
    int step = 0;

    bool operator==(const NoticeSnooze&) const = default;
};

struct DestroyAttempts {
    int count = 0;
    qint64 lastAt = 0;

    bool operator==(const DestroyAttempts&) const = default;
};

struct StatusPart {
    BackendStatus backend;
    quint64 backendPushes = 0;
    bool torTurnedReady = false;
    QHash<QString, ReachState> selfReach;
    ReachState externalReach;
    QString shownPeer;
    QString resetId;
    QString stateDir;
    QString exportId;
    QString exportName;
    QString exportWords;
    quint64 exportWordsCount = 0;
    SystemInfo system;
    bool systemRead = false;
    QList<BinaryHash> binaries;
    bool binariesAsked = false;
    QStringList missingParts;
    QString osId;
    bool passphraseIsDefault = false;
    bool saysPassphraseIsDefault = true;
    QHash<QString, NoticeSnooze> noticeSnooze;
    bool noticeSnoozeRead = false;
    QString snoozeId;
    std::optional<DestroyAttempts> destroyAttempts;

    bool operator==(const StatusPart&) const = default;
};

enum class NoteKind : std::uint8_t {
    Note,
    Folder,    
    Imported,  
};

enum class NoteState : std::uint8_t {
    Normal,
    Imported,  
    Gone,      
};

struct NoteItem {
    QString key;
    QString parent;  
    NoteKind kind = NoteKind::Imported;
    NoteState state = NoteState::Imported;
    QString id;
    QString title;     
    QString name;      
    QString created;   
    QString modified;  
    QString trashed;   
    qint64 size = 0;
    bool dir = false;        
    bool draft = false;      
    bool container = false;  
    bool opens = true;
    QString sortBy;  
    QString order;           

    bool operator==(const NoteItem&) const = default;
};

struct NoteKey {
    QString key;
    QString id;
};

struct NoteMove {
    QString from;
    QString to;

    bool operator==(const NoteMove&) const = default;
};

struct OpenNote {
    bool loading = true;
    QString loadingId;
    QString newId;
    bool readOnly = false;
    QString reason;  
    bool isNewNote = false;
    std::uint64_t diskChanges = 0;

    bool operator==(const OpenNote&) const = default;
};

struct NotesPart {
    bool running = false;
    bool scanned = false;
    QMap<QString, NoteItem> items;
    QList<NoteMove> moved;
    std::uint64_t treeRev = 0;
    QMap<QString, qint64> garbage;
    QMap<QString, OpenNote> openNotes;
    QList<QString> openOrder;
    QString active;
    int trashTtlDays = 0;
    QString trashNow;
    bool trashOld = false;
    QString diskError;
    QString refusedRequest;
    std::uint64_t refusedCount = 0;
    QSet<QString> fresh;

    bool operator==(const NotesPart&) const = default;
};
enum class SaveStep : std::uint8_t {
    None,  
    Held,  
    Due,   
    Out,   
    Done,  
};

struct SavePart {
    SaveStep step = SaveStep::None;
    QString id;  

    bool operator==(const SavePart&) const = default;
};

struct SettingsDraft {
    QJsonObject fields;
    QJsonObject sent;
    std::array<SavePart, 4> parts{};
    QJsonObject refused;
    QJsonObject storedRefused;

    bool operator==(const SettingsDraft&) const = default;
};

struct StagedReply {
    QString msgId;
    QString text;

    bool operator==(const StagedReply&) const = default;
};

struct OpenEdit {
    QString chatId;
    QString msgId;
    QString before;
    QString text;
    QString requestId;
    bool saving = false;
    QString refused;

    bool operator==(const OpenEdit&) const = default;
};

struct DraftsPart {
    QHash<QString, QString> messages;
    QHash<QString, StagedReply> replies;
    std::optional<OpenEdit> edit;
    SettingsDraft settings;

    bool operator==(const DraftsPart&) const = default;
};

enum class Browser : std::uint8_t {
    TorFirst,
    Tor,
    Default,
};

struct LinksPart {
    QString asked;
    QString opened;
    Browser browser = Browser::TorFirst;
    std::uint64_t opens = 0;

    bool operator==(const LinksPart&) const = default;
};

struct ClipboardPart {
    QString text;
    QString html;
    QImage image;
    std::uint64_t copies = 0;
    std::uint64_t clears = 0;

    bool operator==(const ClipboardPart&) const = default;
};

enum class WipeStep : std::uint8_t {
    None,       
    PinWanted,  
    PinOut,     
    Wanted,     
    Out,        
    Started,    
};

struct WipePart {
    WipeStep step = WipeStep::None;
    QString pinCheckId;  
    AskOut ask;          
    QString note;

    bool operator==(const WipePart&) const = default;
};

enum class ConsentStep : std::uint8_t {
    Closed,
    Open,       
    PinWanted,  
    PinOut,     
};

struct PanicConsentPart {
    ConsentStep step = ConsentStep::Closed;
    QString pinCheckId;  
    QString note;        
    std::uint64_t given = 0;

    bool operator==(const PanicConsentPart&) const = default;
};

struct Store {
    SessionPart session;
    LockPart lock;
    SettingsPart settings;
    ChatsPart chats;
    TimelinePart timeline;
    ContactsPart contacts;
    LinkedDevicesPart linkedDevices;
    InvitesPart invites;
    StatusPart status;
    FilesPart files;
    CallsPart calls;
    NotesPart coverNotes;
    DraftsPart drafts;
    LinksPart links;
    ClipboardPart clipboard;
    WipePart wipe;
    PanicConsentPart panicConsent;

    bool operator==(const Store&) const = default;
};

}  
