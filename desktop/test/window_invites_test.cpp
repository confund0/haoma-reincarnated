
#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QFileDialog>
#include <QImage>
#include <QKeySequence>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QTemporaryDir>
#include <QToolButton>

#include <algorithm>
#include <optional>

#include "src/core/invites.h"
#include "src/ui/messenger/add_contact_page.h"
#include "src/ui/messenger/contacts_tab.h"
#include "src/ui/messenger/messenger_page.h"
#include "src/ui/messenger/qr_overlay.h"
#include "src/ui/qr.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowInvitesTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void OneFormAtATime();
    void BannerWhileTheNickIsTheDefault();
    void InviteShowsTheWordsOnceReady();
    void CardRenameAndCancelThenRecent();
    void NameBeingTypedIsKeptOrDropped();
    void CardThatGoesSendsNoName();
    void AcceptWaitsThenShowsTheRefusal();
    void AcceptPairsAndEmptiesTheForm();
    void CopiesGoThroughTheCopyAction();
    void FreshMarkGreensTheIconAndTheRow();
    void QrCodeBesideTheReadyCard();
    void AcceptReadsAQrPicture();
    void AcceptReadsAQrFile();
    void QrClosesAtALock();
};

namespace {

namespace iv = em::invites;

template <typename T>
T* In(NotesWindow& r, const char* name) {
    return r.window.findChild<T*>(QLatin1StringView(name));
}

em::AddContactPage* Page(NotesWindow& r) { return r.window.findChild<em::AddContactPage*>(); }

QString Handle() { return QStringLiteral("h-0123456789abcdef"); }
QString SevenWords() { return QStringLiteral("acid bolt cleat dent fable gown junky"); }

const Sent* LastSent(const NotesWindow& r, std::string_view action) {
    for (auto it = r.sent.crbegin(); it != r.sent.crend(); ++it) {
        if (it->name == nr::Word(action)) {
            return &*it;
        }
    }
    return nullptr;
}

struct Exchange {
    std::string_view request;
    std::string_view answer;
};

void Answer(NotesWindow& r, const Exchange& exchange, const QJsonObject& payload) {
    const QList<QJsonObject> asked = HaomaFrames(r, exchange.request);
    const QJsonObject frame{{QStringLiteral("type"), nr::Word(exchange.answer)},
                            {QStringLiteral("id"), asked.isEmpty() ? QString() : asked.last().value(QStringLiteral("id")).toString()},
                            {QStringLiteral("payload"), payload}};
    r.core.dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
    QApplication::processEvents();
}

bool OpenAddContact(NotesWindow& r) {
    r.window.resize(kMessengerWidth, kMessengerHeight);
    FillStubs(r);
    if (!Activate(r)) {
        return false;
    }
    OpenMessenger(r);
    Welcome(r);
    In<QToolButton>(r, "messengerAddContactButton")->click();
    QApplication::processEvents();
    return Page(r) != nullptr;
}

void Invite(NotesWindow& r) {
    In<QPushButton>(r, "addContactInviteButton")->click();
    constexpr qint64 kHour = 3600;
    Answer(r, {.request = haoma::wire::kPairOnionInvite, .answer = haoma::wire::kPairOnionStarted},
           {{QStringLiteral("handle_id"), Handle()},
            {QStringLiteral("words"), QJsonArray::fromStringList(SevenWords().split(QLatin1Char(' ')))},
            {QStringLiteral("expires_at"), QDateTime::currentSecsSinceEpoch() + kHour}});
}

QList<QPushButton*> Forms(NotesWindow& r) {
    auto* page = r.window.findChild<em::AddContactPage*>();
    return page == nullptr ? QList<QPushButton*>{}
                           : page->findChildren<QPushButton*>(QStringLiteral("settingsSectionItem"));
}

void ShowForm(NotesWindow& r, int index) {
    QTest::mouseClick(Forms(r).at(index), Qt::LeftButton);
    QApplication::processEvents();
}

constexpr int kInviteForm = 0;
constexpr int kAcceptForm = 1;

em::InviteCard* Card(NotesWindow& r) { return r.window.findChild<em::InviteCard*>(); }

template <typename T>
T* InCard(NotesWindow& r, const char* name) {
    em::InviteCard* card = Card(r);
    return card == nullptr ? nullptr : card->findChild<T*>(QLatin1StringView(name));
}

}  

