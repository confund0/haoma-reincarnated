
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QMenuBar>
#include <QPushButton>
#include <QStackedWidget>
#include <QToolButton>
#include <QWheelEvent>

#include "src/ui/passphrase_field.h"
#include "src/ui/passphrase_page.h"
#include "src/ui/theme/apply.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowPassphraseTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void PassphrasePageOpensOnAMatch();
    void PassphrasePageSaysItCreatesTheVault();
    void PassphraseGoesOutInUnlock();
    void PassphraseUnlockButtonSubmits();
    void PassphraseDefaultLinkSendsEmpty();
    void WrongPassphraseShowsTheError();
    void OtherRefusalsHaveTheirSentence();
    void RestorePendingShowsOnlyItsSentence();
    void EscapeLeavesThePassphrasePage();
    void PassphraseTimeoutLeavesThePage();
    void OldRefusalNotShownOnReopen();
    void RefusedPinCheckShowsNothingOnThePage();
    void PageSwitchClosesAnOpenMenu();
    void CoverMenusOnlyOnTheCover();
    void PassphraseZoomIsItsOwn();
    void PassphraseFieldAsTallAsUnlock();
};

namespace {

void Started(NotesWindow& r, const char* mode, bool vaultExists = true) {
    r.core.dispatcher.OnKeeperLine(QByteArray(R"({"event":"started","first_run":false,"vault_exists":)") +
                                   (vaultExists ? "true" : "false") + R"(,"mode":")" + mode + R"("})");
}

QLineEdit& Search(NotesWindow& r) { return *r.window.findChild<QLineEdit*>(QStringLiteral("coverSearch")); }
em::PassphrasePage& Page(NotesWindow& r) { return *r.window.findChild<em::PassphrasePage*>(); }
em::PassphraseField& Field(NotesWindow& r) { return *r.window.findChild<em::PassphraseField*>(); }
QLabel& Label(NotesWindow& r, const char* name) { return *r.window.findChild<QLabel*>(QLatin1StringView(name)); }
QPushButton& Button(NotesWindow& r, const char* name) {
    return *r.window.findChild<QPushButton*>(QLatin1StringView(name));
}
QTimer& Wait(NotesWindow& r) { return *Page(r).findChild<QTimer*>(QStringLiteral("passphraseWait")); }
QWidget* Shown(NotesWindow& r) { return r.window.findChild<QStackedWidget*>()->currentWidget(); }

QJsonObject LastKeeperLine(NotesWindow& r) {
    return r.core.outbox.keeper.isEmpty() ? QJsonObject() : QJsonDocument::fromJson(r.core.outbox.keeper.last()).object();
}
QString LastKeeperId(NotesWindow& r) { return LastKeeperLine(r).value(QStringLiteral("id")).toString(); }
void Keeper(NotesWindow& r, const QJsonObject& line) {
    r.core.dispatcher.OnKeeperLine(QJsonDocument(line).toJson(QJsonDocument::Compact));
}
void Refuse(NotesWindow& r, std::string_view code) {
    Keeper(r, {{QStringLiteral("id"), LastKeeperId(r)},
               {QStringLiteral("ok"), false},
               {QStringLiteral("code"), QString::fromUtf8(code.data(), static_cast<qsizetype>(code.size()))}});
}

QStringList ShownMenus(NotesWindow& r) {
    QStringList titles;
    for (const QAction* action : r.window.menuBar()->actions()) {
        if (action->isVisible() && action->menu() != nullptr) {
            titles.append(action->text());
        }
    }
    return titles;
}

void KeyToFocus(NotesWindow& r, Qt::Key key) {
    QWidget* focus = QApplication::focusWidget();
    QTest::keyClick(focus != nullptr ? focus : &r.window, key);
}

double PageZoom(NotesWindow& r) { return Field(r).font().pointSizeF() / em::theme::kBaseFontPt; }

bool Activate(NotesWindow& r) {
    r.window.activateWindow();
    return QTest::qWaitForWindowActive(&r.window);
}

void PinMatch(NotesWindow& r, const char* mode, bool vaultExists = true) {
    Started(r, mode, vaultExists);
    QTest::keyClick(&Search(r), Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
    QTest::keyClicks(&Search(r), QStringLiteral("1"));
    QTest::keyClick(&Search(r), Qt::Key_Return);
    const QString id = LastKeeperId(r);
    Keeper(r, {{QStringLiteral("id"), id}, {QStringLiteral("ok"), true}, {QStringLiteral("match"), true}});
}

void TypePassphrase(NotesWindow& r, const QString& passphrase) {
    QTest::keyClicks(&Field(r), passphrase);
    QTest::keyClick(&Field(r), Qt::Key_Return);
}

}  

void WindowPassphraseTest::PassphrasePageOpensOnAMatch() {
    NotesWindow r;
    QVERIFY(Activate(r));
    PinMatch(r, "hard-lock");
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::PassphraseWindow);
    QCOMPARE(Shown(r), &Page(r));
    QCOMPARE(QApplication::focusWidget(), &Field(r));
    QCOMPARE(ShownMenus(r), QStringList({QStringLiteral("&File"), QStringLiteral("&View")}));
    QVERIFY(Wait(r).isActive());
    QCOMPARE(std::chrono::milliseconds(Wait(r).interval()), em::PassphrasePage::kWait);
    QVERIFY(!Label(r, "passphraseCreatesVault").isVisible());
    QVERIFY(!Button(r, "passphraseUnlock").isEnabled());
}

