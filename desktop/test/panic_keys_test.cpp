
#include <QtTest/QtTest>

#include <QApplication>
#include <QDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QPointer>
#include <QShortcut>
#include <QTimer>
#include <QVBoxLayout>

#include <cstdint>
#include <memory>

#include "src/app/panic_keys.h"

using haoma::desktop::PanicKeys;

class PanicKeysTest : public QObject {
    Q_OBJECT

   private slots:
    void init();
    void cleanup();
    void CtrlShiftPGoesNowhereElse();
    void ThreeEscapes_data();
    void ThreeEscapes();
    void TwoEscapesAreNoPanic();
    void TheCountSlides();
    void AnotherKeyDropsTheCount_data();
    void AnotherKeyDropsTheCount();
    void ModifierAndClickKeepTheCount();
    void CtrlShiftPDropsTheCount();
    void AutoRepeatCountsNothing();
    void ThroughAPopup();
    void ThroughAModalDialog();
    void PanicRunsAfterThePress();

   private:
    void Show();
    void Escape(QWindow* window = nullptr);
    void Settle();

    std::unique_ptr<QWidget> window_;
    QLineEdit* field_ = nullptr;
    std::unique_ptr<PanicKeys> keys_;
    int panics_ = 0;
};

namespace {

constexpr int kPastTheWindow = 1700;
constexpr int kHalfTheWindow = 1000;
constexpr int kLongWait = 5000;

enum class Focus : std::uint8_t { Field, EscapeShortcut, NoFocusWidget };

class PressCounter : public QObject {
   public:
    int presses = 0;

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::KeyPress) {
            ++presses;
        }
        return QObject::eventFilter(watched, event);
    }
};

void SendRepeat(QWindow* window, Qt::Key key, Qt::KeyboardModifiers modifiers) {
    QKeyEvent repeat(QEvent::ShortcutOverride, key, modifiers, QString(), true);
    QCoreApplication::sendEvent(window, &repeat);
}

}  

void PanicKeysTest::init() {
    panics_ = 0;
    window_ = std::make_unique<QWidget>();
    auto* layout = new QVBoxLayout(window_.get());
    field_ = new QLineEdit;
    layout->addWidget(field_);
    keys_ = std::make_unique<PanicKeys>(*QCoreApplication::instance(), [this] { ++panics_; });
}

void PanicKeysTest::cleanup() {
    keys_.reset();
    window_.reset();
}

void PanicKeysTest::Show() {
    window_->show();
    window_->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(window_.get()));
    field_->setFocus();
}

void PanicKeysTest::Escape(QWindow* window) {
    QTest::keyClick(window != nullptr ? window : window_->windowHandle(), Qt::Key_Escape);
}

void PanicKeysTest::Settle() { QCoreApplication::processEvents(); }

void PanicKeysTest::CtrlShiftPGoesNowhereElse() {
    Show();
    PressCounter counter;
    field_->installEventFilter(&counter);
    int shortcut = 0;
    auto* combo = new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P), window_.get());
    connect(combo, &QShortcut::activated, this, [&shortcut] { ++shortcut; });
    QTest::keyClick(window_->windowHandle(), Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    Settle();
    QCOMPARE(panics_, 1);
    QCOMPARE(shortcut, 0);
    QCOMPARE(counter.presses, 2);
    QTest::keyClick(window_->windowHandle(), Qt::Key_P, Qt::ControlModifier);
    Settle();
    QCOMPARE(panics_, 1);
}

void PanicKeysTest::ThreeEscapes_data() {
    QTest::addColumn<Focus>("focus");
    QTest::newRow("a focused field") << Focus::Field;
    QTest::newRow("a QShortcut on Escape") << Focus::EscapeShortcut;
    QTest::newRow("no focus widget") << Focus::NoFocusWidget;
}

void PanicKeysTest::ThreeEscapes() {
    QFETCH(Focus, focus);
    Show();
    PressCounter counter;
    field_->installEventFilter(&counter);
    int shortcut = 0;
    if (focus == Focus::EscapeShortcut) {
        auto* escape = new QShortcut(QKeySequence(Qt::Key_Escape), window_.get());
        connect(escape, &QShortcut::activated, this, [&shortcut] { ++shortcut; });
    }
    if (focus == Focus::NoFocusWidget) {
        field_->setEnabled(false);
        QVERIFY(window_->focusWidget() == nullptr || !window_->focusWidget()->isEnabled());
    }
    Escape();
    Escape();
    Settle();
    QCOMPARE(panics_, 0);
    Escape();
    Settle();
    QCOMPARE(panics_, 1);
    if (focus == Focus::EscapeShortcut) {
        QCOMPARE(shortcut, 3);
    }
    if (focus == Focus::Field) {
        QCOMPARE(counter.presses, 3);
    }
    Escape();
    Escape();
    Settle();
    QCOMPARE(panics_, 1);
}

void PanicKeysTest::TwoEscapesAreNoPanic() {
    Show();
    Escape();
    Escape();
    QTest::qWait(kPastTheWindow);
    QCOMPARE(panics_, 0);
}