void WindowInvitesTest::OneFormAtATime() {
    NotesWindow r;
    QVERIFY(OpenAddContact(r));
    const QList<QPushButton*> forms = Forms(r);
    QCOMPARE(forms.size(), 2);
    QCOMPARE(forms.at(kInviteForm)->text(), QString::fromUtf8(iv::kInviteForm));
    QCOMPARE(forms.at(kAcceptForm)->text(), QString::fromUtf8(iv::kAcceptForm));
    QVERIFY(forms.at(kInviteForm)->isChecked());
    auto* invite = In<QWidget>(r, "addContactInvite");
    auto* accept = In<QWidget>(r, "addContactAcceptHalf");
    QVERIFY(invite->isVisible() && !accept->isVisible());
    QVERIFY(!In<QLabel>(r, "addContactBanner")->isVisible());
    ShowForm(r, kAcceptForm);
    QVERIFY(!invite->isVisible() && accept->isVisible());
    QCOMPARE(Page(r)->Shown(), em::AddContactPage::Form::Accept);
    ShowForm(r, kInviteForm);
    QVERIFY(invite->isVisible() && !accept->isVisible());
    QCOMPARE(In<QWidget>(r, "invitePicker")->findChildren<QRadioButton*>().size(), 2);
    QVERIFY(!In<QWidget>(r, "invitePicker")->findChildren<QRadioButton*>().last()->isEnabled());
}

void WindowInvitesTest::BannerWhileTheNickIsTheDefault() {
    NotesWindow r;
    QVERIFY(OpenAddContact(r));
    r.core.store.settings.selfNickIsDefault = true;
    r.window.FollowSelf();
    auto* banner = In<QLabel>(r, "addContactBanner");
    QVERIFY(banner->isVisible());
    QCOMPARE(banner->text(), iv::DefaultNickBanner(kStubOwnNick));
}

void WindowInvitesTest::InviteShowsTheWordsOnceReady() {
    NotesWindow r;
    QVERIFY(OpenAddContact(r));
    Invite(r);
    QVERIFY(Card(r) != nullptr);
    QCOMPARE(InCard<QLabel>(r, "invitePill")->text(), QStringLiteral("publishing"));
    QVERIFY(InCard<QLabel>(r, "invitePublishing")->isVisible());
    QVERIFY(!InCard<QLabel>(r, "inviteWords")->isVisible());
    QVERIFY(InCard<QLabel>(r, "inviteWords")->text().isEmpty());
    QVERIFY(!InCard<QToolButton>(r, "inviteCopy")->isVisible());
    PushHaoma(r, haoma::wire::kPairOnionProbe,
              {{QStringLiteral("handle_id"), Handle()},
               {QStringLiteral("ready"), true},
               {QStringLiteral("error"), QStringLiteral("probe-timeout")}});
    QApplication::processEvents();
    QCOMPARE(InCard<QLabel>(r, "invitePill")->text(), QStringLiteral("ready (slow)"));
    QCOMPARE(InCard<QLabel>(r, "invitePill")->property("pill").toString(), QStringLiteral("slow"));
    QVERIFY(InCard<QLabel>(r, "inviteWords")->isVisible());
    QVERIFY(InCard<QToolButton>(r, "inviteCopy")->isVisible());
    QCOMPARE(InCard<QToolButton>(r, "inviteCopy")->toolTip(), QString::fromUtf8(iv::kCopyWords));
    QCOMPARE(InCard<QLabel>(r, "inviteWords")->text(), SevenWords());
    QCOMPARE(InCard<QLabel>(r, "inviteNote")->text(), QString::fromUtf8(iv::kShareSlow));
    QVERIFY(InCard<QLabel>(r, "inviteHandle")->text().startsWith(QStringLiteral("Handle h-012345 · expires in ")));
    const Qt::TextInteractionFlags flags = InCard<QLabel>(r, "inviteWords")->textInteractionFlags();
    QVERIFY(!flags.testFlag(Qt::TextSelectableByMouse) && !flags.testFlag(Qt::TextSelectableByKeyboard));
    InCard<QToolButton>(r, "inviteCopy")->click();
    QCOMPARE(LastSent(r, em::person_actions::kCopy)->args, (QJsonObject{{QStringLiteral("text"), SevenWords()}}));
}

