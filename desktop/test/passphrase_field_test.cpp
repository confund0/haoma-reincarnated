
#include <QtTest/QtTest>

#include <QByteArray>
#include <QClipboard>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QString>
#include <QToolButton>

#include <optional>

#include "src/ui/passphrase_field.h"
#include "src/ui/typed_key.h"

namespace {

namespace em = haoma::desktop;

void TypeLetter(QWidget& widget, const QString& letter) {
    QTest::sendKeyEvent(QTest::Press, &widget, Qt::Key_unknown, letter, Qt::NoModifier);
    QTest::sendKeyEvent(QTest::Release, &widget, Qt::Key_unknown, letter, Qt::NoModifier);
}

constexpr int kTextStart = 8;
constexpr int kLongText = 80;

struct Rig {
    std::optional<QByteArray> submitted;
    int changedCount = 0;
    em::PassphraseField field{em::PassphraseField::Hooks{
        .changed = [this] { ++changedCount; },
        .submit = [this](const em::SecretText& passphrase) { submitted = passphrase.View().toByteArray(); },
        .showToggled = {},
    }};

    bool Show() {
        field.show();
        return QTest::qWaitForWindowExposed(&field);
    }
};

}  

class PassphraseFieldTest : public QObject {
    Q_OBJECT

   private slots:
    void TypedKeysReachSubmit();
    void NonAsciiIsUtf8();
    void BackspaceDropsOneCharacter();
    void EnterOnEmptySubmitsNothing();
    void ModifiedKeysGoOn();
    void EscapeGoesOn();
    void PasteAppendsWhole();
    void PastePastSizeDropsAll();
    void PasteDropsTheLineBreak();
    void JoinersTypeAndPaste();
    void KeyPastSizeDropped();
    void ChangedFiresOnEdits();
    void NoInputMethodNoText();
    void DisabledTakesNoKey();
    void PaintShowsNoText();
    void SubmitMethodIsEnter();
    void ShowButtonToggles();
    void ArrowsMoveTheCaret();
    void HomeEndAndCtrlArrows();
    void BackspaceAndDeleteAtTheCaret();
    void PasteAtTheCaret();
    void ClickPlacesTheCaret();
    void ClickPlacesTheCaretInShownText();
    void ShownTextStepsOverSurrogatePairs();
    void ShownRightToLeftText();
    void ScrollKeepsTheCaretInView();
    void ScrollComesBackWhenTheTextShrinks();
    void PinTakesDigitsOnly();
    void EnterWithNoSubmitGoesOn();
};

void PassphraseFieldTest::TypedKeysReachSubmit() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    QTest::keyClicks(&rig.field, QStringLiteral("ab c"));
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QVERIFY(rig.submitted.has_value());
    QCOMPARE(rig.submitted.value_or(QByteArray()),QByteArray("ab c"));
    QVERIFY(rig.field.IsEmpty());
}

void PassphraseFieldTest::NonAsciiIsUtf8() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    TypeLetter(rig.field, QStringLiteral("é"));
    TypeLetter(rig.field, QString::fromUcs4(U"\U0001F600", 1));
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QVERIFY(rig.submitted.has_value());
    QCOMPARE(rig.submitted.value_or(QByteArray()),QByteArray("\xc3\xa9\xf0\x9f\x98\x80"));
}

void PassphraseFieldTest::BackspaceDropsOneCharacter() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    QTest::keyClicks(&rig.field, QStringLiteral("a"));
    TypeLetter(rig.field, QString::fromUcs4(U"\U0001F600", 1));
    QTest::keyClick(&rig.field, Qt::Key_Backspace);
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QVERIFY(rig.submitted.has_value());
    QCOMPARE(rig.submitted.value_or(QByteArray()),QByteArray("a"));
}

void PassphraseFieldTest::EnterOnEmptySubmitsNothing() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QVERIFY(!rig.submitted.has_value());
}

