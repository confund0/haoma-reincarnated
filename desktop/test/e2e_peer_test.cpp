
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QToolButton>

#include <algorithm>
#include <cstdint>

#include "src/core/contacts.h"
#include "src/core/devicelink.h"
#include "src/ui/messenger/attach_dialog.h"
#include "src/ui/messenger/chat_details.h"
#include "src/ui/messenger/chat_header.h"
#include "src/ui/messenger/chat_view.h"
#include "src/ui/messenger/contact_page.h"
#include "src/ui/messenger/contacts_tab.h"
#include "src/ui/messenger/emoji_picker.h"
#include "src/ui/messenger/linked_device_part.h"
#include "src/ui/messenger/paste_dir.h"
#include "src/ui/messenger/search_bar.h"
#include "src/ui/messenger/timeline_list.h"
#include "test/e2e_rig.h"

namespace e2e_rig {
namespace {

desktop::ChatEntry RowOf(const App& app, const QString& chatId) {
    for (const desktop::ChatEntry& chat : app.state().chats.rows) {
        if (chat.chatId == chatId) {
            return chat;
        }
    }
    return {};
}

QAction* ChatMenuItem(const QString& text) {
    QMenu* shown = nullptr;
    (void)QTest::qWaitFor(
        [&shown] {
            for (QWidget* widget : QApplication::topLevelWidgets()) {
                auto* menu = qobject_cast<QMenu*>(widget);
                if (menu != nullptr && menu->objectName() == QLatin1StringView("messengerChatMenu") &&
                    menu->isVisible()) {
                    shown = menu;
                }
            }
            return shown != nullptr;
        },
        kHaomaWaitMs);
    if (shown == nullptr) {
        return nullptr;
    }
    for (QAction* action : shown->actions()) {
        if (action->text() == text) {
            return action;
        }
    }
    return nullptr;
}

QAction* BubbleMenuItem(QListView* list, const QString& msgId, QLatin1StringView item) {
    constexpr int kInBubble = 8;
    const auto* rows = qobject_cast<const desktop::TimelineModel*>(list->model());
    const auto* bubbles = qobject_cast<const desktop::BubbleDelegate*>(list->itemDelegate());
    if (rows == nullptr || bubbles == nullptr) {
        return nullptr;
    }
    int row = -1;
    for (int i = 0; i < rows->rowCount(); ++i) {
        if (rows->At(i).msgId == msgId) {
            row = i;
        }
    }
    if (row < 0) {
        return nullptr;
    }
    const QModelIndex index = rows->index(row, 0);
    list->scrollTo(index, QAbstractItemView::PositionAtCenter);
    QApplication::processEvents();
    const QPoint at = bubbles->BubblePlace(list->font(), row).translated(list->visualRect(index).topLeft()).topLeft() +
                      QPoint(kInBubble, kInBubble);
    QContextMenuEvent rightClick(QContextMenuEvent::Mouse, at, list->viewport()->mapToGlobal(at));
    QApplication::sendEvent(list->viewport(), &rightClick);
    QAction* found = nullptr;
    (void)QTest::qWaitFor(
        [&found, item] {
            for (QWidget* widget : QApplication::topLevelWidgets()) {
                auto* menu = qobject_cast<QMenu*>(widget);
                if (menu != nullptr && menu->objectName() == QLatin1StringView("messengerBubbleMenu") &&
                    menu->isVisible()) {
                    found = menu->findChild<QAction*>(item);
                }
            }
            return found != nullptr;
        },
        kHaomaWaitMs);
    return found;
}

void Pick(QWidget& window, QAction* item) {
    auto* menu = qobject_cast<QMenu*>(item->parent());
    QVERIFY(menu != nullptr);
    QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, menu->actionGeometry(item).center());
    QVERIFY(QTest::qWaitFor([menu] { return !menu->isVisible(); }, kHaomaWaitMs));
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
}

#if defined(Q_OS_LINUX)
qint64 HaomaStartTicks() {
    constexpr qsizetype kStartTimeAt = 19;  
    const pid_t keeper = KeeperPid();
    if (keeper == 0) {
        return 0;
    }
    const QString parent = QString::number(keeper);
    const QStringList pids = QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& pid : pids) {
        QFile stat(QStringLiteral("/proc/%1/stat").arg(pid));
        if (!stat.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QString line = QString::fromUtf8(stat.readAll());
        const qsizetype open = line.indexOf(QLatin1Char('('));
        const qsizetype close = line.lastIndexOf(QLatin1Char(')'));
        if (open < 0 || close < open) {
            continue;
        }
        const QStringList rest = line.mid(close + 2).split(QLatin1Char(' '));
        if (line.mid(open + 1, close - open - 1) == QLatin1StringView("haoma") && rest.size() > kStartTimeAt &&
            rest.at(0) != QLatin1StringView("Z") && rest.at(1) == parent) {
            return rest.at(kStartTimeAt).toLongLong();
        }
    }
    return 0;
}
#endif

}  