void WindowInvitesTest::CardRenameAndCancelThenRecent() {
    NotesWindow r;
    QVERIFY(OpenAddContact(r));
    Invite(r);
    auto* name = InCard<QLineEdit>(r, "inviteName");
    QVERIFY(name->isVisible());
    QVERIFY(name->text().isEmpty());
    QCOMPARE(name->placeholderText(), QString::fromUtf8(iv::kNameThisInvite));
    name->setFocus();
    QTest::keyClicks(name, QStringLiteral("Bob"));
    QTest::keyClick(name, Qt::Key_Return);
    QApplication::processEvents();
    QCOMPARE(LastSent(r, em::person_actions::kRenameInvite)->args,
             (QJsonObject{{QStringLiteral("handle_id"), Handle()}, {QStringLiteral("alias"), QStringLiteral("Bob")}}));
    QCOMPARE(r.core.store.invites.live.first().alias, QStringLiteral("Bob"));
    const qsizetype renames = std::ranges::count_if(
        r.sent, [](const Sent& s) { return s.name == nr::Word(em::person_actions::kRenameInvite); });
    QTest::keyClick(name, Qt::Key_Return);
    QApplication::processEvents();
    QCOMPARE(std::ranges::count_if(
                 r.sent, [](const Sent& s) { return s.name == nr::Word(em::person_actions::kRenameInvite); }),
             renames);
    InCard<QToolButton>(r, "inviteCancel")->click();
    QCOMPARE(HaomaFrames(r, haoma::wire::kPairOnionCancel).size(), 1);
    Answer(r, {.request = haoma::wire::kPairOnionCancel, .answer = haoma::wire::kPairOnionCancelled}, {});
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(Card(r) == nullptr);
    auto* row = r.window.findChild<em::EndedRow*>();
    QVERIFY(row != nullptr);
    QCOMPARE(row->findChild<QLabel*>(QStringLiteral("endedName"))->text(), QStringLiteral("Bob"));
    QCOMPARE(row->findChild<QLabel*>(QStringLiteral("endedDetail"))->text(), QStringLiteral("cancelled"));
    QCOMPARE(row->findChild<QLabel*>(QStringLiteral("endedAgo"))->text(), QStringLiteral("now"));
    row->findChild<QToolButton*>(QStringLiteral("endedRemove"))->click();
    QApplication::processEvents();
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(r.window.findChild<em::EndedRow*>() == nullptr);
}

void WindowInvitesTest::NameBeingTypedIsKeptOrDropped() {
    NotesWindow r;
    QVERIFY(OpenAddContact(r));
    Invite(r);
    const auto renames = [&r] {
        return std::ranges::count_if(
            r.sent, [](const Sent& s) { return s.name == nr::Word(em::person_actions::kRenameInvite); });
    };
    auto* name = InCard<QLineEdit>(r, "inviteName");
    name->setFocus();
    QTest::keyClicks(name, QStringLiteral("Bo"));
    PushHaoma(r, haoma::wire::kPairOnionProbe, {{QStringLiteral("handle_id"), Handle()}, {QStringLiteral("ready"), true}});
    QApplication::processEvents();
    QCOMPARE(name->text(), QStringLiteral("Bo"));
    QCOMPARE(renames(), 0);
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QApplication::processEvents();
    QCOMPARE(renames(), 0);
    QVERIFY(r.core.store.invites.live.first().alias.isEmpty());
}