void PassphraseFieldTest::ModifiedKeysGoOn() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();

    QKeyEvent ctrlA(QEvent::KeyPress, Qt::Key_A, Qt::ControlModifier, QStringLiteral("a"));
    QCoreApplication::sendEvent(&rig.field, &ctrlA);
    QVERIFY(!ctrlA.isAccepted());

    QKeyEvent altX(QEvent::KeyPress, Qt::Key_X, Qt::AltModifier, QStringLiteral("x"));
    QCoreApplication::sendEvent(&rig.field, &altX);
    QVERIFY(!altX.isAccepted());

    QKeyEvent ctrlE(QEvent::KeyPress, Qt::Key_E, Qt::ControlModifier, QStringLiteral("e"));
    QCoreApplication::sendEvent(&rig.field, &ctrlE);
    QVERIFY(!ctrlE.isAccepted());
    QKeyEvent shiftLeft(QEvent::KeyPress, Qt::Key_Left, Qt::ShiftModifier);
    QCoreApplication::sendEvent(&rig.field, &shiftLeft);
    QVERIFY(!shiftLeft.isAccepted());
    QKeyEvent altLeft(QEvent::KeyPress, Qt::Key_Left, Qt::AltModifier);
    QCoreApplication::sendEvent(&rig.field, &altLeft);
    QVERIFY(!altLeft.isAccepted());

    QVERIFY(rig.field.IsEmpty());
}

void PassphraseFieldTest::EscapeGoesOn() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();

    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QCoreApplication::sendEvent(&rig.field, &escape);
    QVERIFY(!escape.isAccepted());
}

void PassphraseFieldTest::PasteAppendsWhole() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    QGuiApplication::clipboard()->setText(QStringLiteral("pq"));
    QTest::keyClick(&rig.field, Qt::Key_V, Qt::ControlModifier);
    QCOMPARE(rig.changedCount, 1);
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QVERIFY(rig.submitted.has_value());
    QCOMPARE(rig.submitted.value_or(QByteArray()),QByteArray("pq"));
}

void PassphraseFieldTest::PastePastSizeDropsAll() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    constexpr int kTyped = 1020;
    constexpr int kPasted = 10;
    QTest::keyClicks(&rig.field, QString(kTyped, QLatin1Char('a')));
    rig.changedCount = 0;
    QGuiApplication::clipboard()->setText(QString(kPasted, QLatin1Char('b')));
    QTest::keyClick(&rig.field, Qt::Key_V, Qt::ControlModifier);
    QCOMPARE(rig.changedCount, 0);
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QCOMPARE(rig.submitted.value_or(QByteArray()), QByteArray(kTyped, 'a'));
}

void PassphraseFieldTest::PasteDropsTheLineBreak() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    QGuiApplication::clipboard()->setText(QStringLiteral("pw\r\n"));
    QTest::keyClick(&rig.field, Qt::Key_V, Qt::ControlModifier);
    QGuiApplication::clipboard()->setText(QStringLiteral("a\tb"));
    QTest::keyClick(&rig.field, Qt::Key_V, Qt::ControlModifier);
    QGuiApplication::clipboard()->setText(QStringLiteral("\n"));
    QTest::keyClick(&rig.field, Qt::Key_V, Qt::ControlModifier);
    QCOMPARE(rig.changedCount, 1);
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QCOMPARE(rig.submitted.value_or(QByteArray()), QByteArray("pw"));
}

void PassphraseFieldTest::JoinersTypeAndPaste() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    TypeLetter(rig.field, QString::fromUcs4(&em::kZeroWidthNonJoiner, 1));
    QGuiApplication::clipboard()->setText(QString::fromUcs4(&em::kZeroWidthJoiner, 1));
    QTest::keyClick(&rig.field, Qt::Key_V, Qt::ControlModifier);
    QCOMPARE(rig.changedCount, 2);
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QCOMPARE(rig.submitted.value_or(QByteArray()), QByteArray("\xe2\x80\x8c\xe2\x80\x8d"));
}

void PassphraseFieldTest::KeyPastSizeDropped() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    QGuiApplication::clipboard()->setText(QString(em::SecretText::kPassphraseBytes, QLatin1Char('a')));
    QTest::keyClick(&rig.field, Qt::Key_V, Qt::ControlModifier);
    QTest::keyClicks(&rig.field, QStringLiteral("z"));
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QCOMPARE(rig.submitted.value_or(QByteArray()),
             QByteArray(static_cast<qsizetype>(em::SecretText::kPassphraseBytes), 'a'));
}

