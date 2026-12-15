
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QTabBar>
#include <QToolButton>

#include "src/core/chat_details.h"
#include "src/ui/messenger/chat_details.h"
#include "src/ui/messenger/chat_header.h"
#include "src/ui/messenger/section_tabs.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowDetailsTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void NickClickOpensTheChatsDetails();
    void MenuItemOpensTheRowsChat();
    void PageShowsTheSavedValues();
    void SaveSendsTheDraftAndThePushClearsTheMark();
    void PushKeepsAnEditAndTakesTheRest();
    void UnknownRetentionShowsItsValueAndGoesBack();
    void NickTakesWhatHaomaTakes();
    void CloseWithChangesAsksFirst();
    void AnotherChatsDetailsAsksFirst();
    void ClearNeedsTheRisksBoxAndAConfirm();
    void DeleteSendsAndClosesTheTab();
    void ChatDeletedClosesTheTabWithNoQuestion();
    void LockDropsThePageAndItsQuestion();
    void GoMenuKeepsItsFiveKeys();
    void SavedDraftLeavesWithNoQuestion();
    void LeaveQuestionGoesWithTheChatOrALock();
    void ChatGoneDuringTheQuestionShowsNoBlankPage();
    void EditLikeAnAnsweredSaveStillAsks();
    void SavedNickFollowsLaterPushes();
    void ClearOfTheOpenChatSelectsNothing();
    void DetailsKeepTheChatsPeerShown();
    void ChangesStayAcrossSwitches();
};

namespace {

constexpr int kWaitMs = 2000;
QString Carol() { return QStringLiteral("c-carol"); }
QString Bob() { return QStringLiteral("c-bob"); }
constexpr char16_t kZhe = 0x0436;
constexpr int kZhesThatFit = 16;

em::ChatDetails* Details(NotesWindow& r) { return r.window.findChild<em::ChatDetails*>(); }
em::SectionTabs& Tabs(NotesWindow& r) { return *r.window.findChild<em::SectionTabs*>(); }

template <typename T>
T* In(NotesWindow& r, const char* name) {
    return r.window.findChild<T*>(QLatin1StringView(name));
}

const Sent* LastSent(const NotesWindow& r, std::string_view action) {
    for (auto it = r.sent.crbegin(); it != r.sent.crend(); ++it) {
        if (it->name == nr::Word(action)) {
            return &*it;
        }
    }
    return nullptr;
}

qsizetype SentCount(const NotesWindow& r, std::string_view action) {
    qsizetype count = 0;
    for (const Sent& sent : r.sent) {
        count += sent.name == nr::Word(action) ? 1 : 0;
    }
    return count;
}

bool DetailsShown(NotesWindow& r) { return Details(r) != nullptr && Tabs(r).currentWidget() == Details(r); }

bool Marked(NotesWindow& r) { return Tabs(r).Marked(Tabs(r).indexOf(Details(r))); }

bool OpenAliceDetails(NotesWindow& r) {
    if (!OpenAlice(r)) {
        return false;
    }
    Messenger(r)->OpenDetails(kStubChatId);
    QApplication::processEvents();
    return DetailsShown(r);
}

QMessageBox* Question(NotesWindow& r, const char* name) {
    for (QMessageBox* box : r.window.findChildren<QMessageBox*>(QLatin1StringView(name))) {
        if (box->isVisible()) {
            return box;
        }
    }
    return nullptr;
}

void PushSettings(NotesWindow& r, const QString& chatId, const em::chatdetails::Settings& now) {
    QJsonObject payload = em::chatdetails::SaveArgs(chatId, now);
    PushHaoma(r, haoma::wire::kChatSettings, payload);
}

void TypeNick(NotesWindow& r, const QString& text) {
    QLineEdit* nick = In<QLineEdit>(r, "detailsNick");
    nick->setFocus();
    for (const QChar c : text) {
        QTest::sendKeyEvent(QTest::Click, nick, Qt::Key_unknown, QString(c), Qt::NoModifier);
    }
}

void CloseDetailsTab(NotesWindow& r) { emit Tabs(r).tabCloseRequested(Tabs(r).indexOf(Details(r))); }

}  