void WindowPassphraseTest::PassphrasePageSaysItCreatesTheVault() {
    NotesWindow r;
    QVERIFY(Activate(r));
    PinMatch(r, "hard-lock", false);
    QVERIFY(Label(r, "passphraseCreatesVault").isVisible());
}

void WindowPassphraseTest::PassphraseGoesOutInUnlock() {
    NotesWindow r;
    QVERIFY(Activate(r));
    PinMatch(r, "hard-lock");
    TypePassphrase(r, QStringLiteral("pw 1"));
    const qsizetype submit = r.order.indexOf(nr::Word(em::person_actions::kSubmitPassphrase));
    QVERIFY(submit >= 0);
    QCOMPARE(r.order.indexOf(nr::Word(em::keeper::kUnlock)), submit + 1);
    QCOMPARE(LastKeeperLine(r).value(QStringLiteral("verb")).toString(), QStringLiteral("unlock"));
    QCOMPARE(LastKeeperLine(r).value(QStringLiteral("args")).toObject().value(QStringLiteral("passphrase")).toString(),
             QStringLiteral("pw 1"));
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Unlocking);
    QVERIFY(Field(r).IsEmpty());
    QVERIFY(!Field(r).isEnabled());
    QVERIFY(!Button(r, "passphraseUnlock").isEnabled());
    QVERIFY(!Button(r, "passphraseUseDefault").isEnabled());
    QVERIFY(Label(r, "passphraseBusy").isVisible());
    QVERIFY(!Wait(r).isActive());
}

void WindowPassphraseTest::PassphraseUnlockButtonSubmits() {
    NotesWindow r;
    QVERIFY(Activate(r));
    PinMatch(r, "hard-lock");
    QTest::keyClicks(&Field(r), QStringLiteral("ab"));
    QVERIFY(Button(r, "passphraseUnlock").isEnabled());
    QTest::mouseClick(&Button(r, "passphraseUnlock"), Qt::LeftButton);
    QCOMPARE(LastKeeperLine(r).value(QStringLiteral("args")).toObject().value(QStringLiteral("passphrase")).toString(),
             QStringLiteral("ab"));
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Unlocking);
}

void WindowPassphraseTest::PassphraseDefaultLinkSendsEmpty() {
    NotesWindow r;
    QVERIFY(Activate(r));
    PinMatch(r, "hard-lock");
    QTest::keyClicks(&Field(r), QStringLiteral("typed"));
    QTest::mouseClick(&Button(r, "passphraseUseDefault"), Qt::LeftButton);
    QVERIFY(Field(r).IsEmpty());
    QCOMPARE(LastKeeperLine(r).value(QStringLiteral("verb")).toString(), QStringLiteral("unlock"));
    QCOMPARE(LastKeeperLine(r).value(QStringLiteral("args")).toObject().value(QStringLiteral("passphrase")).toString(),
             QString());
    Refuse(r, em::keeper::kCodeWrongPassphrase);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::PassphraseWindow);
    QCOMPARE(Label(r, "passphraseError").text(), QStringLiteral("The default passphrase does not apply. Type yours."));
    QVERIFY(Field(r).IsEmpty());
}