void WindowInvitesTest::CardThatGoesSendsNoName() {
    NotesWindow r;
    QVERIFY(OpenAddContact(r));
    Invite(r);
    auto* name = InCard<QLineEdit>(r, "inviteName");
    name->setFocus();
    QTest::keyClicks(name, QStringLiteral("Bo"));
    PushHaoma(r, haoma::wire::kPairOnionFailed,
              {{QStringLiteral("handle_id"), Handle()}, {QStringLiteral("reason"), QStringLiteral("timeout")}});
    QApplication::processEvents();
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QApplication::processEvents();
    QVERIFY(Card(r) == nullptr);
    QVERIFY(LastSent(r, em::person_actions::kRenameInvite) == nullptr);
}

void WindowInvitesTest::AcceptWaitsThenShowsTheRefusal() {
    NotesWindow r;
    QVERIFY(OpenAddContact(r));
    ShowForm(r, kAcceptForm);
    auto* words = In<QLineEdit>(r, "joinWords");
    auto* accept = In<QPushButton>(r, "addContactAccept");
    QCOMPARE(words->placeholderText(), QString::fromUtf8(iv::kWordsPlaceholder));
    QVERIFY(accept->property("dim").toBool());
    QTest::keyClicks(words, SevenWords());
    QApplication::processEvents();
    QCOMPARE(r.core.store.invites.join.words, SevenWords());
    QVERIFY(!accept->property("dim").toBool());
    accept->click();
    QApplication::processEvents();
    QCOMPARE(HaomaFrames(r, haoma::wire::kPairOnionAccept).size(), 1);
    QCOMPARE(accept->text(), QString::fromUtf8(iv::kAccepting));
    QVERIFY(!accept->isEnabled());
    QVERIFY(!words->isEnabled());
    auto* wait = In<QLabel>(r, "joinWait");
    QVERIFY(wait->isVisible());
    QVERIFY(wait->text().startsWith(QStringLiteral("Waiting for Tor: ")));
    const QJsonObject refused{{QStringLiteral("code"), QStringLiteral("onion_accept_failed")}};
    Answer(r, {.request = haoma::wire::kPairOnionAccept, .answer = haoma::wire::kError}, refused);
    auto* error = In<QLabel>(r, "joinError");
    QVERIFY(error->isVisible());
    QCOMPARE(error->text(), QString::fromUtf8(iv::kJoinTorSlow));
    QVERIFY(error->property("torSlow").toBool());
    QVERIFY(!wait->isVisible());
    QVERIFY(words->isEnabled());
    QCOMPARE(words->text(), SevenWords());
    QTest::keyClick(words, Qt::Key_Backspace);
    QApplication::processEvents();
    QVERIFY(!error->isVisible());
    QTest::keyClicks(words, QStringLiteral("zzz"));
    accept->click();
    QApplication::processEvents();
    QCOMPARE(error->text(), QString::fromUtf8(iv::kJoinWordsWrong));
    QVERIFY(!error->property("torSlow").toBool());
    QCOMPARE(HaomaFrames(r, haoma::wire::kPairOnionAccept).size(), 1);
}

void WindowInvitesTest::AcceptPairsAndEmptiesTheForm() {
    NotesWindow r;
    QVERIFY(OpenAddContact(r));
    ShowForm(r, kAcceptForm);
    const QString peerId = r.core.store.contacts.rows.first().id;
    auto* words = In<QLineEdit>(r, "joinWords");
    QTest::keyClicks(words, SevenWords());
    QTest::keyClick(words, Qt::Key_Return);
    QApplication::processEvents();
    QCOMPARE(HaomaFrames(r, haoma::wire::kPairOnionAccept).size(), 1);
    Answer(r, {.request = haoma::wire::kPairOnionAccept, .answer = haoma::wire::kPairOnionAccepted},
           {{QStringLiteral("peer_id"), peerId}, {QStringLiteral("nick"), QStringLiteral("ally")}});
    QVERIFY(words->text().isEmpty());
    QVERIFY(words->isEnabled());
    QVERIFY(!In<QLabel>(r, "joinWait")->isVisible());
    QVERIFY(!In<QLabel>(r, "joinError")->isVisible());
    QCOMPARE(In<QPushButton>(r, "addContactAccept")->text(), QString::fromUtf8(iv::kAcceptAction));
    QVERIFY(In<QToolButton>(r, "messengerContactsButton")->property("fresh").toBool());
}