void E2eTest::Pair() {
#if defined(Q_OS_LINUX)
    QString why;
    if (!peerOpen_) {
        QVERIFY2(peer_.Open(why), qPrintable(why));
        peerOpen_ = true;
    }
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }

    auto* addContact = app.window().findChild<QToolButton*>(QStringLiteral("messengerAddContactButton"));
    QVERIFY(addContact != nullptr);
    addContact->click();
    auto* invite = app.window().findChild<QPushButton*>(QStringLiteral("addContactInviteButton"));
    QVERIFY2(invite != nullptr, "no Add contact tab");
    invite->click();
    const auto ready = [&app] {
        const QList<desktop::LiveInvite>& live = app.state().invites.live;
        return !live.isEmpty() && live.first().ready;
    };
    const auto failed = [&app] { return !app.state().invites.ended.isEmpty(); };
    QVERIFY2(QTest::qWaitFor([&] { return ready() || failed() || app.state().session.keeperGone; }, kPairWaitMs),
             qPrintable(QStringLiteral("the invite's words: ") + Seen(app)));
    QVERIFY2(ready(), qPrintable(failed() ? QStringLiteral("the invite failed: ") + app.state().invites.ended.first().reason
                                          : QStringLiteral("the keeper went before the invite was ready")));
    const QString inviteWords = app.state().invites.live.first().words.join(QLatin1Char(' '));
    auto* shownWords = app.window().findChild<QLabel*>(QStringLiteral("inviteWords"));
    QVERIFY(shownWords != nullptr);
    QVERIFY2(QTest::qWaitFor([shownWords, &inviteWords] { return shownWords->text() == inviteWords; }, kHaomaWaitMs),
             "the card does not show the words");
    const QString joined =
        peer_.Ask(QStringLiteral("join ") + inviteWords, kPairWaitMs, why).value_or(QString());
    QVERIFY2(joined.startsWith(QLatin1StringView("joined ")), qPrintable(why + QStringLiteral(" ") + joined));
    QVERIFY(!joined.mid(7).isEmpty());
    const auto paired = [&app] {
        const QList<desktop::EndedInvite>& ended = app.state().invites.ended;
        return !ended.isEmpty() && ended.first().outcome == desktop::InviteOutcome::Paired;
    };
    QVERIFY2(QTest::qWaitFor([&] { return paired() || app.state().session.keeperGone; }, kPairWaitMs),
             qPrintable(QStringLiteral("the invite's completion: ") + Seen(app)));
    QVERIFY2(paired(), "the keeper went before the invite completed");
    const QString peerId = app.state().invites.ended.first().peerId;
    QVERIFY(!peerId.isEmpty());
    QVERIFY(app.state().contacts.fresh.contains(peerId));
    pairedPeer_ = peerId;

    const QString chatId = OpenChatOf(app, peerId);
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY2(!app.state().timeline.paging.value(chatId).hasMore, "the new chat's newest page says older rows are left");

    const QString sent = peer_.Ask(QStringLiteral("send 1"), kSendWaitMs, why).value_or(QString());
    QVERIFY2(sent.startsWith(QLatin1StringView("sent ")), qPrintable(why));
    const QString msgId = sent.mid(5);
    QVERIFY(!msgId.isEmpty());
    const auto hasRow = [&app, &chatId, &msgId] {
        const QList<desktop::TimelineRow> rows = app.state().timeline.chats.value(chatId).rows;
        return std::ranges::any_of(rows, [&msgId](const desktop::TimelineRow& r) {
            return r.msgId == msgId && r.direction == QLatin1StringView("in");
        });
    };
    QVERIFY2(QTest::qWaitFor([&] { return hasRow() || app.state().session.keeperGone; }, kInboundWaitMs),
             qPrintable(QStringLiteral("the peer's text in the open chat: ") + Seen(app)));
    auto* timeline = app.window().findChild<QListView*>(QStringLiteral("messengerTimeline"));
    QVERIFY(timeline != nullptr);
    const auto* rows = qobject_cast<const desktop::TimelineModel*>(timeline->model());
    QVERIFY(rows != nullptr);
    QCOMPARE(rows->ChatId(), chatId);
    bool shown = false;
    for (int i = 0; i < rows->rowCount(); ++i) {
        shown = shown || rows->At(i).msgId == msgId;
    }
    QVERIFY2(shown, "the timeline view has no row for the peer's text");
    pairMsgId_ = msgId;

    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::ReadReceipt() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairedPeer_.isEmpty() && !pairMsgId_.isEmpty(), "Pair runs first in the same run: no paired peer");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }

    QWidget& window = app.window();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QVERIFY(QTest::qWaitFor([&] { return app.state().lock.windowActive; }, kHaomaWaitMs));
    const QString chatId = OpenChatOf(app, pairedPeer_);
    if (QTest::currentTestFailed()) {
        return;
    }
    const auto unread = [&app, &chatId] {
        for (const desktop::ChatEntry& chat : app.state().chats.rows) {
            if (chat.chatId == chatId) {
                return chat.unreadCount;
            }
        }
        return qint64{-1};
    };
    const auto told = [&app] { return app.state().session.gateSent.focus.value_or(desktop::ClientFocus{}); };
    QVERIFY2(QTest::qWaitFor([&] { return told() == desktop::ClientFocus{chatId, 0} && unread() == 0; }, kHaomaWaitMs),
             qPrintable(QStringLiteral("the gate holds at the open: ") + Seen(app)));
    QString why;
    const QString pairRead = peer_.Ask(QStringLiteral("read ") + pairMsgId_, kReadWaitMs, why).value_or(QString());
    QVERIFY2(pairRead == QStringLiteral("read ") + pairMsgId_, qPrintable(why + QStringLiteral(" ") + pairRead));

    QWidget other;
    other.show();
    other.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&other));
    QVERIFY2(QTest::qWaitFor([&] { return !app.state().lock.windowActive && told() == desktop::ClientFocus{}; },
                             kHaomaWaitMs),
             "the inactive window tells haoma no chat is in view");

    const QString sent = peer_.Ask(QStringLiteral("send 2"), kSendWaitMs, why).value_or(QString());
    QVERIFY2(sent.startsWith(QLatin1StringView("sent ")), qPrintable(why));
    const QString msgId = sent.mid(5);
    const auto hasRow = [&app, &chatId, &msgId] {
        const QList<desktop::TimelineRow> rows = app.state().timeline.chats.value(chatId).rows;
        return std::ranges::any_of(rows, [&msgId](const desktop::TimelineRow& r) { return r.msgId == msgId; });
    };
    QVERIFY2(QTest::qWaitFor([&] { return hasRow() || app.state().session.keeperGone; }, kInboundWaitMs),
             qPrintable(QStringLiteral("the peer's text in the open chat: ") + Seen(app)));
    QVERIFY2(QTest::qWaitFor([&] { return unread() == 1; }, kHaomaWaitMs),
             qPrintable(QStringLiteral("the new text is unread: ") + Seen(app)));
    QTest::qWait(kUnreadHoldMs);
    QVERIFY2(unread() == 1, "the text was read while the window was inactive");

    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QVERIFY2(QTest::qWaitFor([&] { return unread() == 0; }, kHaomaWaitMs),
             qPrintable(QStringLiteral("the active window reads the text: ") + Seen(app)));
    const QString read = peer_.Ask(QStringLiteral("read ") + msgId, kReadWaitMs, why).value_or(QString());
    QVERIFY2(read == QStringLiteral("read ") + msgId, qPrintable(why + QStringLiteral(" ") + read));

    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::Mute() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairedPeer_.isEmpty(), "Pair runs first in the same run: no paired peer");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    QString chatId;
    {
        App app(Qapp(), paths_, *keeper);
        EndOnReturn end(app);
        PinOpensPassphraseWindow(app);
        if (QTest::currentTestFailed()) {
            return;
        }
        ToMessenger(app);
        if (QTest::currentTestFailed()) {
            return;
        }
        Welcomed(app);
        if (QTest::currentTestFailed()) {
            return;
        }
        chatId = OpenChatOf(app, pairedPeer_);
        if (QTest::currentTestFailed()) {
            return;
        }
        const desktop::ChatEntry before = RowOf(app, chatId);
        QVERIFY2(!before.notificationsMuted, "the paired chat starts muted");
        auto* header = app.window().findChild<desktop::ChatHeader*>();
        QVERIFY(header != nullptr && header->isVisible());
        const QPoint middle = header->rect().center();
        QContextMenuEvent rightClick(QContextMenuEvent::Mouse, middle, header->mapToGlobal(middle));
        QApplication::sendEvent(header, &rightClick);
        QAction* mute = ChatMenuItem(QStringLiteral("Mute"));
        QVERIFY2(mute != nullptr, "the header's menu has no Mute");
        Pick(app.window(), mute);
        if (QTest::currentTestFailed()) {
            return;
        }
        QVERIFY2(QTest::qWaitFor([&] { return RowOf(app, chatId).notificationsMuted || app.state().session.keeperGone; },
                                 kHaomaWaitMs),
                 qPrintable(QStringLiteral("haoma's chat.settings-changed with the mute: ") + Seen(app)));
        const desktop::ChatEntry after = RowOf(app, chatId);
        QVERIFY2(after.notificationsMuted, qPrintable(QStringLiteral("the chat is not muted: ") + Seen(app)));
        QCOMPARE(after.retentionTtl, before.retentionTtl);
        QCOMPARE(after.disableReadReceipts, before.disableReadReceipts);
        QCOMPARE(after.nickOverride, before.nickOverride);
        QuitAndWait(app);
        if (QTest::currentTestFailed()) {
            return;
        }
        EndsCleanly(app, end);
        if (QTest::currentTestFailed()) {
            return;
        }
    }

    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY2(QTest::qWaitFor([&] { return RowOf(app, chatId).notificationsMuted || app.state().session.keeperGone; },
                             kHaomaWaitMs),
             qPrintable(QStringLiteral("the new launch lists the chat muted: ") + Seen(app)));
    QVERIFY2(RowOf(app, chatId).notificationsMuted, qPrintable(QStringLiteral("not listed muted: ") + Seen(app)));
    auto* list = app.window().findChild<QListView*>(QStringLiteral("messengerChats"));
    QVERIFY(list != nullptr);
    const auto* chats = qobject_cast<const desktop::ChatListModel*>(list->model());
    QVERIFY(chats != nullptr);
    QModelIndex index;
    for (int row = 0; row < chats->rowCount(); ++row) {
        if (chats->At(row).chatId == chatId) {
            index = chats->index(row);
        }
    }
    QVERIFY2(index.isValid(), "the chat list view has no row for the muted chat");
    const QPoint at = list->visualRect(index).center();
    QContextMenuEvent click(QContextMenuEvent::Mouse, at, list->viewport()->mapToGlobal(at));
    QApplication::sendEvent(list->viewport(), &click);
    QAction* unmute = ChatMenuItem(QStringLiteral("Unmute"));
    QVERIFY2(unmute != nullptr, "the row's menu has no Unmute");
    Pick(app.window(), unmute);
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY2(QTest::qWaitFor([&] { return !RowOf(app, chatId).notificationsMuted || app.state().session.keeperGone; },
                             kHaomaWaitMs),
             qPrintable(QStringLiteral("haoma's chat.settings-changed with the unmute: ") + Seen(app)));
    QVERIFY2(!RowOf(app, chatId).notificationsMuted, qPrintable(QStringLiteral("still muted: ") + Seen(app)));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::Search() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairMsgId_.isEmpty(), "Pair runs first in the same run: no text of the peer");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    const QString chatId = OpenChatOf(app, pairedPeer_);
    if (QTest::currentTestFailed()) {
        return;
    }
    QTest::keyClick(&app.window(), Qt::Key_F, Qt::ControlModifier);
    auto* bar = app.window().findChild<desktop::SearchBar*>();
    auto* field = app.window().findChild<QLineEdit*>(QStringLiteral("messengerSearchField"));
    auto* view = app.window().findChild<desktop::ChatView*>();
    QVERIFY(bar != nullptr && field != nullptr && view != nullptr);
    QVERIFY2(!bar->isHidden(), "Ctrl+F showed no search bar");
    field->setText(QStringLiteral("peer text 1"));
    QTest::keyClick(field, Qt::Key_Return);
    const QString key = desktop::TimelineModel::MsgKey(pairMsgId_);
    QVERIFY2(QTest::qWaitFor([&] { return view->PulseKey() == key || app.state().session.keeperGone; },
                             kHaomaWaitMs),
             qPrintable(QStringLiteral("haoma's chat_searched and the landing on Pair's row: ") + Seen(app)));
    QVERIFY(app.state().timeline.search.has_value());
    const desktop::ChatSearch search = app.state().timeline.search.value_or(desktop::ChatSearch{});
    QCOMPARE(search.chatId, chatId);
    QCOMPARE(search.matches.size(), 1);
    QCOMPARE(search.matches.at(0).msgId, pairMsgId_);
    QCOMPARE(bar->CounterText(), QStringLiteral("1/1"));
    QTest::keyClick(field, Qt::Key_Escape);
    QVERIFY(bar->isHidden());
    QVERIFY(!app.state().timeline.search.has_value());
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::Send() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairedPeer_.isEmpty(), "Pair runs first in the same run: no paired peer");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    const QString chatId = OpenChatOf(app, pairedPeer_);
    if (QTest::currentTestFailed()) {
        return;
    }
    const auto outRows = [&app, &chatId] {
        QStringList ids;
        for (const desktop::TimelineRow& row : app.state().timeline.chats.value(chatId).rows) {
            if (row.direction == QLatin1StringView("out") && !row.msgId.isEmpty()) {
                ids.append(row.msgId);
            }
        }
        return ids;
    };
    const QStringList before = outRows();
    auto* text = app.window().findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"));
    QVERIFY(text != nullptr);
    text->setFocus();
    QTest::keyClicks(text, QStringLiteral("notes text 1"));
    QTest::keyClick(text, Qt::Key_Return);
    QVERIFY(text->toPlainText().isEmpty());
    const auto pending = [&app, &chatId] { return app.state().timeline.chats.value(chatId).pending; };
    QCOMPARE(pending().size(), 1);
    QString msgId;
    const auto rowCame = [&] {
        for (const QString& id : outRows()) {
            if (!before.contains(id)) {
                msgId = id;
            }
        }
        const bool failed = !pending().isEmpty() && !pending().at(0).failReason.isEmpty();
        return (!msgId.isEmpty() && pending().isEmpty()) || failed || app.state().session.keeperGone;
    };
    QVERIFY2(QTest::qWaitFor(rowCame, kSendWaitMs),
             qPrintable(QStringLiteral("haoma's row of the sent text: ") + Seen(app)));
    QVERIFY2(!msgId.isEmpty() && pending().isEmpty(),
             qPrintable(QStringLiteral("the send failed: ") +
                        (pending().isEmpty() ? QString() : pending().at(0).failReason)));

    QString why;
    const QString got = peer_.Ask(QStringLiteral("got ") + msgId, kInboundWaitMs, why).value_or(QString());
    QVERIFY2(got == QStringLiteral("got ") + msgId, qPrintable(why + QStringLiteral(" ") + got));
    const auto stateOf = [&app, &chatId, &msgId] {
        for (const desktop::TimelineRow& row : app.state().timeline.chats.value(chatId).rows) {
            if (row.msgId == msgId) {
                return row.deliveryState;
            }
        }
        return QString();
    };
    QVERIFY2(QTest::qWaitFor([&] { return stateOf() == QLatin1StringView("read") || app.state().session.keeperGone; },
                             kReadWaitMs),
             qPrintable(QStringLiteral("the peer's receipt: the row is at ") + stateOf()));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::Reply() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairedPeer_.isEmpty() && !pairMsgId_.isEmpty(), "Pair runs first in the same run: no paired peer");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QWidget& window = app.window();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    const QString chatId = OpenChatOf(app, pairedPeer_);
    if (QTest::currentTestFailed()) {
        return;
    }

    auto* list = window.findChild<QListView*>(QStringLiteral("messengerTimeline"));
    QVERIFY(list != nullptr);
    QAction* reply = BubbleMenuItem(list, pairMsgId_, QLatin1StringView("messengerReplyAction"));
    QVERIFY2(reply != nullptr, "the bubble menu of Pair's text with Reply did not show");
    QVERIFY(reply->isEnabled());
    Pick(window, reply);
    if (QTest::currentTestFailed()) {
        return;
    }
    QCOMPARE(app.state().drafts.replies.value(chatId).msgId, pairMsgId_);
    auto* banner = window.findChild<QWidget*>(QStringLiteral("messengerComposeBanner"));
    QVERIFY(banner != nullptr);
    QVERIFY(banner->isVisible());

    const auto outRows = [&app, &chatId] {
        QStringList ids;
        for (const desktop::TimelineRow& r : app.state().timeline.chats.value(chatId).rows) {
            if (r.direction == QLatin1StringView("out") && !r.msgId.isEmpty()) {
                ids.append(r.msgId);
            }
        }
        return ids;
    };
    const QStringList before = outRows();
    auto* text = window.findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"));
    QVERIFY(text != nullptr);
    QVERIFY(QTest::qWaitFor([text] { return text->hasFocus(); }, kHaomaWaitMs));
    QTest::keyClicks(text, QStringLiteral("notes reply 1"));
    QTest::keyClick(text, Qt::Key_Return);
    QVERIFY(text->toPlainText().isEmpty());
    const auto pending = [&app, &chatId] { return app.state().timeline.chats.value(chatId).pending; };
    QCOMPARE(pending().size(), 1);
    QCOMPARE(pending().at(0).replyTo, pairMsgId_);
    QVERIFY(!app.state().drafts.replies.contains(chatId));
    QVERIFY(banner->isHidden());
    QString msgId;
    const auto rowCame = [&] {
        for (const QString& id : outRows()) {
            if (!before.contains(id)) {
                msgId = id;
            }
        }
        const bool failed = !pending().isEmpty() && !pending().at(0).failReason.isEmpty();
        return (!msgId.isEmpty() && pending().isEmpty()) || failed || app.state().session.keeperGone;
    };
    QVERIFY2(QTest::qWaitFor(rowCame, kSendWaitMs),
             qPrintable(QStringLiteral("haoma's row of the sent reply: ") + Seen(app)));
    QVERIFY2(!msgId.isEmpty() && pending().isEmpty(),
             qPrintable(QStringLiteral("the send failed: ") +
                        (pending().isEmpty() ? QString() : pending().at(0).failReason)));
    QString quoted;
    for (const desktop::TimelineRow& r : app.state().timeline.chats.value(chatId).rows) {
        if (r.msgId == msgId) {
            quoted = r.body.value(QLatin1StringView("reply_to"))
                         .toObject()
                         .value(QLatin1StringView("msg_id"))
                         .toString();
        }
    }
    QCOMPARE(quoted, pairMsgId_);

    QString why;
    const QString got =
        peer_.Ask(QStringLiteral("gotreply %1 %2").arg(msgId, pairMsgId_), kInboundWaitMs, why).value_or(QString());
    QVERIFY2(got == QStringLiteral("gotreply ") + msgId, qPrintable(why + QStringLiteral(" ") + got));
    replyMsgId_ = msgId;
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::Edit() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairedPeer_.isEmpty() && !replyMsgId_.isEmpty(), "Reply runs first in the same run: no own text");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QWidget& window = app.window();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    const QString chatId = OpenChatOf(app, pairedPeer_);
    if (QTest::currentTestFailed()) {
        return;
    }

    auto* list = window.findChild<QListView*>(QStringLiteral("messengerTimeline"));
    QVERIFY(list != nullptr);
    QAction* edit = BubbleMenuItem(list, replyMsgId_, QLatin1StringView("messengerEditAction"));
    QVERIFY2(edit != nullptr, "the bubble menu of Reply's text with Edit did not show");
    QVERIFY(edit->isEnabled());
    Pick(window, edit);
    if (QTest::currentTestFailed()) {
        return;
    }
    const auto open = [&app] { return app.state().drafts.edit; };
    QVERIFY(open().has_value());
    QCOMPARE(open().value_or(desktop::OpenEdit{}).msgId, replyMsgId_);

    auto* text = window.findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"));
    QVERIFY(text != nullptr);
    QVERIFY(QTest::qWaitFor([text] { return text->hasFocus(); }, kHaomaWaitMs));
    const QString edited = QStringLiteral("notes edit 1");
    QTest::keyClick(text, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClicks(text, edited);
    QTest::keyClick(text, Qt::Key_Return);
    QVERIFY(open().has_value());
    QVERIFY(open().value_or(desktop::OpenEdit{}).saving);
    QVERIFY2(QTest::qWaitFor(
                 [&open, &app] {
                     return !open().has_value() || !open().value_or(desktop::OpenEdit{}).refused.isEmpty() ||
                            app.state().session.keeperGone;
                 },
                 kSendWaitMs),
             qPrintable(QStringLiteral("haoma's edit_sent: ") + Seen(app)));
    QVERIFY2(!open().has_value(),
             qPrintable(QStringLiteral("the edit was refused: ") + open().value_or(desktop::OpenEdit{}).refused));
    const auto row = [&app, &chatId, this] {
        for (const desktop::TimelineRow& r : app.state().timeline.chats.value(chatId).rows) {
            if (r.msgId == replyMsgId_) {
                return r;
            }
        }
        return desktop::TimelineRow{};
    };
    QVERIFY2(QTest::qWaitFor(
                 [&row, &edited] {
                     return row().editedAt > 0 && row().body.value(QLatin1StringView("text")).toString() == edited;
                 },
                 kHaomaWaitMs),
             qPrintable(QStringLiteral("haoma's row of the edit: ") + Seen(app)));

    QString why;
    const QString got =
        peer_.Ask(QStringLiteral("gotedit %1 %2").arg(replyMsgId_, edited), kInboundWaitMs, why).value_or(QString());
    QVERIFY2(got == QStringLiteral("gotedit ") + replyMsgId_, qPrintable(why + QStringLiteral(" ") + got));
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::Delete() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairedPeer_.isEmpty() && !replyMsgId_.isEmpty(),
             "Reply and Edit run first in the same run: no own reply to delete");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QWidget& window = app.window();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    const QString chatId = OpenChatOf(app, pairedPeer_);
    if (QTest::currentTestFailed()) {
        return;
    }

    auto* list = window.findChild<QListView*>(QStringLiteral("messengerTimeline"));
    QVERIFY(list != nullptr);
    QAction* remove = BubbleMenuItem(list, replyMsgId_, QLatin1StringView("messengerDeleteAction"));
    QVERIFY2(remove != nullptr, "the bubble menu of Edit's text with Delete did not show");
    QVERIFY(remove->isEnabled());
    Pick(window, remove);
    if (QTest::currentTestFailed()) {
        return;
    }
    QMessageBox* box = nullptr;
    QVERIFY2(QTest::qWaitFor(
                 [&window, &box] {
                     for (QMessageBox* shown : window.findChildren<QMessageBox*>(QStringLiteral("deleteMessage"))) {
                         if (shown->isVisible()) {
                             box = shown;
                         }
                     }
                     return box != nullptr;
                 },
                 kHaomaWaitMs),
             "the Delete message box did not show");
    auto* confirm = box->findChild<QPushButton*>(QStringLiteral("deleteMessageDelete"));
    QVERIFY(confirm != nullptr);
    const QPointer<QMessageBox> asked(box);
    QTest::mouseClick(confirm, Qt::LeftButton);
    QVERIFY2(QTest::qWaitFor([&asked] { return asked.isNull() || !asked->isVisible(); }, kHaomaWaitMs),
             "the Delete message box stayed after Delete");
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));

    const auto row = [&app, &chatId, this] {
        for (const desktop::TimelineRow& r : app.state().timeline.chats.value(chatId).rows) {
            if (r.msgId == replyMsgId_) {
                return r;
            }
        }
        return desktop::TimelineRow{};
    };
    QVERIFY2(QTest::qWaitFor([&row, &app] { return row().deletedAt > 0 || app.state().session.keeperGone; },
                             kSendWaitMs),
             qPrintable(QStringLiteral("haoma's tombstone of the deleted text: ") + Seen(app)));
    QVERIFY2(row().deletedAt > 0, qPrintable(QStringLiteral("no tombstone: ") + Seen(app)));
    const auto* rows = qobject_cast<const desktop::TimelineModel*>(list->model());
    QVERIFY(rows != nullptr);
    const auto drawn = [rows, this] {
        for (int i = 0; i < rows->rowCount(); ++i) {
            if (rows->At(i).msgId == replyMsgId_) {
                return rows->data(rows->index(i, 0), Qt::DisplayRole).toString();
            }
        }
        return QString();
    };
    QVERIFY(QTest::qWaitFor([&drawn] { return drawn() == QLatin1StringView("[message deleted]"); }, kHaomaWaitMs));

    QString why;
    const QString got =
        peer_.Ask(QStringLiteral("gotdelete %1").arg(replyMsgId_), kInboundWaitMs, why).value_or(QString());
    QVERIFY2(got == QStringLiteral("gotdelete ") + replyMsgId_, qPrintable(why + QStringLiteral(" ") + got));
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::React() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairedPeer_.isEmpty() && !pairMsgId_.isEmpty(), "Pair runs first in the same run: no text");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QWidget& window = app.window();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    const QString chatId = OpenChatOf(app, pairedPeer_);
    if (QTest::currentTestFailed()) {
        return;
    }

    auto* list = window.findChild<QListView*>(QStringLiteral("messengerTimeline"));
    QVERIFY(list != nullptr);
    QAction* react = BubbleMenuItem(list, pairMsgId_, QLatin1StringView("messengerReactAction"));
    QVERIFY2(react != nullptr, "the bubble menu of Pair's text with React did not show");
    QVERIFY(react->isEnabled());
    auto* menu = qobject_cast<QMenu*>(react->parent());
    QVERIFY(menu != nullptr);
    QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, menu->actionGeometry(react).center());
    desktop::EmojiPicker* picker = nullptr;
    QVERIFY2(QTest::qWaitFor(
                 [&picker] {
                     for (QWidget* widget : QApplication::topLevelWidgets()) {
                         auto* shown = qobject_cast<desktop::EmojiPicker*>(widget);
                         if (shown != nullptr && shown->isVisible()) {
                             picker = shown;
                         }
                     }
                     return picker != nullptr;
                 },
                 kHaomaWaitMs),
             "the emoji picker did not show after React");
    auto* grid = picker->findChild<QListView*>(QStringLiteral("messengerEmojiGrid"));
    QVERIFY(grid != nullptr);
    QVERIFY(QTest::qWaitFor([grid] { return grid->isVisible() && grid->model()->rowCount() > 0; }, kHaomaWaitMs));
    const QPointer<desktop::EmojiPicker> open(picker);
    QTest::mouseClick(grid->viewport(), Qt::LeftButton, Qt::NoModifier,
                      grid->visualRect(grid->model()->index(0, 0)).center());
    QVERIFY2(QTest::qWaitFor([&open] { return open.isNull() || !open->isVisible(); }, kHaomaWaitMs),
             "the emoji picker stayed after a pick");
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));

    const auto mine = [&app, &chatId, this] {
        return app.state().timeline.chats.value(chatId).reactions.value(pairMsgId_).value(QString()).emoji;
    };
    QVERIFY2(QTest::qWaitFor([&mine, &app] { return !mine().isEmpty() || app.state().session.keeperGone; },
                             kSendWaitMs),
             qPrintable(QStringLiteral("haoma's reaction row: ") + Seen(app)));
    const QString emoji = mine();
    QVERIFY2(!emoji.isEmpty(), qPrintable(QStringLiteral("no reaction: ") + Seen(app)));
    QString reactionId;
    for (const desktop::TimelineRow& r : app.state().timeline.chats.value(chatId).rows) {
        if (r.kind == QLatin1StringView("reaction") && r.direction == QLatin1StringView("out") &&
            r.body.value(QLatin1StringView("target_msg_id")).toString() == pairMsgId_ &&
            r.body.value(QLatin1StringView("emoji")).toString() == emoji) {
            reactionId = r.msgId;
        }
    }
    QVERIFY2(!reactionId.isEmpty(), qPrintable(QStringLiteral("no reaction row with a msg_id: ") + Seen(app)));
    const auto* rows = qobject_cast<const desktop::TimelineModel*>(list->model());
    QVERIFY(rows != nullptr);
    const auto pill = [rows, &emoji, this] {
        for (int i = 0; i < rows->rowCount(); ++i) {
            if (rows->At(i).msgId != pairMsgId_) {
                continue;
            }
            for (const desktop::bubble::Pill& shown : rows->PillsAt(i)) {
                if (shown.emoji == emoji && shown.mine) {
                    return true;
                }
            }
        }
        return false;
    };
    QVERIFY2(QTest::qWaitFor(pill, kHaomaWaitMs), "the bubble of Pair's text shows no pill of my reaction");

    QString why;
    const QString got = peer_.Ask(QStringLiteral("gotreaction %1 %2 %3").arg(reactionId, pairMsgId_, emoji),
                                  kInboundWaitMs, why)
                            .value_or(QString());
    QVERIFY2(got == QStringLiteral("gotreaction ") + reactionId, qPrintable(why + QStringLiteral(" ") + got));
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::SaveFile() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairedPeer_.isEmpty(), "Pair runs first in the same run: no paired peer");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QWidget& window = app.window();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    const QString chatId = OpenChatOf(app, pairedPeer_);
    if (QTest::currentTestFailed()) {
        return;
    }

    QString why;
    const QString sent = peer_.Ask(QStringLiteral("send-file"), kSendWaitMs, why).value_or(QString());
    QVERIFY2(sent.startsWith(QStringLiteral("sentfile ")), qPrintable(why + QStringLiteral(" ") + sent));
    const QString fileId = sent.mid(QStringLiteral("sentfile ").size());
    QVERIFY(!fileId.isEmpty());

    const auto ready = [&app, &chatId, &fileId] {
        for (const desktop::TimelineRow& r : app.state().timeline.chats.value(chatId).rows) {
            if (r.msgId == fileId) {
                return r.body.value(QLatin1StringView("state")).toString() == QLatin1StringView("ready");
            }
        }
        return false;
    };
    QVERIFY2(QTest::qWaitFor([&ready, &app] { return ready() || app.state().session.keeperGone; }, kFileReadyWaitMs),
             qPrintable(QStringLiteral("the peer's file row: ") + Seen(app)));
    QVERIFY2(ready(), qPrintable(QStringLiteral("the peer's file is not ready: ") + Seen(app)));

    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const QString picked = QStringLiteral("picked-note.txt");
    const std::uint64_t wordsBefore = app.state().files.wordsCount;
    app.dispatcher().OnAction(Source::Person, desktop::person_actions::kSaveFile,
                              {{QStringLiteral("chat_id"), chatId},
                               {QStringLiteral("msg_id"), fileId},
                               {QStringLiteral("dest_dir"), folder.path()},
                               {QStringLiteral("name"), picked}});
    QVERIFY2(QTest::qWaitFor(
                 [&app, wordsBefore] {
                     return app.state().files.wordsCount != wordsBefore || app.state().session.keeperGone;
                 },
                 kHaomaWaitMs),
             qPrintable(QStringLiteral("no answer to save_file: ") + Seen(app)));
    QCOMPARE(app.state().files.words, QStringLiteral("Saved."));
    const QStringList held =
        QDir(folder.path()).entryList(QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    QCOMPARE(held, QStringList{picked});
    QFile saved(QDir(folder.path()).filePath(picked));
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), QByteArray("haoma e2e file 0123456789\n").repeated(160));

    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::ShowImage() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairedPeer_.isEmpty(), "Pair runs first in the same run: no paired peer");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QWidget& window = app.window();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    const QString chatId = OpenChatOf(app, pairedPeer_);
    if (QTest::currentTestFailed()) {
        return;
    }

    QString why;
    const QString sent = peer_.Ask(QStringLiteral("send-image"), kSendWaitMs, why).value_or(QString());
    QVERIFY2(sent.startsWith(QStringLiteral("sentfile ")), qPrintable(why + QStringLiteral(" ") + sent));
    const QString imageId = sent.mid(QStringLiteral("sentfile ").size());
    QVERIFY(!imageId.isEmpty());

    const auto ready = [&app, &chatId, &imageId] {
        for (const desktop::TimelineRow& r : app.state().timeline.chats.value(chatId).rows) {
            if (r.msgId == imageId) {
                return r.body.value(QLatin1StringView("state")).toString() == QLatin1StringView("ready");
            }
        }
        return false;
    };
    QVERIFY2(QTest::qWaitFor([&ready, &app] { return ready() || app.state().session.keeperGone; }, kFileReadyWaitMs),
             qPrintable(QStringLiteral("the peer's image row: ") + Seen(app)));
    QVERIFY2(ready(), qPrintable(QStringLiteral("the peer's image is not ready: ") + Seen(app)));

    const auto settled = [&app, &imageId] {
        const auto& files = app.state().files;
        return files.images.contains(imageId) || files.noImage.contains(imageId) || app.state().session.keeperGone;
    };
    QVERIFY2(QTest::qWaitFor(settled, kHaomaWaitMs), qPrintable(QStringLiteral("no picture asked: ") + Seen(app)));
    QVERIFY2(!app.state().files.noImage.contains(imageId), "the picture did not come or did not decode");
    const QSize size = app.state().files.images.value(imageId).size();
    QVERIFY2(!size.isEmpty(), "the held picture is empty");
    constexpr int kSentWidth = 64;
    constexpr int kSentHeight = 48;
    QVERIFY2(qAbs((size.width() * kSentHeight) - (size.height() * kSentWidth)) <= kSentWidth,
             qPrintable(QStringLiteral("the picture's size: %1x%2").arg(size.width()).arg(size.height())));

    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::SendFile() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairedPeer_.isEmpty(), "Pair runs first in the same run: no paired peer");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QWidget& window = app.window();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    const QString chatId = OpenChatOf(app, pairedPeer_);
    if (QTest::currentTestFailed()) {
        return;
    }

    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const QString path = QDir(folder.path()).filePath(QStringLiteral("e2e-sent.txt"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    constexpr int kLines = 128;
    QVERIFY(file.write(QByteArray("haoma e2e sent file 0123456789\n").repeated(kLines)) > 0);
    file.close();

    const auto outFiles = [&app, &chatId] {
        QStringList ids;
        for (const desktop::TimelineRow& r : app.state().timeline.chats.value(chatId).rows) {
            if (r.direction == QLatin1StringView("out") && r.kind == QLatin1StringView("file")) {
                ids.append(r.msgId);
            }
        }
        return ids;
    };
    const QStringList before = outFiles();
    const std::uint64_t wordsBefore = app.state().files.wordsCount;
    app.dispatcher().OnAction(Source::Person, desktop::person_actions::kSendFile,
                              {{QStringLiteral("chat_id"), chatId},
                               {QStringLiteral("path"), path},
                               {QStringLiteral("compressed"), false},
                               {QStringLiteral("caption"), QStringLiteral("e2e caption")}});
    const auto sent = [&app, &chatId, wordsBefore] {
        const auto& s = app.state();
        return (s.files.wordsCount != wordsBefore && !s.timeline.fileAsk &&
                s.timeline.chats.value(chatId).files.isEmpty()) ||
               s.session.keeperGone;
    };
    QVERIFY2(QTest::qWaitFor(sent, kFileSentWaitMs), qPrintable(QStringLiteral("no file_sent: ") + Seen(app)));
    QVERIFY2(app.state().files.words.startsWith(QLatin1StringView("Sent (")), qPrintable(app.state().files.words));

    QString fileId;
    const auto pushed = [&app, &outFiles, &before, &fileId] {
        for (const QString& id : outFiles()) {
            if (!before.contains(id)) {
                fileId = id;
                return true;
            }
        }
        return app.state().session.keeperGone;
    };
    QVERIFY2(QTest::qWaitFor(pushed, kHaomaWaitMs), qPrintable(QStringLiteral("no sent file row: ") + Seen(app)));
    QVERIFY2(!fileId.isEmpty(), qPrintable(QStringLiteral("no sent file row: ") + Seen(app)));

    QString why;
    const QString got =
        peer_.Ask(QStringLiteral("got-file ") + fileId, kFileReadyWaitMs, why).value_or(QString());
    QVERIFY2(got == QStringLiteral("gotfile e2e caption"), qPrintable(why + QStringLiteral(" ") + got));
    sentFileId_ = fileId;

    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::ViewFiles() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!sentFileId_.isEmpty(), "SendFile runs first in the same run: no sent file");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QWidget& window = app.window();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    const QString chatId = OpenChatOf(app, pairedPeer_);
    if (QTest::currentTestFailed()) {
        return;
    }

    const QString fileId = sentFileId_;
    const auto outRow = [&app, &chatId, &fileId] {
        for (const desktop::TimelineRow& r : app.state().timeline.chats.value(chatId).rows) {
            if (r.msgId == fileId) {
                return r.direction == QLatin1StringView("out") && r.kind == QLatin1StringView("file");
            }
        }
        return false;
    };
    QVERIFY2(QTest::qWaitFor([&outRow, &app] { return outRow() || app.state().session.keeperGone; }, kHaomaWaitMs),
             qPrintable(QStringLiteral("no sent file row: ") + Seen(app)));
    QVERIFY2(outRow(), qPrintable(QStringLiteral("no sent file row: ") + Seen(app)));

    app.dispatcher().OnAction(Source::Person, desktop::person_actions::kViewFiles,
                              {{QStringLiteral("chat_id"), chatId}});
    QVERIFY2(app.state().files.list.chatId == chatId, "view_files refused");
    const auto answered = [&app] {
        const desktop::FilesList& list = app.state().files.list;
        return list.loaded || list.failed || app.state().session.keeperGone;
    };
    QVERIFY2(QTest::qWaitFor(answered, kHaomaWaitMs), qPrintable(QStringLiteral("no files_list: ") + Seen(app)));
    QVERIFY2(!app.state().files.list.failed, "list_files refused, not written or lost");
    QVERIFY2(app.state().files.list.loaded, qPrintable(QStringLiteral("no files_list: ") + Seen(app)));

    const QList<desktop::FileEntry>& rows = app.state().files.list.rows;
    const auto listed = std::ranges::find(rows, fileId, &desktop::FileEntry::msgId);
    QVERIFY2(listed != rows.cend(), qPrintable(QStringLiteral("not listed among %1 rows").arg(rows.size())));
    QCOMPARE(listed->direction, QStringLiteral("out"));
    QCOMPARE(listed->state, QStringLiteral("ready"));
    QCOMPARE(listed->originalName, QStringLiteral("e2e-sent.txt"));

    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::PasteImage() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairedPeer_.isEmpty(), "Pair runs first in the same run: no paired peer");
    QTemporaryDir pastes;
    QVERIFY(pastes.isValid());
    desktop::paste_dir::InitAt(pastes.path());
    const auto unset = qScopeGuard([] { desktop::paste_dir::InitAt({}); });
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QWidget& window = app.window();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    const QString chatId = OpenChatOf(app, pairedPeer_);
    if (QTest::currentTestFailed()) {
        return;
    }

    const auto outFiles = [&app, &chatId] {
        QStringList ids;
        for (const desktop::TimelineRow& r : app.state().timeline.chats.value(chatId).rows) {
            if (r.direction == QLatin1StringView("out") && r.kind == QLatin1StringView("file")) {
                ids.append(r.msgId);
            }
        }
        return ids;
    };
    const QStringList before = outFiles();
    const std::uint64_t wordsBefore = app.state().files.wordsCount;

    constexpr int kPastedWidth = 64;
    constexpr int kPastedHeight = 48;
    QImage image(kPastedWidth, kPastedHeight, QImage::Format_RGB32);
    image.fill(Qt::darkCyan);
    QApplication::clipboard()->setImage(image);
    auto* box = window.findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"));
    QVERIFY(box != nullptr);
    box->setFocus();
    box->paste();

    desktop::AttachDialog* attach = nullptr;
    const auto shown = [&window, &attach] {
        for (desktop::AttachDialog* dialog :
             window.findChildren<desktop::AttachDialog*>(QStringLiteral("attachDialog"))) {
            if (dialog->isVisible() && !dialog->IsClosed()) {
                attach = dialog;
            }
        }
        return attach != nullptr;
    };
    QVERIFY2(QTest::qWaitFor(shown, kHaomaWaitMs), "no attach popup after the paste");
    QVERIFY2(desktop::paste_dir::Holds(attach->Path()), "the attach popup's file is not in the paste dir");
    attach->Caption()->setPlainText(QStringLiteral("e2e pasted"));
    auto* send = attach->findChild<QPushButton*>(QStringLiteral("attachSend"));
    QVERIFY(send != nullptr);
    QTest::mouseClick(send, Qt::LeftButton);

    const auto sent = [&app, &chatId, wordsBefore] {
        const auto& s = app.state();
        return (s.files.wordsCount != wordsBefore && !s.timeline.fileAsk &&
                s.timeline.chats.value(chatId).files.isEmpty()) ||
               s.session.keeperGone;
    };
    QVERIFY2(QTest::qWaitFor(sent, kFileSentWaitMs), qPrintable(QStringLiteral("no file_sent: ") + Seen(app)));
    QVERIFY2(app.state().files.words.startsWith(QLatin1StringView("Sent (")), qPrintable(app.state().files.words));
    const auto emptied = [&pastes] {
        return QDir(pastes.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty();
    };
    QVERIFY2(QTest::qWaitFor(emptied, kHaomaWaitMs), "the paste dir still holds the pasted file after file_sent");

    QString fileId;
    const auto pushed = [&app, &outFiles, &before, &fileId] {
        for (const QString& id : outFiles()) {
            if (!before.contains(id)) {
                fileId = id;
                return true;
            }
        }
        return app.state().session.keeperGone;
    };
    QVERIFY2(QTest::qWaitFor(pushed, kHaomaWaitMs), qPrintable(QStringLiteral("no sent file row: ") + Seen(app)));
    QVERIFY2(!fileId.isEmpty(), qPrintable(QStringLiteral("no sent file row: ") + Seen(app)));
    const QList<desktop::TimelineRow> rows = app.state().timeline.chats.value(chatId).rows;
    const auto row = std::ranges::find(rows, fileId, &desktop::TimelineRow::msgId);
    QVERIFY(row != rows.cend());
    QCOMPARE(row->body.value(QLatin1StringView("name")).toString(), QStringLiteral("image.png"));

    QString why;
    const QString got =
        peer_.Ask(QStringLiteral("got-file ") + fileId, kFileReadyWaitMs, why).value_or(QString());
    QVERIFY2(got == QStringLiteral("gotfile e2e pasted"), qPrintable(why + QStringLiteral(" ") + got));

    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::ResetTor() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairedPeer_.isEmpty(), "Pair runs first in the same run: no paired peer");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QWidget& window = app.window();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    const qint64 startedBefore = HaomaStartTicks();
    QVERIFY2(startedBefore > 0, "no haoma process under the keeper");

    const std::uint64_t refusedBefore = app.state().lock.refusedCount;
    app.dispatcher().OnAction(Source::Person, desktop::person_actions::kResetTor, {});
    const QString resetId = app.state().status.resetId;
    QVERIFY2(!resetId.isEmpty(), "reset_tor went out with no id");
    QCOMPARE(app.dispatcher().PendingName(resetId), QStringLiteral("reset_tor"));
    QCOMPARE(app.state().status.backendPushes, quint64{0});

    bool sawDown = false;
    quint64 pushesAtDown = 0;
    const auto watchDown = [&app, &sawDown, &pushesAtDown] {
        if (!app.state().session.haomaConnected) {
            sawDown = true;
            pushesAtDown = app.state().status.backendPushes;
        }
    };
    const auto answered = [&] {
        watchDown();
        return app.state().status.resetId.isEmpty() || app.state().session.keeperGone;
    };
    QVERIFY2(QTest::qWaitFor(answered, kResetWaitMs), qPrintable(QStringLiteral("no reset_tor reply: ") + Seen(app)));
    QVERIFY2(!app.dispatcher().IsPending(resetId), "the reset_tor id still waits for its reply");
    QVERIFY2(app.state().lock.refusedCount == refusedBefore,
             qPrintable(QStringLiteral("the keeper refused reset_tor: ") + app.state().lock.refusedCode));
    QVERIFY(!app.state().lock.resetFailed);

    const auto reconnected = [&] {
        watchDown();
        const auto& s = app.state();
        return (sawDown && s.session.haomaConnected && s.status.backendPushes > pushesAtDown) ||
               s.session.keeperGone;
    };
    QVERIFY2(QTest::qWaitFor(reconnected, kResetWaitMs),
             qPrintable(QStringLiteral("no new haoma session: ") + Seen(app)));
    QVERIFY2(sawDown && !app.state().session.keeperGone, qPrintable(Seen(app)));
    const qint64 startedAfter = HaomaStartTicks();
    QVERIFY2(startedAfter > startedBefore, qPrintable(QStringLiteral("haoma started at tick %1, before the reset %2")
                                                          .arg(startedAfter)
                                                          .arg(startedBefore)));

    const QString chatId = OpenChatOf(app, pairedPeer_);
    if (QTest::currentTestFailed()) {
        return;
    }
    const auto outRows = [&app, &chatId] {
        QStringList ids;
        for (const desktop::TimelineRow& row : app.state().timeline.chats.value(chatId).rows) {
            if (row.direction == QLatin1StringView("out") && !row.msgId.isEmpty()) {
                ids.append(row.msgId);
            }
        }
        return ids;
    };
    const QStringList before = outRows();
    auto* text = app.window().findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"));
    QVERIFY(text != nullptr);
    text->setFocus();
    QTest::keyClicks(text, QStringLiteral("notes text after reset"));
    QTest::keyClick(text, Qt::Key_Return);
    QVERIFY(text->toPlainText().isEmpty());
    const auto pending = [&app, &chatId] { return app.state().timeline.chats.value(chatId).pending; };
    QString msgId;
    const auto rowCame = [&] {
        for (const QString& id : outRows()) {
            if (!before.contains(id)) {
                msgId = id;
            }
        }
        const bool failed = !pending().isEmpty() && !pending().at(0).failReason.isEmpty();
        return (!msgId.isEmpty() && pending().isEmpty()) || failed || app.state().session.keeperGone;
    };
    QVERIFY2(QTest::qWaitFor(rowCame, kSendWaitMs),
             qPrintable(QStringLiteral("haoma's row of the sent text: ") + Seen(app)));
    QVERIFY2(!msgId.isEmpty() && pending().isEmpty(),
             qPrintable(QStringLiteral("the send failed: ") +
                        (pending().isEmpty() ? QString() : pending().at(0).failReason)));
    QString why;
    const QString got = peer_.Ask(QStringLiteral("got ") + msgId, kInboundWaitMs, why).value_or(QString());
    QVERIFY2(got == QStringLiteral("got ") + msgId, qPrintable(why + QStringLiteral(" ") + got));

    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::Details() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairedPeer_.isEmpty(), "Pair runs first in the same run: no paired peer");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    const QString chatId = OpenChatOf(app, pairedPeer_);
    if (QTest::currentTestFailed()) {
        return;
    }
    const desktop::ChatEntry before = RowOf(app, chatId);
    QVERIFY2(QTest::qWaitFor([&] { return !app.state().timeline.chats.value(chatId).rows.isEmpty(); }, kHaomaWaitMs),
             qPrintable(QStringLiteral("the chat's rows before Clear: ") + Seen(app)));

    auto* header = app.window().findChild<desktop::ChatHeader*>();
    QVERIFY(header != nullptr && header->isVisible());
    header->repaint();
    constexpr int kOnTheNick = 20;
    QTest::mouseClick(header, Qt::LeftButton, {}, QPoint(kOnTheNick, header->height() / 2));
    auto* details = app.window().findChild<desktop::ChatDetails*>();
    QVERIFY2(details != nullptr && details->isVisible(), "a click on the nick showed no Details");
    QCOMPARE(details->ChatId(), chatId);
    auto* nick = app.window().findChild<QLineEdit*>(QStringLiteral("detailsNick"));
    auto* retention = app.window().findChild<QComboBox*>(QStringLiteral("detailsRetention"));
    QVERIFY(nick != nullptr && retention != nullptr);
    nick->setFocus();
    QTest::keyClicks(nick, QStringLiteral("e2e me"));
    retention->setFocus();
    retention->setCurrentIndex(0);
    QTest::keyClick(retention, Qt::Key_Down);
    QTest::keyClick(retention, Qt::Key_Down);
    QTest::keyClick(retention, Qt::Key_Down);
    QCOMPARE(retention->currentText(), QStringLiteral("1h"));
    app.window().findChild<QPushButton*>(QStringLiteral("detailsSave"))->click();
    constexpr qint64 kAnHour = 3600;
    QVERIFY2(QTest::qWaitFor(
                 [&] {
                     const desktop::ChatEntry row = RowOf(app, chatId);
                     return (row.nickOverride == QStringLiteral("e2e me") && row.retentionTtl == kAnHour) ||
                            app.state().session.keeperGone;
                 },
                 kHaomaWaitMs),
             qPrintable(QStringLiteral("haoma's chat.settings-changed with the nick and retention: ") + Seen(app)));
    const desktop::ChatEntry saved = RowOf(app, chatId);
    QCOMPARE(saved.nickOverride, QStringLiteral("e2e me"));
    QCOMPARE(saved.disableReadReceipts, before.disableReadReceipts);
    QCOMPARE(saved.notificationsMuted, before.notificationsMuted);
    QVERIFY2(!details->Changed(), "the page still holds a change after haoma's push");

    app.window().findChild<QCheckBox*>(QStringLiteral("detailsRisks"))->click();
    app.window().findChild<QPushButton*>(QStringLiteral("detailsClear"))->click();
    auto* yes = app.window().findChild<QPushButton*>(QStringLiteral("detailsConfirmYes"));
    QVERIFY2(yes != nullptr, "Clear showed no confirm");
    yes->click();
    QVERIFY2(QTest::qWaitFor(
                 [&] {
                     return app.state().timeline.chats.value(chatId).rows.isEmpty() || app.state().session.keeperGone;
                 },
                 kHaomaWaitMs),
             qPrintable(QStringLiteral("haoma's chat.cleared: ") + Seen(app)));
    QVERIFY2(app.state().timeline.chats.value(chatId).rows.isEmpty(), qPrintable(Seen(app)));
    QCOMPARE(RowOf(app, chatId).chatId, chatId);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY2(app.window().findChild<desktop::ChatDetails*>() == nullptr, "Clear left the Details tab open");
    app.window().activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&app.window()));

    const QPoint middle = header->rect().center();
    QContextMenuEvent rightClick(QContextMenuEvent::Mouse, middle, header->mapToGlobal(middle));
    QApplication::sendEvent(header, &rightClick);
    QAction* item = ChatMenuItem(QStringLiteral("Details…"));
    QVERIFY2(item != nullptr, "the header's menu has no Details…");
    Pick(app.window(), item);
    if (QTest::currentTestFailed()) {
        return;
    }
    app.window().findChild<QCheckBox*>(QStringLiteral("detailsRisks"))->click();
    app.window().findChild<QPushButton*>(QStringLiteral("detailsDelete"))->click();
    yes = app.window().findChild<QPushButton*>(QStringLiteral("detailsConfirmYes"));
    QVERIFY2(yes != nullptr, "Delete showed no confirm");
    yes->click();
    QVERIFY2(QTest::qWaitFor([&] { return RowOf(app, chatId).chatId.isEmpty() || app.state().session.keeperGone; },
                             kHaomaWaitMs),
             qPrintable(QStringLiteral("haoma's chat.deleted: ") + Seen(app)));
    QVERIFY2(RowOf(app, chatId).chatId.isEmpty(), qPrintable(Seen(app)));
    app.window().activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&app.window()));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::Contacts() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairedPeer_.isEmpty(), "Pair runs first in the same run: no paired peer");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    const auto peer = [&app, this]() -> const desktop::PeerEntry* {
        for (const desktop::PeerEntry& row : app.state().contacts.rows) {
            if (row.id == pairedPeer_) {
                return &row;
            }
        }
        return nullptr;
    };
    QVERIFY2(QTest::qWaitFor([&] { return peer() != nullptr || app.state().session.keeperGone; }, kHaomaWaitMs),
             qPrintable(QStringLiteral("the peer in peers_listed: ") + Seen(app)));
    QVERIFY2(std::ranges::none_of(app.state().chats.rows,
                                  [this](const desktop::ChatEntry& chat) { return chat.peerId == pairedPeer_; }),
             "the peer's chat is held: Details runs first");

    app.window().findChild<QToolButton*>(QStringLiteral("messengerContactsButton"))->click();
    auto* contacts = app.window().findChild<desktop::ContactsTab*>();
    QVERIFY2(contacts != nullptr && contacts->isVisible(), "the bar's Contacts showed no tab");
    QVERIFY2(QTest::qWaitFor(
                 [&app] {
                     return app.state().contacts.inherited.read.id.isEmpty() && !app.state().invites.startupRead;
                 },
                 kHaomaWaitMs),
             "the start-up reads of the linked-device part were not answered");
    QVERIFY(app.state().contacts.inherited.appliedListSeq > 0);
    QVERIFY(!app.state().contacts.inherited.linked);
    QVERIFY(app.state().contacts.inherited.listFailure.isEmpty());
    QVERIFY(!contacts->Part()->isVisible());
    QListView* list = contacts->List();
    QModelIndex row;
    const auto* model = qobject_cast<const desktop::ContactListModel*>(list->model());
    for (int at = 0; at < model->rowCount(); ++at) {
        row = model->At(at).id == pairedPeer_ ? model->index(at) : row;
    }
    QVERIFY2(row.isValid(), "the peer has no row in the Contacts tab");
    const QRect rect = list->visualRect(row);
    QTest::mouseClick(list->viewport(), Qt::LeftButton, {},
                      desktop::ContactRowDelegate::EditRect(rect, list->font()).center());
    desktop::ContactPage* page = contacts->ShownPage();
    QVERIFY2(page != nullptr && page->PeerId() == pairedPeer_, "Edit showed no page of the peer");
    const desktop::ContactFingerprint& print = app.state().contacts.fingerprint;
    QVERIFY2(QTest::qWaitFor(
                 [&] { return print.state != desktop::ContactFingerprint::State::Loading || app.state().session.keeperGone; },
                 kHaomaWaitMs),
             qPrintable(QStringLiteral("haoma's peer_fingerprint: ") + Seen(app)));
    QCOMPARE(print.state, desktop::ContactFingerprint::State::Ready);
    constexpr qsizetype kFingerprintHex = 66;
    QCOMPARE(print.hex.size(), kFingerprintHex);

    auto* alias = app.window().findChild<QLineEdit*>(QStringLiteral("contactAlias"));
    alias->setFocus();
    alias->selectAll();
    QTest::keyClicks(alias, QStringLiteral("e2e alias"));
    app.window().findChild<QPushButton*>(QStringLiteral("contactAliasSave"))->click();
    const auto aliasSaved = [&] { return peer() != nullptr && peer()->alias == QStringLiteral("e2e alias"); };
    QVERIFY2(QTest::qWaitFor([&] { return aliasSaved() || app.state().session.keeperGone; }, kHaomaWaitMs),
             qPrintable(QStringLiteral("haoma's alias_updated: ") + Seen(app)));
    QVERIFY2(aliasSaved(), qPrintable(Seen(app)));
    QVERIFY(!page->AliasChanged());
    app.window().findChild<QCheckBox*>(QStringLiteral("contactVerified"))->click();
    const auto verified = [&] { return peer() != nullptr && peer()->verified; };
    QVERIFY2(QTest::qWaitFor([&] { return verified() || app.state().session.keeperGone; }, kHaomaWaitMs),
             qPrintable(QStringLiteral("haoma's peer_verified: ") + Seen(app)));
    QVERIFY2(verified(), qPrintable(Seen(app)));
    app.window().findChild<QToolButton*>(QStringLiteral("contactBack"))->click();

    QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(rect.left() + (rect.width() / 3), rect.center().y()));
    QVERIFY2(QTest::qWaitFor(
                 [&] {
                     return (!app.state().timeline.openChat.isEmpty() &&
                             RowOf(app, app.state().timeline.openChat).peerId == pairedPeer_) ||
                            app.state().session.keeperGone;
                 },
                 kHaomaWaitMs),
             qPrintable(QStringLiteral("haoma's chat_ensured opened the chat: ") + Seen(app)));
    QVERIFY2(!contacts->isVisible(), "the Chat tab did not show the chat");

    app.window().findChild<QToolButton*>(QStringLiteral("messengerContactsButton"))->click();
    contacts->OpenPage(pairedPeer_);
    app.window().findChild<QCheckBox*>(QStringLiteral("contactRisks"))->click();
    app.window().findChild<QPushButton*>(QStringLiteral("contactUnpair"))->click();
    const auto retired = [&] { return peer() != nullptr && peer()->retiredAt != 0; };
    QVERIFY2(QTest::qWaitFor([&] { return retired() || app.state().session.keeperGone; }, kHaomaWaitMs),
             qPrintable(QStringLiteral("haoma's peer.updated, retired: ") + Seen(app)));
    QVERIFY2(retired(), qPrintable(Seen(app)));
    contacts->OpenPage(pairedPeer_);
    app.window().findChild<QCheckBox*>(QStringLiteral("contactRisks"))->click();
    app.window().findChild<QPushButton*>(QStringLiteral("contactDelete"))->click();
    QVERIFY2(QTest::qWaitFor([&] { return peer() == nullptr || app.state().session.keeperGone; }, kHaomaWaitMs),
             qPrintable(QStringLiteral("haoma's peer.deleted: ") + Seen(app)));
    QVERIFY2(peer() == nullptr, qPrintable(Seen(app)));
    app.window().activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&app.window()));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::Link() {
#if defined(Q_OS_LINUX)
    QString why;
    if (!peerOpen_) {
        QVERIFY2(peer_.Open(why), qPrintable(why));
        peerOpen_ = true;
    }
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    auto* settings = app.window().findChild<QToolButton*>(QStringLiteral("messengerSettingsButton"));
    QVERIFY(settings != nullptr);
    settings->click();
    QPushButton* section = nullptr;
    for (QPushButton* item : app.window().findChildren<QPushButton*>(QStringLiteral("settingsSectionItem"))) {
        if (item->text() == QString::fromUtf8(desktop::devicelink::kSectionTitle)) {
            section = item;
        }
    }
    QVERIFY2(section != nullptr, "no Linked devices section in Settings");
    section->click();
    auto* mine = app.window().findChild<QLineEdit*>(QStringLiteral("linkFormMyPin"));
    auto* other = app.window().findChild<QLineEdit*>(QStringLiteral("linkFormOtherPin"));
    QVERIFY(mine != nullptr && other != nullptr);
    QTest::keyClicks(mine, QString::fromLatin1(kAppDestroyPin));
    QTest::keyClicks(other, QString::fromLatin1(kSiblingDestroyPin));
    auto* invite = app.window().findChild<QPushButton*>(QStringLiteral("linkFormAction"));
    QVERIFY(invite != nullptr);
    invite->click();
    const auto run = [&app]() -> const desktop::LinkRun* {
        const std::optional<desktop::LinkRun>& found = app.state().linkedDevices.run;
        return found ? &*found : nullptr;
    };
    const auto ended = [&] { return run() == nullptr || run()->phase == desktop::LinkPhase::Done; };
    QVERIFY2(QTest::qWaitFor([&] { return (run() != nullptr && run()->wordsReleased) || ended() ||
                                          app.state().session.keeperGone; },
                             kPairWaitMs),
             qPrintable(QStringLiteral("the offer's words: ") + Seen(app)));
    QVERIFY2(run() != nullptr && run()->wordsReleased,
             qPrintable(QStringLiteral("the offer ended before it was live: ") +
                        (run() != nullptr && !run()->log.isEmpty() ? run()->log.last().text : QString())));
    const QString words = run()->words.join(QLatin1Char(' '));
    auto* shown = app.window().findChild<QLabel*>(QStringLiteral("linkReadout"));
    QVERIFY(shown != nullptr);
    QVERIFY2(QTest::qWaitFor([shown, &words] { return shown->text() == words; }, kHaomaWaitMs),
             "the run does not show the words");
    const QString linked = peer_.Ask(QStringLiteral("link %1 %2 %3")
                                         .arg(QLatin1StringView(kAppDestroyPin), QLatin1StringView(kSiblingDestroyPin), words),
                                     kLinkWaitMs, why)
                               .value_or(QString());
    QVERIFY2(linked.startsWith(QLatin1StringView("linked ")), qPrintable(why + QStringLiteral(" ") + linked));
    QVERIFY2(QTest::qWaitFor([&] { return ended() || app.state().session.keeperGone; }, kLinkCheckWaitMs),
             qPrintable(QStringLiteral("the run's end: ") + Seen(app)));
    QVERIFY(run() != nullptr);
    QVERIFY2(!run()->failed && run()->log.last().text == QString::fromUtf8(desktop::devicelink::kCeremonyDone),
             qPrintable(QStringLiteral("the run ended: ") + run()->log.last().text));
    const QString sibling = run()->peerId;
    QVERIFY(!sibling.isEmpty());
    auto* close = app.window().findChild<QPushButton*>(QStringLiteral("linkClose"));
    QVERIFY(close != nullptr && close->isVisible());
    close->click();
    QVERIFY2(QTest::qWaitFor([&] { return run() == nullptr || app.state().session.keeperGone; }, kHaomaWaitMs),
             "Close did not read the linked devices");
    const std::optional<QList<desktop::LinkedDevice>>& devices = app.state().linkedDevices.devices;
    QVERIFY(devices.has_value() && devices->size() == 1 && devices->first().peerId == sibling);
    auto* card = app.window().findChild<QLabel*>(QStringLiteral("linkDeviceId"));
    QVERIFY(card != nullptr);
    QVERIFY2(QTest::qWaitFor([card, &sibling] { return card->isVisible() && card->text() == sibling.left(8); },
                             kHaomaWaitMs),
             "the card does not show the sibling");
    auto* verify = app.window().findChild<QPushButton*>(QStringLiteral("linkVerify"));
    QVERIFY(verify != nullptr);
    QVERIFY2(QTest::qWaitFor([verify] { return verify->isEnabled(); }, kHaomaWaitMs),
             "Verify is off: no salt of the sibling held");
    verify->click();
    auto* dialog = app.window().findChild<QDialog*>(QStringLiteral("linkPinDialog"));
    QVERIFY(dialog != nullptr);
    QTest::keyClicks(dialog->findChild<QLineEdit*>(QStringLiteral("linkDialogPin")),
                     QString::fromLatin1(kSiblingDestroyPin));
    dialog->findChild<QPushButton*>(QStringLiteral("linkDialogConfirm"))->click();
    const desktop::LinkedAction& action = app.state().linkedDevices.action;
    QVERIFY2(QTest::qWaitFor([&] { return action.kind == desktop::LinkedActionKind::None ||
                                          app.state().session.keeperGone; },
                             kLinkCheckWaitMs),
             qPrintable(QStringLiteral("the check's answer: ") + Seen(app)));
    QCOMPARE(action.note, QString::fromUtf8(desktop::devicelink::kVerifyAccepted));
    app.window().findChild<QCheckBox*>(QStringLiteral("linkRisks"))->click();
    app.window().findChild<QPushButton*>(QStringLiteral("linkUnlink"))->click();
    auto* question = app.window().findChild<QMessageBox*>(QStringLiteral("linkUnlinkConfirm"));
    QVERIFY(question != nullptr);
    question->findChild<QPushButton*>(QStringLiteral("linkUnlinkYes"))->click();
    QVERIFY2(QTest::qWaitFor([&] { return (action.kind == desktop::LinkedActionKind::None &&
                                           devices.has_value() && devices->isEmpty()) ||
                                          app.state().session.keeperGone; },
                             kHaomaWaitMs),
             qPrintable(QStringLiteral("the unlink's answer: ") + action.note + QStringLiteral(" ") + Seen(app)));
    QCOMPARE(action.note, QString::fromUtf8(desktop::devicelink::kUnlinkDone));
    auto* formNote = app.window().findChild<QLabel*>(QStringLiteral("linkFormNote"));
    QVERIFY(formNote != nullptr);
    QVERIFY2(QTest::qWaitFor([formNote] { return formNote->isVisible(); }, kHaomaWaitMs),
             "the form does not show the unlink's note");
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    app.window().activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&app.window()));
    QuitAndWait(app);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