void WindowDetailsTest::DetailsKeepTheChatsPeerShown() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const QString& shown = r.core.store.status.shownPeer;
    QVERIFY(QTest::qWaitFor([&] { return !shown.isEmpty(); }, kWaitMs));
    const QString peer = shown;
    Messenger(r)->OpenDetails(kStubChatId);
    QVERIFY(DetailsShown(r));
    QApplication::processEvents();
    QCOMPARE(shown, peer);
    r.window.findChild<QToolButton*>(QStringLiteral("messengerSettingsButton"))->click();
    QVERIFY(QTest::qWaitFor([&] { return shown.isEmpty(); }, kWaitMs));
}

void WindowDetailsTest::NickClickOpensTheChatsDetails() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    auto* header = r.window.findChild<em::ChatHeader*>();
    header->repaint();
    QTest::mouseClick(header, Qt::LeftButton, {}, QPoint(header->width() / 2, header->height() / 2));
    QVERIFY(Details(r) == nullptr);
    constexpr int kOnTheNick = 20;
    QTest::mouseClick(header, Qt::LeftButton, {}, QPoint(kOnTheNick, header->height() / 2));
    QVERIFY(DetailsShown(r));
    QCOMPARE(Details(r)->ChatId(), kStubChatId);
    QCOMPARE(In<QLabel>(r, "detailsTitle")->text(), kStubChatName);
    QCOMPARE(Tabs(r).indexOf(Details(r)), 1);
}

void WindowDetailsTest::MenuItemOpensTheRowsChat() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(RightClickRow(r, QStringLiteral("Carol")));
    QVERIFY(QTest::qWaitFor([] { return ShownMenu() != nullptr; }, kWaitMs));
    QAction* details = Item(ShownMenu(), QStringLiteral("Details…"));
    QVERIFY(details != nullptr);
    details->trigger();
    QVERIFY(DetailsShown(r));
    QCOMPARE(Details(r)->ChatId(), Carol());
    QVERIFY(In<QCheckBox>(r, "detailsMute")->isChecked());
}

void WindowDetailsTest::PageShowsTheSavedValues() {
    NotesWindow r;
    QVERIFY(OpenAliceDetails(r));
    QVERIFY(In<QLineEdit>(r, "detailsNick")->text().isEmpty());
    QCOMPARE(In<QLineEdit>(r, "detailsNick")->placeholderText(), QStringLiteral("Use global nick (BadAssBoy)"));
    QCOMPARE(In<QComboBox>(r, "detailsRetention")->currentText(), QStringLiteral("1h"));
    QVERIFY(In<QCheckBox>(r, "detailsReceipts")->isChecked());
    QVERIFY(!In<QCheckBox>(r, "detailsMute")->isChecked());
    QVERIFY(!In<QPushButton>(r, "detailsSave")->isEnabled());
    QVERIFY(!In<QPushButton>(r, "detailsReset")->isEnabled());
    QVERIFY(!In<QPushButton>(r, "detailsClear")->isEnabled());
    QVERIFY(!In<QPushButton>(r, "detailsDelete")->isEnabled());
    QVERIFY(!Marked(r));
}