void WindowPassphraseTest::WrongPassphraseShowsTheError() {
    NotesWindow r;
    QVERIFY(Activate(r));
    PinMatch(r, "hard-lock");
    TypePassphrase(r, QStringLiteral("no"));
    Refuse(r, em::keeper::kCodeWrongPassphrase);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::PassphraseWindow);
    QVERIFY(Label(r, "passphraseError").isVisible());
    QCOMPARE(Label(r, "passphraseError").text(), QStringLiteral("Wrong passphrase."));
    QVERIFY(Field(r).isEnabled());
    QVERIFY(!Label(r, "passphraseBusy").isVisible());
    QVERIFY(Wait(r).isActive());
    QCOMPARE(QApplication::focusWidget(), &Field(r));
    QTest::keyClicks(&Field(r), QStringLiteral("x"));
    QVERIFY(!Label(r, "passphraseError").isVisible());
    QTest::keyClick(&Field(r), Qt::Key_Return);
    Refuse(r, em::keeper::kCodeWrongPassphrase);
    TypePassphrase(r, QStringLiteral("y"));
    Refuse(r, em::keeper::kCodeWrongPassphrase);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Cover);
    QVERIFY(Shown(r) != &Page(r));
    QVERIFY(Field(r).IsEmpty());
    QVERIFY(!Wait(r).isActive());
}

void WindowPassphraseTest::OtherRefusalsHaveTheirSentence() {
    NotesWindow r;
    QVERIFY(Activate(r));
    PinMatch(r, "hard-lock");
    const QList<std::pair<std::string_view, QString>> cases = {
        {em::keeper::kCodeVaultLocked, QStringLiteral("Another copy of the app has the vault open. Close it and try again.")},
        {em::keeper::kCodeDaemonFailed, QStringLiteral("The messenger did not start. Try again.")},
        {em::keeper::kCodeVaultFailed, QStringLiteral("The vault could not be opened. Try again.")},
        {em::keeper::kCodeBadRequest, QStringLiteral("Not unlocked. Try again.")},
    };
    for (const auto& [code, sentence] : cases) {
        TypePassphrase(r, QStringLiteral("p"));
        Refuse(r, code);
        QCOMPARE(r.core.store.lock.screen, em::screens::Screen::PassphraseWindow);
        QCOMPARE(Label(r, "passphraseError").text(), sentence);
    }
    QCOMPARE(r.core.store.lock.passphraseStrikes, 0);
}

void WindowPassphraseTest::RestorePendingShowsOnlyItsSentence() {
    NotesWindow r;
    QVERIFY(Activate(r));
    PinMatch(r, "hard-lock");
    TypePassphrase(r, QStringLiteral("p"));
    Refuse(r, em::keeper::kCodeRestorePending);
    QVERIFY(Label(r, "passphraseRestorePending").isVisible());
    QVERIFY(!Field(r).isVisible());
    QVERIFY(!Button(r, "passphraseUnlock").isVisible());
    QVERIFY(!Button(r, "passphraseUseDefault").isVisible());
    QVERIFY(!Label(r, "passphraseError").isVisible());
    QCOMPARE(std::chrono::milliseconds(Wait(r).interval()), em::PassphrasePage::kRestoreRead);
    QVERIFY(Wait(r).isActive());
    QCOMPARE(QApplication::focusWidget(), &Page(r));
    KeyToFocus(r, Qt::Key_Escape);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Cover);
}

void WindowPassphraseTest::EscapeLeavesThePassphrasePage() {
    NotesWindow r;
    QVERIFY(Activate(r));
    PinMatch(r, "hard-lock");
    TypePassphrase(r, QStringLiteral("p"));
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Unlocking);
    QTest::keyClick(&Page(r), Qt::Key_Escape);
    QCOMPARE(r.Count(em::person_actions::kClosePassphrase), 0);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Unlocking);
    Refuse(r, em::keeper::kCodeWrongPassphrase);
    QTest::keyClicks(&Field(r), QStringLiteral("abc"));
    QCOMPARE(QApplication::focusWidget(), &Field(r));
    KeyToFocus(r, Qt::Key_Escape);
    QCOMPARE(r.Count(em::person_actions::kClosePassphrase), 1);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Cover);
    QVERIFY(Shown(r) != &Page(r));
    QVERIFY(Field(r).IsEmpty());
    QCOMPARE(r.core.store.lock.mode, QStringLiteral("hard-lock"));
}

