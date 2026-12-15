
#include <QColor>
#include <QDateTime>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>

#include <algorithm>
#include <optional>

#include "src/ui/messenger/status_tab.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowNoticesTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void NothingOnTheCover();
    void GroupWordsAndOutline();
    void SnoozeWaitsForTheReply();
    void RefusedSnoozeKeepsTheNotice();
    void RefusedSettingsReadShowsUnsnoozed();
    void EndedSnoozeShowsAgain();
};

namespace {

constexpr qint64 kDayMs = 86'400'000;

void SendParts(NotesWindow& r, const QStringList& parts) {
    r.core.dispatcher.OnAction(
        em::Source::System, em::system_events::kMissingParts,
        {{QStringLiteral("parts"), QJsonArray::fromStringList(parts)}, {QStringLiteral("os"), QStringLiteral("debian")}});
    QApplication::processEvents();
}

void AnswerSettings(NotesWindow& r, const QJsonObject& snooze) {
    AnswerKeeper(r, em::keeper::kReadSettings,
                 {{QStringLiteral("fields"), QJsonObject{{QStringLiteral("say_passphrase_is_default"), true}}},
                  {QStringLiteral("notice_snooze"), snooze}});
    QApplication::processEvents();
}

em::StatusTab* OpenStatus(NotesWindow& r) {
    r.window.findChild<QToolButton*>(QStringLiteral("messengerStatusLight"))->click();
    QApplication::processEvents();
    return r.window.findChild<em::StatusTab*>();
}

QStringList Shown(em::StatusTab* tab, const char* name) {
    QStringList words;
    for (QLabel* label : tab->findChildren<QLabel*>(QLatin1StringView(name))) {
        if (label->isVisible()) {
            words.append(label->text());
        }
    }
    return words;
}

QStringList Titles(em::StatusTab* tab) { return Shown(tab, "noticeTitle"); }

QPushButton* Snooze(em::StatusTab* tab) {
    for (QPushButton* button : tab->findChildren<QPushButton*>(QStringLiteral("noticesSnooze"))) {
        if (button->isVisible()) {
            return button;
        }
    }
    return nullptr;
}

QColor RoleColour(em::theme::Role role) { return em::theme::Color(em::theme::DefaultTheme(), role); }

bool Near(const QColor& a, const QColor& b) {
    constexpr int kTolerance = 24;
    return std::abs(a.red() - b.red()) <= kTolerance && std::abs(a.green() - b.green()) <= kTolerance &&
           std::abs(a.blue() - b.blue()) <= kTolerance;
}

std::optional<QColor> Outline(NotesWindow& r) {
    auto* light = r.window.findChild<QToolButton*>(QStringLiteral("messengerStatusLight"));
    light->repaint();
    const QImage image = light->grab().toImage();
    const int lightsTop = (image.height() - 16) / 2;
    for (int y = 0; y < lightsTop; ++y) {
        const QColor pixel = image.pixelColor(image.width() / 2, y);
        for (const em::theme::Role role : {em::theme::Role::CWarn, em::theme::Role::CDanger}) {
            if (Near(pixel, RoleColour(role))) {
                return RoleColour(role);
            }
        }
    }
    return std::nullopt;
}

constexpr QLatin1StringView kPipeWire{"missing_part_pipewire"};
constexpr QLatin1StringView kGdbus{"missing_part_gdbus"};
constexpr qint64 kSecondMs = 1000;

}  

void WindowNoticesTest::NothingOnTheCover() {
    NotesWindow r;
    SendParts(r, {QStringLiteral("pipewire")});
    QCOMPARE(r.core.store.status.missingParts, QStringList{QStringLiteral("pipewire")});
    QCOMPARE(r.window.findChild<QToolButton*>(QStringLiteral("messengerStatusLight")), nullptr);
    QCOMPARE(r.window.findChild<em::StatusTab*>(), nullptr);
}

void WindowNoticesTest::GroupWordsAndOutline() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SendParts(r, {QStringLiteral("pipewire"), QStringLiteral("gdbus")});
    QCOMPARE(Outline(r), std::nullopt);
    AnswerSettings(r, {});
    QVERIFY(r.core.store.status.noticeSnoozeRead);
    QCOMPARE(Outline(r), RoleColour(em::theme::Role::CWarn));
    em::StatusTab* tab = OpenStatus(r);
    QVERIFY(tab != nullptr);
    QCOMPARE(Titles(tab), (QStringList{QStringLiteral("PipeWire missing"), QStringLiteral("gdbus missing")}));
    QVERIFY(std::ranges::any_of(tab->findChildren<QLabel*>(QStringLiteral("settingsInfo")), [](const QLabel* label) {
        return label->text() == QStringLiteral("Calls have no sound and no camera. Install: pipewire");
    }));
    QCOMPARE(Snooze(tab)->text(), QStringLiteral("Snooze 1d"));
    r.core.store.status.passphraseIsDefault = true;
    SendParts(r, {QStringLiteral("pipewire")});
    tab->Follow();
    QCOMPARE(Titles(tab), (QStringList{QStringLiteral("Default passphrase in use"), QStringLiteral("PipeWire missing")}));
    QCOMPARE(Shown(tab, "noticeGlyph"), (QStringList{QStringLiteral("!!"), QStringLiteral("!")}));
    r.window.findChild<QToolButton*>(QStringLiteral("messengerStatusLight"))->update();
    QCOMPARE(Outline(r), RoleColour(em::theme::Role::CDanger));
}