void PanicKeysTest::TheCountSlides() {
    Show();
    Escape();
    QTest::qWait(kHalfTheWindow);
    Escape();
    QTest::qWait(kPastTheWindow - kHalfTheWindow);
    Escape();
    Settle();
    QCOMPARE(panics_, 0);
    Escape();
    Settle();
    QCOMPARE(panics_, 1);
}

void PanicKeysTest::AnotherKeyDropsTheCount_data() {
    QTest::addColumn<int>("key");
    QTest::addColumn<Qt::KeyboardModifiers>("modifiers");
    QTest::newRow("a letter") << int(Qt::Key_A) << Qt::KeyboardModifiers(Qt::NoModifier);
    QTest::newRow("Shift+Escape") << int(Qt::Key_Escape) << Qt::KeyboardModifiers(Qt::ShiftModifier);
    QTest::newRow("Ctrl+Escape") << int(Qt::Key_Escape) << Qt::KeyboardModifiers(Qt::ControlModifier);
    QTest::newRow("Enter") << int(Qt::Key_Return) << Qt::KeyboardModifiers(Qt::NoModifier);
}

void PanicKeysTest::AnotherKeyDropsTheCount() {
    QFETCH(int, key);
    QFETCH(Qt::KeyboardModifiers, modifiers);
    Show();
    Escape();
    Escape();
    QTest::keyClick(window_->windowHandle(), static_cast<Qt::Key>(key), modifiers);
    Escape();
    Settle();
    QCOMPARE(panics_, 0);
    Escape();
    Escape();
    Settle();
    QCOMPARE(panics_, 1);
}

void PanicKeysTest::ModifierAndClickKeepTheCount() {
    Show();
    QWindow* window = window_->windowHandle();
    Escape();
    for (const Qt::Key key : {Qt::Key_Shift, Qt::Key_Control, Qt::Key_Meta, Qt::Key_Alt, Qt::Key_AltGr,
                              Qt::Key_Super_L, Qt::Key_Super_R, Qt::Key_Hyper_L, Qt::Key_Hyper_R}) {
        QTest::sendKeyEvent(QTest::Click, window, key, QString(), Qt::NoModifier);
    }
    Escape();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, field_->geometry().center());
    QTest::keyClick(window, Qt::Key_Escape, Qt::KeypadModifier);
    Settle();
    QCOMPARE(panics_, 1);
}

void PanicKeysTest::CtrlShiftPDropsTheCount() {
    Show();
    Escape();
    Escape();
    QTest::keyClick(window_->windowHandle(), Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    Escape();
    Settle();
    QCOMPARE(panics_, 1);
}

void PanicKeysTest::AutoRepeatCountsNothing() {
    Show();
    QWindow* window = window_->windowHandle();
    Escape();
    SendRepeat(window, Qt::Key_Escape, Qt::NoModifier);
    SendRepeat(window, Qt::Key_Escape, Qt::NoModifier);
    Settle();
    QCOMPARE(panics_, 0);
    QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    SendRepeat(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    SendRepeat(window, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    Settle();
    QCOMPARE(panics_, 1);
    Escape();
    Escape();
    SendRepeat(window, Qt::Key_A, Qt::NoModifier);
    Escape();
    Settle();
    QCOMPARE(panics_, 2);
}

void PanicKeysTest::ThroughAPopup() {
    Show();
    auto* popup = new QWidget(window_.get(), Qt::Popup);
    auto* layout = new QVBoxLayout(popup);
    auto* list = new QListView;
    layout->addWidget(list);
    popup->show();
    QVERIFY(QTest::qWaitForWindowExposed(popup));
    list->setFocus();
    QTest::keyClick(popup->windowHandle(), Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    Settle();
    QCOMPARE(panics_, 1);
    QVERIFY(popup->isVisible());
    Escape(popup->windowHandle());
    QVERIFY(!popup->isVisible());
    Escape();
    Escape();
    Settle();
    QCOMPARE(panics_, 2);
}

void PanicKeysTest::ThroughAModalDialog() {
    Show();
    QDialog dialog(window_.get());
    auto* field = new QLineEdit(&dialog);
    dialog.setModal(true);
    int inDialog = -1;
    QTimer::singleShot(0, &dialog, [&] {
        field->setFocus();
        QTest::keyClick(dialog.windowHandle(), Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
        Settle();
        inDialog = panics_;
        Escape(dialog.windowHandle());  
    });
    dialog.exec();
    QCOMPARE(inDialog, 1);
    Escape();
    Escape();
    Settle();
    QCOMPARE(panics_, 2);
}

void PanicKeysTest::PanicRunsAfterThePress() {
    Show();
    QPointer<QWidget> popup = new QWidget(window_.get(), Qt::Popup);
    auto* layout = new QVBoxLayout(popup);
    auto* list = new QListView;
    layout->addWidget(list);
    popup->show();
    QVERIFY(QTest::qWaitForWindowExposed(popup));
    list->setFocus();
    keys_ = std::make_unique<PanicKeys>(*QCoreApplication::instance(), [this, popup] {
        ++panics_;
        delete popup.data();
    });
    QTest::keyPress(popup->windowHandle(), Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    QVERIFY(QTest::qWaitFor([this] { return panics_ > 0; }, kLongWait));
    QVERIFY(popup.isNull());
}

QTEST_MAIN(PanicKeysTest)
#include "panic_keys_test.moc"