void PassphraseFieldTest::ChangedFiresOnEdits() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    QTest::keyClicks(&rig.field, QStringLiteral("a"));
    QCOMPARE(rig.changedCount, 1);
    QTest::keyClick(&rig.field, Qt::Key_Backspace);
    QCOMPARE(rig.changedCount, 2);
    QGuiApplication::clipboard()->setText(QStringLiteral("x"));
    QTest::keyClick(&rig.field, Qt::Key_V, Qt::ControlModifier);
    QCOMPARE(rig.changedCount, 3);
    rig.field.Clear();
    QCOMPARE(rig.changedCount, 3);
}

void PassphraseFieldTest::NoInputMethodNoText() {
    Rig rig;
    QVERIFY(rig.Show());
    QVERIFY(!rig.field.testAttribute(Qt::WA_InputMethodEnabled));
    QInputMethodQueryEvent query(Qt::ImSurroundingText | Qt::ImCurrentSelection);
    QCoreApplication::sendEvent(&rig.field, &query);
    QVERIFY(!query.value(Qt::ImSurroundingText).isValid());
    QVERIFY(!query.value(Qt::ImCurrentSelection).isValid());
}

void PassphraseFieldTest::DisabledTakesNoKey() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setEnabled(false);
    QTest::keyClicks(&rig.field, QStringLiteral("x"));
    QVERIFY(rig.field.IsEmpty());
}

void PassphraseFieldTest::PaintShowsNoText() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    const QImage empty = rig.field.grab().toImage();
    QTest::keyClicks(&rig.field, QStringLiteral("secret"));
    const QImage secret = rig.field.grab().toImage();
    QVERIFY(!secret.isNull());
    QVERIFY(secret != empty);
    rig.field.Clear();
    QTest::keyClicks(&rig.field, QStringLiteral("zzzzzz"));
    QCOMPARE(rig.field.grab().toImage(), secret);
    const QList<QWidget*> children = rig.field.findChildren<QWidget*>();
    QCOMPARE(children.size(), 1);
    QVERIFY(qobject_cast<QToolButton*>(children.first()) != nullptr);
}

void PassphraseFieldTest::ShowButtonToggles() {
    Rig rig;
    int toggles = 0;
    em::PassphraseField field{em::PassphraseField::Hooks{
        .changed = {},
        .submit = [&rig](const em::SecretText& passphrase) { rig.submitted = passphrase.View().toByteArray(); },
        .showToggled = [&toggles] { ++toggles; },
    }};
    field.show();
    QVERIFY(QTest::qWaitForWindowExposed(&field));
    field.setFocus();
    QTest::keyClicks(&field, QStringLiteral("ab"));
    auto* button = field.findChild<QToolButton*>(QStringLiteral("passphraseShow"));
    QVERIFY(button != nullptr);
    QCOMPARE(button->toolTip(), QStringLiteral("Show passphrase"));
    const QRect textPart(0, 0, button->x(), field.height());
    const QImage hidden = field.grab(textPart).toImage();
    QTest::mouseClick(button, Qt::LeftButton);
    QCOMPARE(button->toolTip(), QStringLiteral("Hide passphrase"));
    QCOMPARE(toggles, 1);
    QVERIFY(field.grab(textPart).toImage() != hidden);
    QCOMPARE(QApplication::focusWidget(), &field);
    QTest::keyClicks(&field, QStringLiteral("c"));
    QTest::mouseClick(button, Qt::LeftButton);
    QCOMPARE(button->toolTip(), QStringLiteral("Show passphrase"));
    QCOMPARE(toggles, 2);
    QTest::keyClick(&field, Qt::Key_Return);
    QCOMPARE(rig.submitted.value_or(QByteArray()), QByteArray("abc"));
}

void PassphraseFieldTest::SubmitMethodIsEnter() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    QTest::keyClicks(&rig.field, QStringLiteral("x"));
    rig.field.Submit();
    QVERIFY(rig.submitted.has_value());
    QCOMPARE(rig.submitted.value_or(QByteArray()),QByteArray("x"));
    QVERIFY(rig.field.IsEmpty());
}