void WindowPassphraseTest::PassphraseTimeoutLeavesThePage() {
    NotesWindow r;
    QVERIFY(Activate(r));
    PinMatch(r, "hard-lock");
    Wait(r).setInterval(1);
    QVERIFY(QTest::qWaitFor([&r] { return r.core.store.lock.screen == em::screens::Screen::Cover; }));
    QVERIFY(Shown(r) != &Page(r));
}

void WindowPassphraseTest::OldRefusalNotShownOnReopen() {
    NotesWindow r;
    QVERIFY(Activate(r));
    PinMatch(r, "hard-lock");
    for (int strike = 0; strike < em::screens::kMaxStrikes; ++strike) {
        TypePassphrase(r, QStringLiteral("p"));
        Refuse(r, em::keeper::kCodeWrongPassphrase);
    }
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Cover);
    QTest::keyClick(&Search(r), Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
    QTest::keyClicks(&Search(r), QStringLiteral("1"));
    QTest::keyClick(&Search(r), Qt::Key_Return);
    Keeper(r, {{QStringLiteral("id"), LastKeeperId(r)}, {QStringLiteral("ok"), true}, {QStringLiteral("match"), true}});
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::PassphraseWindow);
    QVERIFY(!Label(r, "passphraseError").isVisible());
    QVERIFY(Field(r).isEnabled());
    QCOMPARE(QApplication::focusWidget(), &Field(r));
    QTest::keyClicks(&Field(r), QStringLiteral("q"));
    QVERIFY(!Field(r).IsEmpty());
}

void WindowPassphraseTest::PageSwitchClosesAnOpenMenu() {
    NotesWindow r;
    QVERIFY(Activate(r));
    Started(r, "hard-lock");
    QMenu* file = r.window.menuBar()->actions().first()->menu();
    QVERIFY(file != nullptr);
    file->popup(r.window.mapToGlobal(QPoint(0, 0)));
    QVERIFY(QTest::qWaitForWindowExposed(file));
    em::Dispatcher& dispatcher = r.core.dispatcher;
    dispatcher.OnAction(em::Source::System, em::system_events::kArmKeys);
    dispatcher.OnAction(em::Source::Person, em::person_actions::kSubmitUnlockPin);
    nr::SendSecret(dispatcher, em::keeper::kCheckPin, u"1");
    Keeper(r, {{QStringLiteral("id"), LastKeeperId(r)}, {QStringLiteral("ok"), true}, {QStringLiteral("match"), true}});
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::PassphraseWindow);
    QVERIFY(!file->isVisible());
}

void WindowPassphraseTest::RefusedPinCheckShowsNothingOnThePage() {
    NotesWindow r;
    QVERIFY(Activate(r));
    Started(r, "hard-lock");
    for (const QString& pin : {QStringLiteral("1"), QStringLiteral("2")}) {
        QTest::keyClick(&Search(r), Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
        QTest::keyClicks(&Search(r), pin);
        QTest::keyClick(&Search(r), Qt::Key_Return);
    }
    QCOMPARE(r.core.store.lock.pinChecks, 2);
    const QString second = LastKeeperId(r);
    const QString first = QJsonDocument::fromJson(r.core.outbox.keeper.at(r.core.outbox.keeper.size() - 2))
                              .object()
                              .value(QStringLiteral("id"))
                              .toString();
    Keeper(r, {{QStringLiteral("id"), first}, {QStringLiteral("ok"), true}, {QStringLiteral("match"), true}});
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::PassphraseWindow);
    Keeper(r, {{QStringLiteral("id"), second},
               {QStringLiteral("ok"), false},
               {QStringLiteral("code"), QStringLiteral("locked")}});
    QCOMPARE(r.core.store.lock.refusedVerb, QStringLiteral("check_pin"));
    QVERIFY(!Label(r, "passphraseError").isVisible());
}