void WindowDetailsTest::SaveSendsTheDraftAndThePushClearsTheMark() {
    NotesWindow r;
    QVERIFY(OpenAliceDetails(r));
    TypeNick(r, QStringLiteral(" me "));
    QVERIFY(Marked(r));
    QComboBox* retention = In<QComboBox>(r, "detailsRetention");
    retention->setFocus();
    QTest::keyClick(retention, Qt::Key_Up);
    QCOMPARE(retention->currentText(), QStringLiteral("10m"));
    In<QCheckBox>(r, "detailsReceipts")->click();
    In<QCheckBox>(r, "detailsMute")->click();
    In<QPushButton>(r, "detailsSave")->click();
    const Sent* sent = LastSent(r, em::person_actions::kSaveChatSettings);
    QVERIFY(sent != nullptr);
    constexpr qint64 kTenMinutes = 600;
    const em::chatdetails::Settings saved{kTenMinutes, true, true, QStringLiteral("me")};
    QCOMPARE(sent->args, em::chatdetails::SaveArgs(kStubChatId, saved));
    QVERIFY(DetailsShown(r));
    QVERIFY(Marked(r));
    PushSettings(r, kStubChatId, saved);
    QVERIFY(!Marked(r));
    QVERIFY(!In<QPushButton>(r, "detailsSave")->isEnabled());
    QTest::keyClick(In<QLineEdit>(r, "detailsNick"), Qt::Key_Return);
    QCOMPARE(SentCount(r, em::person_actions::kSaveChatSettings), 1);
}

void WindowDetailsTest::PushKeepsAnEditAndTakesTheRest() {
    NotesWindow r;
    QVERIFY(OpenAliceDetails(r));
    TypeNick(r, QStringLiteral("typed"));
    constexpr qint64 kADay = 86400;
    PushSettings(r, kStubChatId, {kADay, true, true, QStringLiteral("other")});
    QCOMPARE(In<QLineEdit>(r, "detailsNick")->text(), QStringLiteral("typed"));
    QCOMPARE(In<QComboBox>(r, "detailsRetention")->currentText(), QStringLiteral("1d"));
    QVERIFY(!In<QCheckBox>(r, "detailsReceipts")->isChecked());
    QVERIFY(In<QCheckBox>(r, "detailsMute")->isChecked());
    QVERIFY(Marked(r));
    QCOMPARE(Details(r)->ChangedFields(), QStringList({QLatin1StringView(em::chatdetails::kNickWord)}));
}

void WindowDetailsTest::UnknownRetentionShowsItsValueAndGoesBack() {
    NotesWindow r;
    QVERIFY(OpenAliceDetails(r));
    constexpr qint64 kNinetyMinutes = 5400;
    PushSettings(r, kStubChatId, {kNinetyMinutes, false, false, QString()});
    QComboBox* retention = In<QComboBox>(r, "detailsRetention");
    QCOMPARE(retention->currentIndex(), -1);
    QCOMPARE(retention->placeholderText(), QStringLiteral("1h 30m"));
    QCOMPARE(retention->count(), static_cast<int>(em::chatdetails::kLevels.size()));
    TypeNick(r, QStringLiteral("me"));
    In<QPushButton>(r, "detailsSave")->click();
    QCOMPARE(LastSent(r, em::person_actions::kSaveChatSettings)->args.value(QStringLiteral("retention_ttl")).toInteger(),
             kNinetyMinutes);
}

void WindowDetailsTest::NickTakesWhatHaomaTakes() {
    NotesWindow r;
    QVERIFY(OpenAliceDetails(r));
    QLineEdit* nick = In<QLineEdit>(r, "detailsNick");
    TypeNick(r, QString(kZhesThatFit + 1, QChar(kZhe)));
    QCOMPARE(nick->text(), QString(kZhesThatFit, QChar(kZhe)));
    nick->clear();
    constexpr char16_t kStartOfHeading = 0x01;
    constexpr char16_t kDelete = 0x7f;
    nick->insert(QStringLiteral("a") + QChar(kStartOfHeading) + QStringLiteral("b") + QChar(kDelete));
    QCOMPARE(nick->text(), QStringLiteral("ab"));
}

