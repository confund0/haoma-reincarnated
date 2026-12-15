
#include <QtTest/QtTest>

#include <QApplication>
#include <QInputMethodEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPointingDevice>
#include <QShortcut>
#include <QWheelEvent>

#include <chrono>
#include <cstdint>
#include <memory>

#include "src/app/idle_timer.h"

using haoma::desktop::IdleTimer;
using std::chrono::milliseconds;

class IdleTimerTest : public QObject {
    Q_OBJECT

   private slots:
    void FiresOnceAfterTheTimeout();
    void InputPushesItBack_data();
    void InputPushesItBack();
    void MoveAndEmptyInputMethodAreNoInput();
    void OffFiresNothing();
    void NewTimeoutCountsFromTheLastInput();
    void TimeoutOfZeroIsNotTaken();
    void LongTimeoutWaitsAnHourAtATime();
};

namespace {

constexpr milliseconds kTimeout{600};
constexpr int kInputAt = 400;
constexpr int kAfterInput = 300;
constexpr int kLongWait = 10000;
constexpr int kWheelStep = 120;

enum class Input : std::uint8_t { Key, Shortcut, InputMethod, Click, DoubleClick, Wheel, Touch };

class TouchTaker : public QWidget {
   public:
    TouchTaker() { setAttribute(Qt::WA_AcceptTouchEvents); }
    bool touched = false;

   protected:
    bool event(QEvent* event) override {
        switch (event->type()) {
            case QEvent::TouchBegin:
            case QEvent::TouchUpdate:
            case QEvent::TouchEnd:
                touched = true;
                event->accept();
                return true;
            default:
                return QWidget::event(event);
        }
    }
};

}  

void IdleTimerTest::FiresOnceAfterTheTimeout() {
    int fired = 0;
    IdleTimer timer(*QCoreApplication::instance(), [&fired] { ++fired; });
    timer.SetTimeout(kTimeout);
    timer.SetRunning(true);
    QVERIFY(QTest::qWaitFor([&fired] { return fired > 0; }, kLongWait));
    QVERIFY(!timer.Running());
    QTest::qWait(static_cast<int>(kTimeout.count()) * 2);
    QCOMPARE(fired, 1);
}

void IdleTimerTest::InputPushesItBack_data() {
    QTest::addColumn<int>("kind");
    QTest::newRow("key") << static_cast<int>(Input::Key);
    QTest::newRow("shortcut") << static_cast<int>(Input::Shortcut);
    QTest::newRow("input method") << static_cast<int>(Input::InputMethod);
    QTest::newRow("click") << static_cast<int>(Input::Click);
    QTest::newRow("double click") << static_cast<int>(Input::DoubleClick);
    QTest::newRow("wheel") << static_cast<int>(Input::Wheel);
    QTest::newRow("touch") << static_cast<int>(Input::Touch);
}