void WindowPassphraseTest::CoverMenusOnlyOnTheCover() {
    NotesWindow r;
    QVERIFY(Activate(r));
    r.core.Start(Base());
    const QStringList coverMenus = ShownMenus(r);
    QVERIFY(coverMenus.contains(QStringLiteral("&Edit")));
    QTest::keyClick(&Search(r), Qt::Key_N, Qt::ControlModifier);
    QCOMPARE(r.Count(em::person_actions::kNewNote), 1);
    PinMatch(r, "hard-lock");
    QVERIFY(r.window.NewNoteAction()->isEnabled());
    QTest::keyClick(&Field(r), Qt::Key_N, Qt::ControlModifier);
    QCOMPARE(r.Count(em::person_actions::kNewNote), 1);
    QVERIFY(Field(r).IsEmpty());
    QCOMPARE(r.window.menuBar()->actions().size(), 2);
    QVERIFY(!r.window.FormatBar()->isVisible());
    const QPoint inBar = r.window.menuBar()->rect().center();
    QContextMenuEvent menu(QContextMenuEvent::Mouse, inBar, r.window.menuBar()->mapToGlobal(inBar));
    QApplication::sendEvent(r.window.menuBar(), &menu);
    QVERIFY(QApplication::activePopupWidget() == nullptr);
    QVERIFY(!r.window.FormatBar()->isVisible());
    QTest::keyClick(&Field(r), Qt::Key_Escape);
    QCOMPARE(ShownMenus(r), coverMenus);
    QVERIFY(r.window.FormatBar()->isVisible());
}

void WindowPassphraseTest::PassphraseZoomIsItsOwn() {
    NotesWindow r;
    QVERIFY(Activate(r));
    PinMatch(r, "hard-lock");
    QCOMPARE(PageZoom(r), r.core.store.settings.zoom);
    QTest::keyClick(&Field(r), Qt::Key_Equal, Qt::ControlModifier);
    const double oneStep = em::CoverWindow::ZoomIn(1.0);
    QCOMPARE(PageZoom(r), oneStep);
    const QPoint at = Page(r).rect().center();
    constexpr int kNotch = 120;
    QWheelEvent wheel(at, Page(r).mapToGlobal(at), {}, {0, kNotch}, Qt::NoButton,
                      Qt::ControlModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&Page(r), &wheel);
    QCOMPARE(PageZoom(r), em::CoverWindow::ZoomIn(oneStep));
    QCOMPARE(r.Count(em::person_actions::kChangeZoom), 0);
    QCOMPARE(r.core.store.settings.zoom, 1.0);
    auto* show = r.window.findChild<QToolButton*>(QStringLiteral("passphraseShow"));
    QTest::mouseClick(show, Qt::LeftButton);
    QCOMPARE(show->toolTip(), QStringLiteral("Hide passphrase"));
    QTest::keyClick(&Field(r), Qt::Key_Escape);
    QCOMPARE(show->toolTip(), QStringLiteral("Show passphrase"));
    QTest::keyClick(&Search(r), Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
    QTest::keyClicks(&Search(r), QStringLiteral("1"));
    QTest::keyClick(&Search(r), Qt::Key_Return);
    Keeper(r, {{QStringLiteral("id"), LastKeeperId(r)}, {QStringLiteral("ok"), true}, {QStringLiteral("match"), true}});
    QCOMPARE(PageZoom(r), 1.0);
}

void WindowPassphraseTest::PassphraseFieldAsTallAsUnlock() {
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    em::Dispatcher& dispatcher = app.dispatcher();
    dispatcher.OnKeeperLine(R"({"event":"started","first_run":false,"vault_exists":true,"mode":"hard-lock"})");
    dispatcher.OnAction(em::Source::System, em::system_events::kArmKeys);
    dispatcher.OnAction(em::Source::Person, em::person_actions::kSubmitUnlockPin);
    nr::SendSecret(dispatcher, em::keeper::kCheckPin, u"0000");
    dispatcher.OnKeeperLine(R"({"id":"k-1","ok":true,"match":true})");
    QCOMPARE(app.state().lock.screen, em::screens::Screen::PassphraseWindow);
    auto* page = app.window().findChild<em::PassphrasePage*>();
    auto* field = app.window().findChild<em::PassphraseField*>();
    auto* unlock = app.window().findChild<QPushButton*>(QStringLiteral("passphraseUnlock"));
    QVERIFY(page != nullptr && field != nullptr && unlock != nullptr);
    for (int step = 0; step < 2; ++step) {
        page->layout()->activate();
        QCOMPARE(field->height(), unlock->height());
        QTest::keyClick(field, Qt::Key_Equal, Qt::ControlModifier);
    }
    QVERIFY(app.StopNotes());
}

namespace {
const Area kArea{&MakeArea<WindowPassphraseTest>};
}  

}  

#include "window_passphrase_test.moc"