void WindowDetailsTest::CloseWithChangesAsksFirst() {
    NotesWindow r;
    QVERIFY(OpenAliceDetails(r));
    TypeNick(r, QStringLiteral("me"));
    CloseDetailsTab(r);
    QMessageBox* box = Question(r, "detailsLeave");
    QVERIFY(box != nullptr);
    QVERIFY(box->informativeText().contains(QLatin1StringView(em::chatdetails::kNickWord)));
    box->button(QMessageBox::Cancel)->click();
    QVERIFY(Details(r) != nullptr);
    CloseDetailsTab(r);
    Question(r, "detailsLeave")->button(QMessageBox::Discard)->click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(Details(r) == nullptr);
    QCOMPARE(SentCount(r, em::person_actions::kSaveChatSettings), 0);

    Messenger(r)->OpenDetails(kStubChatId);
    TypeNick(r, QStringLiteral("me"));
    CloseDetailsTab(r);
    Question(r, "detailsLeave")->button(QMessageBox::Save)->click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(Details(r) == nullptr);
    QCOMPARE(LastSent(r, em::person_actions::kSaveChatSettings)->args.value(QStringLiteral("nick_override")).toString(),
             QStringLiteral("me"));
    Messenger(r)->OpenDetails(kStubChatId);
    CloseDetailsTab(r);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(Details(r) == nullptr);
}

void WindowDetailsTest::AnotherChatsDetailsAsksFirst() {
    NotesWindow r;
    QVERIFY(OpenAliceDetails(r));
    TypeNick(r, QStringLiteral("me"));
    Messenger(r)->OpenDetails(Bob());
    QCOMPARE(Details(r)->ChatId(), kStubChatId);
    Question(r, "detailsLeave")->button(QMessageBox::Save)->click();
    QCOMPARE(LastSent(r, em::person_actions::kSaveChatSettings)->args.value(QStringLiteral("chat_id")).toString(),
             kStubChatId);
    QCOMPARE(Details(r)->ChatId(), Bob());
    QVERIFY(In<QLineEdit>(r, "detailsNick")->text().isEmpty());
    QVERIFY(!Marked(r));
}

void WindowDetailsTest::ClearNeedsTheRisksBoxAndAConfirm() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Messenger(r)->OpenDetails(Carol());
    QVERIFY(DetailsShown(r));
    QPushButton* clear = In<QPushButton>(r, "detailsClear");
    In<QCheckBox>(r, "detailsRisks")->click();
    QVERIFY(clear->isEnabled());
    clear->click();
    Question(r, "detailsConfirm")->button(QMessageBox::Cancel)->click();
    QCOMPARE(SentCount(r, em::person_actions::kClearChat), 0);
    clear->click();
    QMessageBox* box = Question(r, "detailsConfirm");
    QVERIFY(box != nullptr);
    QCOMPARE(box->text(), QStringLiteral("Clear chat?"));
    box->findChild<QPushButton*>(QStringLiteral("detailsConfirmYes"))->click();
    QCOMPARE(LastSent(r, em::person_actions::kClearChat)->args, QJsonObject({{QStringLiteral("chat_id"), Carol()}}));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(Details(r) == nullptr);
    QCOMPARE(Tabs(r).currentIndex(), 0);
    QCOMPARE(r.window.findChild<em::ChatHeader*>()->ChatId(), Carol());
}

void WindowDetailsTest::DeleteSendsAndClosesTheTab() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    In<QToolButton>(r, "messengerContactsButton")->click();
    Messenger(r)->OpenDetails(Bob());
    QCOMPARE(Tabs(r).indexOf(Details(r)), 1);
    In<QCheckBox>(r, "detailsRisks")->click();
    In<QPushButton>(r, "detailsDelete")->click();
    QMessageBox* box = Question(r, "detailsConfirm");
    QVERIFY(box != nullptr);
    QCOMPARE(box->text(), QStringLiteral("Delete chat?"));
    box->findChild<QPushButton*>(QStringLiteral("detailsConfirmYes"))->click();
    QCOMPARE(LastSent(r, em::person_actions::kDeleteChat)->args, QJsonObject({{QStringLiteral("chat_id"), Bob()}}));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(Details(r) == nullptr);
    QCOMPARE(Tabs(r).currentIndex(), 0);
}