void IdleTimerTest::InputPushesItBack() {
    QFETCH(int, kind);
    QLineEdit field;
    field.show();
    TouchTaker taker;
    taker.show();
    QVERIFY(QTest::qWaitForWindowExposed(&field));
    QVERIFY(QTest::qWaitForWindowExposed(&taker));
    int shortcuts = 0;
    QShortcut shortcut(QKeySequence(Qt::Key_F9), &field, [&shortcuts] { ++shortcuts; },
                       Qt::WidgetShortcut);
    field.activateWindow();
    field.setFocus();
    QVERIFY(QTest::qWaitForWindowActive(&field));
    int fired = 0;
    IdleTimer timer(*QCoreApplication::instance(), [&fired] { ++fired; });
    timer.SetTimeout(kTimeout);
    timer.SetRunning(true);
    QTest::qWait(kInputAt);
    const QPointF at(3, 3);
    switch (static_cast<Input>(kind)) {
        case Input::Key:
            QTest::keyClick(&field, Qt::Key_A);
            break;
        case Input::Shortcut:
            QTest::keyClick(field.windowHandle(), Qt::Key_F9);
            QCOMPARE(shortcuts, 1);
            break;
        case Input::InputMethod: {
            QInputMethodEvent text;
            text.setCommitString(QStringLiteral("a"));
            QApplication::sendEvent(&field, &text);
            break;
        }
        case Input::Click:
            QTest::mouseClick(&field, Qt::LeftButton);
            break;
        case Input::DoubleClick: {
            QMouseEvent twice(QEvent::MouseButtonDblClick, at, field.mapToGlobal(at), Qt::LeftButton,
                              Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(&field, &twice);
            break;
        }
        case Input::Wheel: {
            QWheelEvent wheel(at, field.mapToGlobal(at), QPoint(), QPoint(0, kWheelStep), Qt::NoButton,
                              Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(&field, &wheel);
            break;
        }
        case Input::Touch: {
            const std::unique_ptr<QPointingDevice> touch(QTest::createTouchDevice());
            QTest::touchEvent(&taker, touch.get()).press(0, at.toPoint());
            QTest::touchEvent(&taker, touch.get()).release(0, at.toPoint());
            QVERIFY(taker.touched);
            break;
        }
    }
    QTest::qWait(kAfterInput);
    QCOMPARE(fired, 0);
    QVERIFY(QTest::qWaitFor([&fired] { return fired > 0; }, kLongWait));
}

void IdleTimerTest::MoveAndEmptyInputMethodAreNoInput() {
    QLineEdit field;
    field.show();
    int fired = 0;
    IdleTimer timer(*QCoreApplication::instance(), [&fired] { ++fired; });
    timer.SetTimeout(kTimeout);
    QElapsedTimer clock;
    clock.start();
    timer.SetRunning(true);
    QTest::qWait(kInputAt);
    const QPoint at(3, 3);
    QTest::mouseMove(&field, at);
    QTest::mouseMove(&field, at * 2);
    QInputMethodEvent empty;
    QApplication::sendEvent(&field, &empty);
    QVERIFY(QTest::qWaitFor([&fired] { return fired > 0; }, kLongWait));
    QVERIFY2(clock.elapsed() < kInputAt + kTimeout.count(), qPrintable(QString::number(clock.elapsed())));
}

void IdleTimerTest::OffFiresNothing() {
    int fired = 0;
    IdleTimer timer(*QCoreApplication::instance(), [&fired] { ++fired; });
    timer.SetTimeout(kTimeout);
    timer.SetRunning(true);
    timer.SetRunning(false);
    QTest::qWait(static_cast<int>(kTimeout.count()) * 2);
    QCOMPARE(fired, 0);
}

void IdleTimerTest::NewTimeoutCountsFromTheLastInput() {
    int fired = 0;
    IdleTimer timer(*QCoreApplication::instance(), [&fired] { ++fired; });
    QElapsedTimer clock;
    clock.start();
    timer.SetRunning(true);
    QTest::qWait(kInputAt);
    timer.SetTimeout(kTimeout);
    QVERIFY(QTest::qWaitFor([&fired] { return fired > 0; }, kLongWait));
    QVERIFY2(clock.elapsed() < kInputAt + kTimeout.count(), qPrintable(QString::number(clock.elapsed())));
}

void IdleTimerTest::TimeoutOfZeroIsNotTaken() {
    IdleTimer timer(*QCoreApplication::instance(), [] {});
    QCOMPARE(timer.Timeout(), IdleTimer::kDefaultTimeout);
    timer.SetTimeout(milliseconds(0));
    timer.SetTimeout(-kTimeout);
    QCOMPARE(timer.Timeout(), IdleTimer::kDefaultTimeout);
}

void IdleTimerTest::LongTimeoutWaitsAnHourAtATime() {
    IdleTimer timer(*QCoreApplication::instance(), [] {});
    constexpr std::chrono::hours kHundredDays{24 * 100};
    timer.SetTimeout(kHundredDays);
    timer.SetRunning(true);
    constexpr std::chrono::minutes kHourAndCoarse{63};
    QVERIFY2(timer.NextCheck() > milliseconds(0) && timer.NextCheck() <= kHourAndCoarse,
             qPrintable(QString::number(timer.NextCheck().count())));
}

QTEST_MAIN(IdleTimerTest)
#include "idle_timer_test.moc"