void WindowNoticesTest::SnoozeWaitsForTheReply() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SendParts(r, {QStringLiteral("pipewire"), QStringLiteral("gdbus")});
    AnswerSettings(r, {});
    em::StatusTab* tab = OpenStatus(r);
    const qint64 before = QDateTime::currentMSecsSinceEpoch();
    QTest::mouseClick(Snooze(tab), Qt::LeftButton);
    QApplication::processEvents();
    const qint64 after = QDateTime::currentMSecsSinceEpoch();
    const QList<QJsonObject> lines = KeeperLines(r, em::keeper::kWriteNoticeSnooze);
    QCOMPARE(lines.size(), 1);
    const QJsonObject args = lines.last().value(QStringLiteral("args")).toObject();
    QCOMPARE(args.value(QStringLiteral("notices")).toArray(), (QJsonArray{kPipeWire, kGdbus}));
    QCOMPARE(args.value(QStringLiteral("step")).toInt(), 0);
    const qint64 until = args.value(QStringLiteral("until")).toInteger();
    QVERIFY(until >= before + kDayMs && until <= after + kDayMs);
    QCOMPARE(Titles(tab), (QStringList{QStringLiteral("PipeWire missing"), QStringLiteral("gdbus missing")}));
    QVERIFY(!Snooze(tab)->isEnabled());
    QCOMPARE(Outline(r), RoleColour(em::theme::Role::CWarn));
    r.core.dispatcher.OnAction(em::Source::Person, em::person_actions::kSnoozeNotices, {});
    QCOMPARE(KeeperLines(r, em::keeper::kWriteNoticeSnooze).size(), 1);
    const QJsonObject entry{{QStringLiteral("until"), until}, {QStringLiteral("step"), 0}};
    AnswerKeeper(r, em::keeper::kWriteNoticeSnooze,
                 {{QStringLiteral("notice_snooze"), QJsonObject{{kPipeWire, entry}, {kGdbus, entry}}}});
    QApplication::processEvents();
    QVERIFY(Titles(tab).isEmpty());
    r.window.findChild<QToolButton*>(QStringLiteral("messengerStatusLight"))->update();
    QCOMPARE(Outline(r), std::nullopt);
}

void WindowNoticesTest::RefusedSnoozeKeepsTheNotice() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SendParts(r, {QStringLiteral("pipewire")});
    AnswerSettings(r, {});
    em::StatusTab* tab = OpenStatus(r);
    QTest::mouseClick(Snooze(tab), Qt::LeftButton);
    QApplication::processEvents();
    AnswerKeeper(r, em::keeper::kWriteNoticeSnooze,
                 {{QStringLiteral("ok"), false}, {QStringLiteral("code"), QStringLiteral("vault_failed")}});
    QApplication::processEvents();
    QCOMPARE(Titles(tab), QStringList{QStringLiteral("PipeWire missing")});
    QVERIFY(Snooze(tab)->isEnabled());
    QCOMPARE(Snooze(tab)->text(), QStringLiteral("Snooze 1d"));
    QVERIFY(r.core.store.status.noticeSnooze.isEmpty());
}

void WindowNoticesTest::RefusedSettingsReadShowsUnsnoozed() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SendParts(r, {QStringLiteral("pipewire")});
    AnswerKeeper(r, em::keeper::kReadSettings,
                 {{QStringLiteral("ok"), false}, {QStringLiteral("code"), QStringLiteral("vault_failed")}});
    QApplication::processEvents();
    QCOMPARE(Outline(r), RoleColour(em::theme::Role::CWarn));
}

void WindowNoticesTest::EndedSnoozeShowsAgain() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SendParts(r, {QStringLiteral("pipewire"), QStringLiteral("gdbus")});
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    AnswerSettings(r, {{kPipeWire, QJsonObject{{QStringLiteral("until"), now - kSecondMs}, {QStringLiteral("step"), 0}}},
                       {kGdbus, QJsonObject{{QStringLiteral("until"), now + kDayMs}, {QStringLiteral("step"), 2}}}});
    em::StatusTab* tab = OpenStatus(r);
    QCOMPARE(Titles(tab), QStringList{QStringLiteral("PipeWire missing")});
    QCOMPARE(Snooze(tab)->text(), QStringLiteral("Snooze 2d"));
}

namespace {
const Area kArea{&MakeArea<WindowNoticesTest>};
}  

}  

#include "window_notices_test.moc"