void PassphraseFieldTest::ArrowsMoveTheCaret() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    QTest::keyClicks(&rig.field, QStringLiteral("ad"));
    QTest::keyClick(&rig.field, Qt::Key_Left);
    QTest::keyClicks(&rig.field, QStringLiteral("b"));
    QTest::keyClick(&rig.field, Qt::Key_Right);
    QTest::keyClick(&rig.field, Qt::Key_Right);  
    QTest::keyClick(&rig.field, Qt::Key_Left);
    TypeLetter(rig.field, QStringLiteral("é"));
    QTest::keyClick(&rig.field, Qt::Key_Left);
    QTest::keyClick(&rig.field, Qt::Key_Left);
    QTest::keyClick(&rig.field, Qt::Key_Left);
    QTest::keyClick(&rig.field, Qt::Key_Left);  
    QTest::keyClicks(&rig.field, QStringLiteral("0"));
    QCOMPARE(rig.changedCount, 5);  
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QCOMPARE(rig.submitted.value_or(QByteArray()), QByteArray("0ab\xc3\xa9" "d"));
}

void PassphraseFieldTest::HomeEndAndCtrlArrows() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    QTest::keyClicks(&rig.field, QStringLiteral("cd ef"));
    QTest::keyClick(&rig.field, Qt::Key_Home);
    QTest::keyClicks(&rig.field, QStringLiteral("b"));
    QTest::keyClick(&rig.field, Qt::Key_End);
    QTest::keyClicks(&rig.field, QStringLiteral("g"));
    QTest::keyClick(&rig.field, Qt::Key_Left, Qt::ControlModifier);
    QTest::keyClicks(&rig.field, QStringLiteral("a"));
    QTest::keyClick(&rig.field, Qt::Key_Right, Qt::ControlModifier);
    QTest::keyClicks(&rig.field, QStringLiteral("h"));
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QCOMPARE(rig.submitted.value_or(QByteArray()), QByteArray("abcd efgh"));
}

void PassphraseFieldTest::BackspaceAndDeleteAtTheCaret() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    QTest::keyClicks(&rig.field, QStringLiteral("abc"));
    TypeLetter(rig.field, QString::fromUcs4(U"\U0001F600", 1));
    QTest::keyClicks(&rig.field, QStringLiteral("d"));
    QCOMPARE(rig.changedCount, 5);
    QTest::keyClick(&rig.field, Qt::Key_Delete);  
    QCOMPARE(rig.changedCount, 5);
    QTest::keyClick(&rig.field, Qt::Key_Left);
    QTest::keyClick(&rig.field, Qt::Key_Backspace);  
    QTest::keyClick(&rig.field, Qt::Key_Left);
    QTest::keyClick(&rig.field, Qt::Key_Delete);  
    QCOMPARE(rig.changedCount, 7);
    QTest::keyClick(&rig.field, Qt::Key_Home);
    QTest::keyClick(&rig.field, Qt::Key_Backspace);  
    QCOMPARE(rig.changedCount, 7);
    QTest::keyClick(&rig.field, Qt::Key_Delete);
    QCOMPARE(rig.changedCount, 8);
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QCOMPARE(rig.submitted.value_or(QByteArray()), QByteArray("bd"));
}

void PassphraseFieldTest::PasteAtTheCaret() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    QTest::keyClicks(&rig.field, QStringLiteral("ae"));
    QTest::keyClick(&rig.field, Qt::Key_Left);
    QGuiApplication::clipboard()->setText(QStringLiteral("bcd\n"));
    QTest::keyClick(&rig.field, Qt::Key_V, Qt::ControlModifier);
    QTest::keyClicks(&rig.field, QStringLiteral("x"));
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QCOMPARE(rig.submitted.value_or(QByteArray()), QByteArray("abcdxe"));
}