void WindowInvitesTest::CopiesGoThroughTheCopyAction() {
    NotesWindow r;
    QVERIFY(OpenAddContact(r));
    ShowForm(r, kAcceptForm);
    auto* words = In<QLineEdit>(r, "joinWords");
    QGuiApplication::clipboard()->setText(QStringLiteral("before"));
    words->setFocus();
    QTest::keyClicks(words, SevenWords());
    words->selectAll();
    QTest::keyClick(words, Qt::Key_C, Qt::ControlModifier);
    const Sent* copied = LastSent(r, em::person_actions::kCopy);
    QVERIFY(copied != nullptr);
    QCOMPARE(copied->args, (QJsonObject{{QStringLiteral("text"), SevenWords()}}));
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("before"));
    ShowForm(r, kInviteForm);
    Invite(r);
    auto* edit = InCard<QLineEdit>(r, "inviteName");
    edit->setFocus();
    QTest::keyClicks(edit, QStringLiteral("Bob"));
    edit->selectAll();
    QTest::keyClick(edit, Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(LastSent(r, em::person_actions::kCopy)->args, (QJsonObject{{QStringLiteral("text"), QStringLiteral("Bob")}}));
}

void WindowInvitesTest::FreshMarkGreensTheIconAndTheRow() {
    NotesWindow r;
    QVERIFY(OpenAddContact(r));
    const QString peerId = r.core.store.contacts.rows.first().id;
    auto* contactsButton = In<QToolButton>(r, "messengerContactsButton");
    QVERIFY(!contactsButton->property("fresh").toBool());
    PushHaoma(r, haoma::wire::kPairOnionCompleted,
              {{QStringLiteral("handle_id"), Handle()}, {QStringLiteral("peer_id"), QStringLiteral("peer-gone")}});
    QApplication::processEvents();
    QVERIFY(r.core.store.contacts.fresh.contains(QStringLiteral("peer-gone")));
    QVERIFY(!contactsButton->property("fresh").toBool());
    PushHaoma(r, haoma::wire::kPairOnionCompleted, {{QStringLiteral("handle_id"), Handle()},
                                                     {QStringLiteral("peer_id"), peerId},
                                                     {QStringLiteral("nick"), QStringLiteral("ally")}});
    QApplication::processEvents();
    QVERIFY(r.core.store.contacts.fresh.contains(peerId));
    QVERIFY(contactsButton->property("fresh").toBool());
    contactsButton->click();
    QApplication::processEvents();
    QVERIFY(!contactsButton->property("fresh").toBool());
    auto* contacts = r.window.findChild<em::ContactsTab*>();
    QVERIFY(contacts != nullptr);
    const auto* model = qobject_cast<const em::ContactListModel*>(
        r.window.findChild<QListView*>(QStringLiteral("contactsList"))->model());
    int row = -1;
    for (int i = 0; i < model->rowCount(); ++i) {
        if (model->At(i).id == peerId) {
            row = i;
        }
    }
    QVERIFY(row >= 0);
    QVERIFY(model->Fresh(row));
    QCOMPARE(em::ContactRowDelegate::NameRole(model->At(row), {.fresh = model->Fresh(row)}), em::theme::Role::FgFresh);
    contacts->OpenPage(peerId);
    QApplication::processEvents();
    QVERIFY(!r.core.store.contacts.fresh.contains(peerId));
    QVERIFY(!model->Fresh(row));
}