void WindowDetailsTest::ChatDeletedClosesTheTabWithNoQuestion() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Messenger(r)->OpenDetails(Bob());
    TypeNick(r, QStringLiteral("me"));
    DeleteChat(r, Bob());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(Details(r) == nullptr);
    QVERIFY(r.window.findChild<QMessageBox*>() == nullptr);
    QCOMPARE(SentCount(r, em::person_actions::kSaveChatSettings), 0);
}

void WindowDetailsTest::LockDropsThePageAndItsQuestion() {
    NotesWindow r;
    QVERIFY(OpenAliceDetails(r));
    In<QCheckBox>(r, "detailsRisks")->click();
    In<QPushButton>(r, "detailsDelete")->click();
    QPointer<QMessageBox> box = Question(r, "detailsConfirm");
    QVERIFY(!box.isNull());
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(box.isNull());
    QCOMPARE(SentCount(r, em::person_actions::kDeleteChat), 0);
}

void WindowDetailsTest::GoMenuKeepsItsFiveKeys() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QMenu* go = nullptr;
    for (QMenu* menu : Messenger(r)->Menus()) {
        go = menu->title() == QStringLiteral("&Go") ? menu : go;
    }
    QVERIFY(go != nullptr);
    const QList<QAction*> items = go->actions();
    QCOMPARE(items.size(), 5);
    for (int i = 0; i < items.size(); ++i) {
        QCOMPARE(items.at(i)->shortcut(), QKeySequence(Qt::CTRL | (Qt::Key_1 + i)));
        QVERIFY(!items.at(i)->text().contains(QStringLiteral("Details")));
    }
}

void WindowDetailsTest::SavedDraftLeavesWithNoQuestion() {
    NotesWindow r;
    QVERIFY(OpenAliceDetails(r));
    TypeNick(r, QStringLiteral("me"));
    In<QPushButton>(r, "detailsSave")->click();
    QVERIFY(Marked(r));
    CloseDetailsTab(r);
    QVERIFY(Question(r, "detailsLeave") == nullptr);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(Details(r) == nullptr);
    QCOMPARE(SentCount(r, em::person_actions::kSaveChatSettings), 1);
    Messenger(r)->OpenDetails(kStubChatId);
    TypeNick(r, QStringLiteral("me"));
    In<QPushButton>(r, "detailsSave")->click();
    TypeNick(r, QStringLiteral("x"));
    CloseDetailsTab(r);
    QVERIFY(Question(r, "detailsLeave") != nullptr);
}

void WindowDetailsTest::LeaveQuestionGoesWithTheChatOrALock() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Messenger(r)->OpenDetails(Bob());
    TypeNick(r, QStringLiteral("me"));
    CloseDetailsTab(r);
    QPointer<QMessageBox> box = Question(r, "detailsLeave");
    QVERIFY(!box.isNull());
    DeleteChat(r, Bob());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(box.isNull());
    QVERIFY(Details(r) == nullptr);

    Messenger(r)->OpenDetails(kStubChatId);
    TypeNick(r, QStringLiteral("me"));
    CloseDetailsTab(r);
    box = Question(r, "detailsLeave");
    QVERIFY(!box.isNull());
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(box.isNull());
    QCOMPARE(SentCount(r, em::person_actions::kSaveChatSettings), 0);
}

void WindowDetailsTest::ChatGoneDuringTheQuestionShowsNoBlankPage() {
    NotesWindow r;
    QVERIFY(OpenAliceDetails(r));
    TypeNick(r, QStringLiteral("me"));
    Messenger(r)->OpenDetails(Bob());
    QMessageBox* box = Question(r, "detailsLeave");
    QVERIFY(box != nullptr);
    DeleteChat(r, Bob());
    box->button(QMessageBox::Save)->click();
    QCOMPARE(LastSent(r, em::person_actions::kSaveChatSettings)->args.value(QStringLiteral("chat_id")).toString(),
             kStubChatId);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(Details(r) == nullptr);
}