void PassphraseFieldTest::ClickPlacesTheCaret() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    QTest::keyClicks(&rig.field, QStringLiteral("abcd"));
    const int bullet = QFontMetrics(rig.field.font()).horizontalAdvance(QChar(0x2022));
    QTest::mouseClick(&rig.field, Qt::LeftButton, Qt::NoModifier, QPoint(kTextStart +(2 * bullet) + 1, rig.field.height() / 2));
    QTest::keyClicks(&rig.field, QStringLiteral("X"));
    QTest::mouseClick(&rig.field, Qt::LeftButton, Qt::NoModifier, QPoint(1, rig.field.height() / 2));
    QTest::keyClicks(&rig.field, QStringLiteral("Y"));
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QCOMPARE(rig.submitted.value_or(QByteArray()), QByteArray("YabXcd"));
}

void PassphraseFieldTest::ClickPlacesTheCaretInShownText() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    rig.field.SetShown(true);
    QTest::keyClicks(&rig.field, QStringLiteral("WWWWWW"));
    const QFontMetrics metrics(rig.field.font());
    const int ww = metrics.horizontalAdvance(QStringLiteral("WW"));
    QVERIFY(ww > 3 * metrics.horizontalAdvance(QChar(0x2022)));
    QTest::mouseClick(&rig.field, Qt::LeftButton, Qt::NoModifier, QPoint(kTextStart +ww + 1, rig.field.height() / 2));
    QTest::keyClicks(&rig.field, QStringLiteral("x"));
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QCOMPARE(rig.submitted.value_or(QByteArray()), QByteArray("WWxWWWW"));
}

void PassphraseFieldTest::ShownTextStepsOverSurrogatePairs() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    rig.field.SetShown(true);
    QTest::keyClicks(&rig.field, QStringLiteral("a"));
    TypeLetter(rig.field, QString::fromUcs4(U"\U0001F600", 1));
    QTest::keyClicks(&rig.field, QStringLiteral("b"));
    rig.field.repaint();
    auto* button = rig.field.findChild<QToolButton*>(QStringLiteral("passphraseShow"));
    QVERIFY(button != nullptr);
    QTest::mouseClick(&rig.field, Qt::LeftButton, Qt::NoModifier, QPoint(button->x() - 2, rig.field.height() / 2));
    QTest::keyClicks(&rig.field, QStringLiteral("x"));
    QTest::keyClick(&rig.field, Qt::Key_Left);
    QTest::keyClick(&rig.field, Qt::Key_Left);
    QTest::keyClick(&rig.field, Qt::Key_Backspace);
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QCOMPARE(rig.submitted.value_or(QByteArray()), QByteArray("abx"));
}

void PassphraseFieldTest::ShownRightToLeftText() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    rig.field.SetShown(true);
    constexpr char16_t kAlef = 0x05D0;
    QGuiApplication::clipboard()->setText(QString(3, QChar(kAlef)));
    QTest::keyClick(&rig.field, Qt::Key_V, Qt::ControlModifier);
    QTest::keyClick(&rig.field, Qt::Key_Home);
    rig.field.repaint();
    QTest::mouseClick(&rig.field, Qt::LeftButton, Qt::NoModifier, QPoint(kTextStart, rig.field.height() / 2));
    QTest::keyClicks(&rig.field, QStringLiteral("x"));
    QTest::keyClick(&rig.field, Qt::Key_Return);
    const QByteArray alefs = QString(3, QChar(kAlef)).toUtf8();
    QCOMPARE(rig.submitted.value_or(QByteArray()), alefs + "x");

    const QString longText(kLongText, QChar(kAlef));
    QGuiApplication::clipboard()->setText(longText);
    QTest::keyClick(&rig.field, Qt::Key_V, Qt::ControlModifier);
    rig.field.repaint();
    QTest::keyClick(&rig.field, Qt::Key_Home);
    rig.field.repaint();
    auto* button = rig.field.findChild<QToolButton*>(QStringLiteral("passphraseShow"));
    QVERIFY(button != nullptr);
    QTest::mouseClick(&rig.field, Qt::LeftButton, Qt::NoModifier, QPoint(button->x() - 2, rig.field.height() / 2));
    QTest::keyClicks(&rig.field, QStringLiteral("x"));
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QCOMPARE(rig.submitted.value_or(QByteArray()), "x" + longText.toUtf8());
}