void WindowInvitesTest::QrCodeBesideTheReadyCard() {
    NotesWindow r;
    QVERIFY(OpenAddContact(r));
    Invite(r);
    QVERIFY(!InCard<QPushButton>(r, "inviteQr")->isVisible());
    PushHaoma(r, haoma::wire::kPairOnionProbe, {{QStringLiteral("handle_id"), Handle()}, {QStringLiteral("ready"), true}});
    QApplication::processEvents();
    auto* show = InCard<QPushButton>(r, "inviteQr");
    QVERIFY(show->isVisible());
    QCOMPARE(show->text(), QString::fromUtf8(iv::kShowQr));
    auto* overlay = In<em::QrOverlay>(r, "qrOverlay");
    QVERIFY(!overlay->isVisible());
    show->click();
    QApplication::processEvents();
    QVERIFY(overlay->isVisible());
    QVERIFY(overlay->windowFlags().testFlag(Qt::Popup));
    QCOMPARE(overlay->HandleId(), Handle());
    QCOMPARE(overlay->findChild<QLabel*>(QStringLiteral("qrOverlayWords"))->text(), SevenWords());
    const QPixmap code = overlay->findChild<QLabel*>(QStringLiteral("qrOverlayCode"))->pixmap();
    QCOMPARE(em::qr::Decode(code.toImage()), std::optional<QString>(SevenWords()));
    QCOMPARE(overlay->y(), Card(r)->mapToGlobal(QPoint(0, 0)).y());
    QTest::keyClick(overlay, Qt::Key_Escape);
    QApplication::processEvents();
    QVERIFY(!overlay->isVisible());
    QVERIFY(overlay->findChild<QLabel*>(QStringLiteral("qrOverlayWords"))->text().isEmpty());
    show->click();
    QApplication::processEvents();
    QVERIFY(overlay->isVisible());
    auto* hide = overlay->findChild<QPushButton*>(QStringLiteral("qrOverlayHide"));
    QCOMPARE(hide->text(), QString::fromUtf8(iv::kHideQr));
    hide->click();
    QApplication::processEvents();
    QVERIFY(!overlay->isVisible());
    show->click();
    QApplication::processEvents();
    QVERIFY(overlay->isVisible());
    InCard<QToolButton>(r, "inviteCancel")->click();
    Answer(r, {.request = haoma::wire::kPairOnionCancel, .answer = haoma::wire::kPairOnionCancelled}, {});
    QVERIFY(!overlay->isVisible());
    QVERIFY(overlay->HandleId().isEmpty());
}

void WindowInvitesTest::AcceptReadsAQrPicture() {
    NotesWindow r;
    QVERIFY(OpenAddContact(r));
    ShowForm(r, kAcceptForm);
    auto* words = In<QLineEdit>(r, "joinWords");
    auto* line = In<QLabel>(r, "joinQrError");
    auto* menu = In<QMenu>(r, "joinReadQrMenu");
    QCOMPARE(In<QToolButton>(r, "joinReadQr")->toolTip(), QString::fromUtf8(iv::kReadQr));
    QCOMPARE(menu->actions().size(), 2);
    constexpr int kScale = 6;
    const QImage code = em::qr::Encode(QStringLiteral("  ") + SevenWords() + QStringLiteral("\n"));
    QGuiApplication::clipboard()->setImage(code.scaled(code.size() * kScale));
    words->setFocus();
    QTest::keySequence(words, QKeySequence::Paste);
    QApplication::processEvents();
    QCOMPARE(words->text(), SevenWords());
    QCOMPARE(r.core.store.invites.join.words, SevenWords());
    QVERIFY(!In<QPushButton>(r, "addContactAccept")->property("dim").toBool());
    QVERIFY(!line->isVisible());
    constexpr int kSide = 120;
    QImage blank(kSide, kSide, QImage::Format_RGB32);
    blank.fill(Qt::white);
    QGuiApplication::clipboard()->setImage(blank);
    menu->actions().at(1)->trigger();
    QApplication::processEvents();
    QVERIFY(line->isVisible());
    QCOMPARE(line->text(), QString::fromUtf8(iv::kNoQrCode));
    QCOMPARE(words->text(), SevenWords());
    QTest::keyClick(words, Qt::Key_Backspace);
    QApplication::processEvents();
    QVERIFY(!line->isVisible());
    QGuiApplication::clipboard()->setText(QStringLiteral("y"));
    QTest::keySequence(words, QKeySequence::Paste);
    QApplication::processEvents();
    QCOMPARE(words->text(), SevenWords());
    QGuiApplication::clipboard()->setImage(QImage(em::qr::kMaxSide + 1, 1, QImage::Format_Grayscale8));
    menu->actions().at(1)->trigger();
    QApplication::processEvents();
    QCOMPARE(line->text(), QString::fromUtf8(iv::kQrTooBig));
    In<QPushButton>(r, "addContactAccept")->click();
    QApplication::processEvents();
    QVERIFY(!In<QToolButton>(r, "joinReadQr")->isEnabled());
    QVERIFY(!line->isVisible());
    QGuiApplication::clipboard()->setImage(code.scaled(code.size() * kScale));
    menu->actions().at(1)->trigger();
    QApplication::processEvents();
    QCOMPARE(words->text(), SevenWords());
    QVERIFY(!line->isVisible());
}