QString E2eTest::OpenChatOf(App& app, const QString& peerId) {
    const auto chatOfPeer = [&app, &peerId] {
        for (const desktop::ChatEntry& chat : app.state().chats.rows) {
            if (chat.peerId == peerId && chat.kind == desktop::ChatKind::Direct) {
                return chat.chatId;
            }
        }
        return QString();
    };
    [&] {
        QVERIFY2(QTest::qWaitFor([&] { return !chatOfPeer().isEmpty() || app.state().session.keeperGone; },
                                 kHaomaWaitMs),
                 qPrintable(QStringLiteral("the peer's chat in the list: ") + Seen(app)));
    }();
    const QString chatId = chatOfPeer();
    if (QTest::currentTestFailed()) {
        return chatId;
    }
    [&] {
        auto* list = app.window().findChild<QListView*>(QStringLiteral("messengerChats"));
        QVERIFY(list != nullptr);
        const auto* chats = qobject_cast<const desktop::ChatListModel*>(list->model());
        QVERIFY(chats != nullptr);
        int row = -1;
        for (int i = 0; i < chats->rowCount(); ++i) {
            if (chats->At(i).chatId == chatId) {
                row = i;
            }
        }
        QVERIFY2(row >= 0, "the chat list view has no row for the peer's chat");
        const QRect rect = list->visualRect(chats->index(row));
        QVERIFY(rect.isValid());
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, rect.center());
        QCOMPARE(app.state().timeline.openChat, chatId);
        QVERIFY(app.state().timeline.paging.value(chatId).out == desktop::ChatPaging::Out::Head);
        QVERIFY(!app.state().timeline.paging.value(chatId).requestId.isEmpty());
        QVERIFY2(QTest::qWaitFor(
                     [&] {
                         return app.state().timeline.paging.value(chatId).out == desktop::ChatPaging::Out::None ||
                                app.state().session.keeperGone;
                     },
                     kHaomaWaitMs),
                 qPrintable(QStringLiteral("the open chat's newest page: ") + Seen(app)));
    }();
    return chatId;
}

}  