void PassphraseFieldTest::ScrollKeepsTheCaretInView() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    const QString longText(kLongText, QLatin1Char('a'));
    QTest::keyClicks(&rig.field, longText);
    rig.field.repaint();
    QTest::keyClick(&rig.field, Qt::Key_Home);
    rig.field.repaint();
    QTest::mouseClick(&rig.field, Qt::LeftButton, Qt::NoModifier, QPoint(kTextStart,rig.field.height() / 2));
    QTest::keyClicks(&rig.field, QStringLiteral("S"));
    QTest::keyClick(&rig.field, Qt::Key_End);
    rig.field.repaint();
    auto* button = rig.field.findChild<QToolButton*>(QStringLiteral("passphraseShow"));
    QVERIFY(button != nullptr);
    QTest::mouseClick(&rig.field, Qt::LeftButton, Qt::NoModifier, QPoint(button->x() - 2, rig.field.height() / 2));
    QTest::keyClicks(&rig.field, QStringLiteral("E"));
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QCOMPARE(rig.submitted.value_or(QByteArray()), QByteArray("S" + longText.toLatin1() + "E"));
}

void PassphraseFieldTest::ScrollComesBackWhenTheTextShrinks() {
    Rig rig;
    QVERIFY(rig.Show());
    rig.field.setFocus();
    QTest::keyClicks(&rig.field, QString(kLongText, QLatin1Char('a')));
    rig.field.repaint();
    constexpr int kKept = 5;
    for (int i = 0; i < kLongText - kKept; ++i) {
        QTest::keyClick(&rig.field, Qt::Key_Backspace);
    }
    rig.field.repaint();
    QTest::mouseClick(&rig.field, Qt::LeftButton, Qt::NoModifier, QPoint(kTextStart,rig.field.height() / 2));
    QTest::keyClicks(&rig.field, QStringLiteral("S"));
    QTest::keyClick(&rig.field, Qt::Key_Return);
    QCOMPARE(rig.submitted.value_or(QByteArray()), QByteArray("Saaaaa"));
}

void PassphraseFieldTest::PinTakesDigitsOnly() {
    int changed = 0;
    em::PassphraseField field({.changed = [&changed] { ++changed; }, .submit = {}, .showToggled = {}},
                              {.pin = true, .placeholder = {}});
    field.show();
    QVERIFY(QTest::qWaitForWindowExposed(&field));
    field.setFocus();
    QTest::keyClicks(&field, QStringLiteral("1a2 3"));
    QCOMPARE(field.Text().View(), QByteArrayView("123"));
    QCOMPARE(changed, 3);
    QGuiApplication::clipboard()->setText(QStringLiteral("45x"));
    QTest::keyClick(&field, Qt::Key_V, Qt::ControlModifier);
    QCOMPARE(field.Text().View(), QByteArrayView("123"));
    QGuiApplication::clipboard()->setText(QStringLiteral("45\n"));
    QTest::keyClick(&field, Qt::Key_V, Qt::ControlModifier);
    QCOMPARE(field.Text().View(), QByteArrayView("12345"));
    QTest::keyClicks(&field, QString(static_cast<qsizetype>(em::SecretText::kPinBytes), QLatin1Char('9')));
    QCOMPARE(field.Text().Size(), em::SecretText::kPinBytes);
    QCOMPARE(field.findChild<QToolButton*>(QStringLiteral("passphraseShow"))->toolTip(), QStringLiteral("Show PIN"));
}

void PassphraseFieldTest::EnterWithNoSubmitGoesOn() {
    em::PassphraseField field({.changed = {}, .submit = {}, .showToggled = {}}, {.pin = false, .placeholder = {}});
    field.show();
    QVERIFY(QTest::qWaitForWindowExposed(&field));
    field.setFocus();
    QTest::keyClicks(&field, QStringLiteral("pw"));
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QCoreApplication::sendEvent(&field, &enter);
    QVERIFY(!enter.isAccepted());
    QCOMPARE(field.Text().View(), QByteArrayView("pw"));
}

QTEST_MAIN(PassphraseFieldTest)
#include "passphrase_field_test.moc"