void WindowInvitesTest::AcceptReadsAQrFile() {
    NotesWindow r;
    QVERIFY(OpenAddContact(r));
    ShowForm(r, kAcceptForm);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    constexpr int kScale = 6;
    const QImage code = em::qr::Encode(SevenWords());
    const QString png = dir.filePath(QStringLiteral("code.png"));
    QVERIFY(code.scaled(code.size() * kScale).save(png, "PNG"));
    const QString ppm = dir.filePath(QStringLiteral("code.ppm"));
    QVERIFY(code.scaled(code.size() * kScale).save(ppm, "PPM"));
    In<QMenu>(r, "joinReadQrMenu")->actions().at(0)->trigger();
    QApplication::processEvents();
    auto* dialog = r.window.findChild<QFileDialog*>(QStringLiteral("joinQrDialog"));
    QVERIFY(dialog != nullptr);
    QVERIFY(dialog->isVisible());
    In<QMenu>(r, "joinReadQrMenu")->actions().at(0)->trigger();
    QCOMPARE(r.window.findChildren<QFileDialog*>(QStringLiteral("joinQrDialog")).size(), 1);
    emit dialog->fileSelected(ppm);
    QApplication::processEvents();
    QCOMPARE(In<QLabel>(r, "joinQrError")->text(), QString::fromUtf8(iv::kNoQrCode));
    QVERIFY(In<QLineEdit>(r, "joinWords")->text().isEmpty());
    emit dialog->fileSelected(png);
    QApplication::processEvents();
    QCOMPARE(In<QLineEdit>(r, "joinWords")->text(), SevenWords());
    QCOMPARE(r.core.store.invites.join.words, SevenWords());
}

void WindowInvitesTest::QrClosesAtALock() {
    NotesWindow r;
    QVERIFY(OpenAddContact(r));
    Invite(r);
    PushHaoma(r, haoma::wire::kPairOnionProbe, {{QStringLiteral("handle_id"), Handle()}, {QStringLiteral("ready"), true}});
    QApplication::processEvents();
    InCard<QPushButton>(r, "inviteQr")->click();
    QApplication::processEvents();
    QPointer<em::QrOverlay> overlay = In<em::QrOverlay>(r, "qrOverlay");
    QVERIFY(overlay->isVisible());
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    constexpr int kScale = 6;
    const QImage code = em::qr::Encode(SevenWords());
    const QString png = dir.filePath(QStringLiteral("code.png"));
    QVERIFY(code.scaled(code.size() * kScale).save(png, "PNG"));
    ShowForm(r, kAcceptForm);
    In<QMenu>(r, "joinReadQrMenu")->actions().at(0)->trigger();
    QApplication::processEvents();
    QPointer<QFileDialog> dialog = r.window.findChild<QFileDialog*>(QStringLiteral("joinQrDialog"));
    QVERIFY(dialog != nullptr);
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QVERIFY(!overlay || !overlay->isVisible());
    QVERIFY(!overlay || overlay->findChild<QLabel*>(QStringLiteral("qrOverlayWords"))->text().isEmpty());
    QVERIFY(dialog != nullptr);
    QVERIFY(!dialog->isVisible());
    emit dialog->fileSelected(png);
    QApplication::processEvents();
    QVERIFY(r.core.store.invites.join.words.isEmpty());
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(dialog == nullptr);
}

const Area kArea{&MakeArea<WindowInvitesTest>};

}  

#include "window_invites_test.moc"