void WindowDetailsTest::EditLikeAnAnsweredSaveStillAsks() {
    NotesWindow r;
    QVERIFY(OpenAliceDetails(r));
    const em::chatdetails::Settings off = Details(r)->Draft();
    em::chatdetails::Settings on = off;
    on.notificationsMuted = true;
    In<QCheckBox>(r, "detailsMute")->click();
    In<QPushButton>(r, "detailsSave")->click();
    PushSettings(r, kStubChatId, on);
    PushSettings(r, kStubChatId, off);
    QVERIFY(!In<QCheckBox>(r, "detailsMute")->isChecked());
    In<QCheckBox>(r, "detailsMute")->click();
    QVERIFY(Marked(r));
    CloseDetailsTab(r);
    QVERIFY(Question(r, "detailsLeave") != nullptr);
}

void WindowDetailsTest::SavedNickFollowsLaterPushes() {
    NotesWindow r;
    QVERIFY(OpenAliceDetails(r));
    em::chatdetails::Settings saved = Details(r)->Draft();
    TypeNick(r, QStringLiteral("bob "));
    In<QPushButton>(r, "detailsSave")->click();
    QCOMPARE(In<QLineEdit>(r, "detailsNick")->text(), QStringLiteral("bob"));
    saved.nickOverride = QStringLiteral("bob");
    PushSettings(r, kStubChatId, saved);
    QVERIFY(!Marked(r));
    saved.nickOverride = QStringLiteral("al");
    PushSettings(r, kStubChatId, saved);
    QCOMPARE(In<QLineEdit>(r, "detailsNick")->text(), QStringLiteral("al"));
    QVERIFY(!Marked(r));
}

void WindowDetailsTest::ClearOfTheOpenChatSelectsNothing() {
    NotesWindow r;
    QVERIFY(OpenAliceDetails(r));
    const qsizetype selects = SentCount(r, em::person_actions::kSelectChat);
    In<QCheckBox>(r, "detailsRisks")->click();
    In<QPushButton>(r, "detailsClear")->click();
    Question(r, "detailsConfirm")->findChild<QPushButton*>(QStringLiteral("detailsConfirmYes"))->click();
    QCOMPARE(SentCount(r, em::person_actions::kSelectChat), selects);
    QCOMPARE(Tabs(r).currentIndex(), 0);
    QCOMPARE(r.window.findChild<em::ChatHeader*>()->ChatId(), kStubChatId);
}

void WindowDetailsTest::ChangesStayAcrossSwitches() {
    NotesWindow r;
    QVERIFY(OpenAliceDetails(r));
    TypeNick(r, QStringLiteral("typed"));
    QVERIFY(Marked(r));
    QTabBar& bar = *Tabs(r).tabBar();
    QTest::mouseClick(&bar, Qt::LeftButton, {}, bar.tabRect(0).center());
    In<QToolButton>(r, "messengerSettingsButton")->click();
    QApplication::processEvents();
    QVERIFY(!DetailsShown(r));
    QVERIFY(Question(r, "detailsLeave") == nullptr);
    QVERIFY(Marked(r));

    QTest::mouseClick(&bar, Qt::LeftButton, {}, bar.tabRect(Tabs(r).indexOf(Details(r))).center());
    QApplication::processEvents();
    QVERIFY(DetailsShown(r));
    QCOMPARE(In<QLineEdit>(r, "detailsNick")->text(), QStringLiteral("typed"));
    QVERIFY(Marked(r));
    QCOMPARE(SentCount(r, em::person_actions::kSaveChatSettings), 0);
}

const Area kArea{&MakeArea<WindowDetailsTest>};

}  

#include "window_details_test.moc"
