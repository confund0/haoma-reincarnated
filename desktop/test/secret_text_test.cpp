
#include <QtTest/QtTest>

#include <QByteArray>
#include <QString>

#include <algorithm>
#include <cstddef>
#include <span>

#include "src/core/secret_text.h"

namespace {

namespace em = haoma::desktop;

bool AllZero(std::span<const char> bytes) {
    return std::ranges::all_of(bytes, [](char byte) { return byte == '\0'; });
}

}  

class SecretTextTest : public QObject {
    Q_OBJECT

   private slots:
    void AppendsUtf8();
    void RefusesLoneSurrogate();
    void RefusesPastCapacity();
    void RemoveLastDropsOneCodePointAndZeroesIt();
    void ClearZeroesTheBytes();
    void InsertsInTheMiddle();
    void InsertRefusedWhole();
    void RemoveAtZeroesTheFreedTail();
    void CountsCodePoints();
};

void SecretTextTest::AppendsUtf8() {
    em::SecretText secret(em::SecretText::kPinBytes);
    QVERIFY(secret.Append(QStringLiteral("ab")));
    QCOMPARE(secret.Size(), std::size_t{2});
    QCOMPARE(secret.View().toByteArray(), QByteArray("ab"));

    QVERIFY(secret.Append(QStringLiteral("é")));  
    QCOMPARE(secret.Size(), std::size_t{4});
    QCOMPARE(secret.View().toByteArray(), QByteArray("ab\xc3\xa9"));

    QVERIFY(secret.Append(QString::fromUcs4(U"\U0001F600", 1)));  
    QCOMPARE(secret.Size(), std::size_t{8});
    QCOMPARE(secret.View().toByteArray(), QByteArray("ab\xc3\xa9\xf0\x9f\x98\x80"));
}

void SecretTextTest::RefusesLoneSurrogate() {
    em::SecretText secret(em::SecretText::kPinBytes);
    QVERIFY(secret.Append(QStringLiteral("ok")));
    const QChar lone(0xD800);
    QVERIFY(!secret.Append(QString(&lone, 1)));
    QCOMPARE(secret.View().toByteArray(), QByteArray("ok"));
}

void SecretTextTest::RefusesPastCapacity() {
    em::SecretText secret(4);
    QVERIFY(secret.Append(QStringLiteral("ab")));
    QVERIFY(!secret.Append(QStringLiteral("xyz")));  
    QCOMPARE(secret.View().toByteArray(), QByteArray("ab"));
}

void SecretTextTest::RemoveLastDropsOneCodePointAndZeroesIt() {
    em::SecretText secret(em::SecretText::kPinBytes);
    QVERIFY(secret.Append(QStringLiteral("a")));
    QVERIFY(secret.Append(QString::fromUcs4(U"\U0001F600", 1)));  
    const std::span<const char> before(secret.View().data(), secret.Size());
    secret.RemoveLast();
    QCOMPARE(secret.View().toByteArray(), QByteArray("a"));
    QVERIFY(AllZero(before.subspan(1)));

    QVERIFY(secret.Append(QStringLiteral("é")));  
    secret.RemoveLast();
    QCOMPARE(secret.View().toByteArray(), QByteArray("a"));

    secret.RemoveLast();
    QCOMPARE(secret.Size(), std::size_t{0});
    QVERIFY(AllZero(before.first(1)));
    secret.RemoveLast();  
    QCOMPARE(secret.Size(), std::size_t{0});
}

void SecretTextTest::ClearZeroesTheBytes() {
    em::SecretText secret(em::SecretText::kPinBytes);
    QVERIFY(secret.Append(QStringLiteral("secret")));
    const std::span<const char> before(secret.View().data(), secret.Size());
    QVERIFY(!AllZero(before));
    secret.Clear();
    QVERIFY(secret.IsEmpty());
    QVERIFY(AllZero(before));
}

void SecretTextTest::InsertsInTheMiddle() {
    em::SecretText secret(em::SecretText::kPinBytes);
    QVERIFY(secret.Append(QStringLiteral("éz")));  
    QVERIFY(secret.Insert(1, QStringLiteral("ab")));
    QCOMPARE(secret.View().toByteArray(), QByteArray("\xc3\xa9" "abz"));
    QVERIFY(secret.Insert(0, QString::fromUcs4(U"\U0001F600", 1)));  
    QCOMPARE(secret.View().toByteArray(), QByteArray("\xf0\x9f\x98\x80\xc3\xa9" "abz"));
    QVERIFY(secret.Insert(5, QStringLiteral("!")));  
    QCOMPARE(secret.View().toByteArray(), QByteArray("\xf0\x9f\x98\x80\xc3\xa9" "abz!"));
}

void SecretTextTest::InsertRefusedWhole() {
    em::SecretText secret(4);
    QVERIFY(secret.Append(QStringLiteral("ab")));
    QVERIFY(!secret.Insert(3, QStringLiteral("x")));  
    QVERIFY(!secret.Insert(1, QStringLiteral("xyz")));  
    const QChar lone(0xDC00);
    QVERIFY(!secret.Insert(1, QString(&lone, 1)));
    QCOMPARE(secret.View().toByteArray(), QByteArray("ab"));
}

void SecretTextTest::RemoveAtZeroesTheFreedTail() {
    em::SecretText secret(em::SecretText::kPinBytes);
    QVERIFY(secret.Append(QStringLiteral("a")));
    QVERIFY(secret.Append(QString::fromUcs4(U"\U0001F600", 1)));  
    QVERIFY(secret.Append(QStringLiteral("bc")));
    const std::span<const char> before(secret.View().data(), secret.Size());
    secret.RemoveAt(1);
    QCOMPARE(secret.View().toByteArray(), QByteArray("abc"));
    QVERIFY(AllZero(before.subspan(3)));
    secret.RemoveAt(3);  
    QCOMPARE(secret.View().toByteArray(), QByteArray("abc"));
    secret.RemoveAt(0);
    QCOMPARE(secret.View().toByteArray(), QByteArray("bc"));
    QVERIFY(AllZero(before.subspan(2)));
    secret.RemoveAt(1);
    QCOMPARE(secret.View().toByteArray(), QByteArray("b"));
    QVERIFY(AllZero(before.subspan(1)));
}

void SecretTextTest::CountsCodePoints() {
    em::SecretText secret(em::SecretText::kPinBytes);
    QCOMPARE(secret.CodePoints(), std::size_t{0});
    QVERIFY(secret.Append(QStringLiteral("aé")));
    QVERIFY(secret.Append(QString::fromUcs4(U"\U0001F600", 1)));
    QCOMPARE(secret.CodePoints(), std::size_t{3});
}

QTEST_GUILESS_MAIN(SecretTextTest)
#include "secret_text_test.moc"
