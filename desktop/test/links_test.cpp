
#include <QtTest/QtTest>

#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QLoggingCategory>
#include <QStringList>

#include <string_view>

#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/store.h"

namespace {

namespace em = haoma::desktop;
namespace keeper = haoma::desktop::keeper;
namespace person = haoma::desktop::person_actions;
namespace system_events = haoma::desktop::system_events;
using em::Browser;
using em::Part;
using em::Source;

QString Word(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QString Url() { return QStringLiteral("https://example.org/a?b=c"); }
QString OtherUrl() { return QStringLiteral("https://example.net/"); }

class FakeOutbox : public em::Outbox {
   public:
    void ToHaoma(const QByteArray&  ) override {}
    void ToKeeper(const QByteArray&  ) override {}
    void ToDisk(const QJsonObject&  ) override {}
};

struct Rig {
    Rig() {
        dispatcher.SetListener([this](em::PartSet parts, em::ViewSet  ) { heard.append(parts); });
        store.lock.started = true;
        store.lock.mode = Word(keeper::kModeUnlocked);
        store.lock.screen = em::screens::Screen::Messenger;
    }
    void Chooser(bool on) { store.settings.vaultFields.insert(QStringLiteral("url_force_chooser"), on); }
    void Mode(std::string_view mode) {
        const QJsonObject line{{QStringLiteral("event"), Word(keeper::kModeChanged)},
                               {QStringLiteral("mode"), Word(mode)},
                               {QStringLiteral("reason"), QStringLiteral("idle")}};
        dispatcher.OnKeeperLine(QJsonDocument(line).toJson(QJsonDocument::Compact));
    }
    void Click(const QString& url) {
        dispatcher.OnAction(Source::Person, person::kClickLink, {{QStringLiteral("url"), url}});
    }
    void Open(const QString& url, std::string_view browser) {
        dispatcher.OnAction(Source::Person, person::kOpenLink,
                            {{QStringLiteral("url"), url}, {QStringLiteral("browser"), Word(browser)}});
    }
    void Close(const QString& url) {
        dispatcher.OnAction(Source::Person, person::kCloseLinkDialog, {{QStringLiteral("url"), url}});
    }
    void Copy(const QString& text, const QString& html = {}) {
        dispatcher.OnAction(Source::Person, person::kCopy,
                            {{QStringLiteral("text"), text}, {QStringLiteral("html"), html}});
    }
    void TimerRan() { dispatcher.OnAction(Source::System, system_events::kClipboardTimer); }
    [[nodiscard]] bool HeardPart(Part part) const {
        return std::ranges::any_of(heard, [part](const em::PartSet& parts) { return parts.Has(part); });
    }

    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
    QList<em::PartSet> heard;
};

QStringList& CapturedLog() {
    static QStringList lines;
    return lines;
}

void CaptureMessage(QtMsgType  , const QMessageLogContext&  , const QString& message) {
    CapturedLog().append(message);
}

struct LogCapture {
    LogCapture() : previous(Start()) {}
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;
    LogCapture(LogCapture&&) = delete;
    LogCapture& operator=(LogCapture&&) = delete;
    ~LogCapture() {
        qInstallMessageHandler(previous);
        QLoggingCategory::setFilterRules(QString());
    }

    static QtMessageHandler Start() {
        CapturedLog().clear();
        QLoggingCategory::setFilterRules(QStringLiteral("haoma.*.debug=true"));
        return qInstallMessageHandler(CaptureMessage);
    }

    QtMessageHandler previous = nullptr;
};

}  

class LinksTest : public QObject {
    Q_OBJECT

   private slots:
    void ClickAsksWhenTheChooserIsOn();
    void ClickAsksWhileNoFieldIsRead();
    void ClickOpensAtOnceWhenTheChooserIsOff();
    void OnlyHttpAndHttpsLinks();
    void DialogOpensInTheBrowserPicked();
    void OpenOfAnotherLinkIsDropped();
    void CloseAndASecondClick();
    void CopyAndItsClearing();
    void EveryLockClosesTheDialogAndClears();
    void NothingWhileLocked();
    void NoAddressOrTextInTheLog();
};

void LinksTest::ClickAsksWhenTheChooserIsOn() {
    Rig rig;
    rig.Chooser(true);
    rig.Click(Url());
    QCOMPARE(rig.store.links.asked, Url());
    QCOMPARE(rig.store.links.opens, std::uint64_t{0});
    QVERIFY(rig.HeardPart(Part::Links));
}

void LinksTest::ClickAsksWhileNoFieldIsRead() {
    Rig rig;
    rig.Click(Url());
    QCOMPARE(rig.store.links.asked, Url());
    QCOMPARE(rig.store.links.opens, std::uint64_t{0});
}

void LinksTest::ClickOpensAtOnceWhenTheChooserIsOff() {
    Rig rig;
    rig.Chooser(false);
    rig.Click(Url());
    QVERIFY(rig.store.links.asked.isEmpty());
    QCOMPARE(rig.store.links.opened, Url());
    QVERIFY(rig.store.links.browser == Browser::TorFirst);
    QCOMPARE(rig.store.links.opens, std::uint64_t{1});
    rig.Click(Url());
    QCOMPARE(rig.store.links.opens, std::uint64_t{2});
}

void LinksTest::OnlyHttpAndHttpsLinks() {
    Rig rig;
    rig.Chooser(false);
    for (const QString& url : {QStringLiteral("javascript:alert(1)"), QStringLiteral("file:///etc/passwd"),
                               QStringLiteral("https://x.org."), QStringLiteral("https://x.org y"), QString()}) {
        rig.Click(url);
    }
    QCOMPARE(rig.store.links.opens, std::uint64_t{0});
    QVERIFY(rig.heard.isEmpty());
}

void LinksTest::DialogOpensInTheBrowserPicked() {
    Rig rig;
    rig.Click(Url());
    rig.Open(Url(), person::kBrowserTor);
    QVERIFY(rig.store.links.asked.isEmpty());
    QCOMPARE(rig.store.links.opened, Url());
    QVERIFY(rig.store.links.browser == Browser::Tor);
    QCOMPARE(rig.store.links.opens, std::uint64_t{1});

    rig.Click(OtherUrl());
    rig.Open(OtherUrl(), person::kBrowserDefault);
    QCOMPARE(rig.store.links.opened, OtherUrl());
    QVERIFY(rig.store.links.browser == Browser::Default);
    QCOMPARE(rig.store.links.opens, std::uint64_t{2});
}

void LinksTest::OpenOfAnotherLinkIsDropped() {
    Rig rig;
    rig.Click(Url());
    rig.Open(OtherUrl(), person::kBrowserTor);
    rig.Open(Url(), "firefox");
    QCOMPARE(rig.store.links.asked, Url());
    QCOMPARE(rig.store.links.opens, std::uint64_t{0});
    rig.Close(Url());
    rig.Open(Url(), person::kBrowserTor);
    QCOMPARE(rig.store.links.opens, std::uint64_t{0});
}

void LinksTest::CloseAndASecondClick() {
    Rig rig;
    rig.Click(Url());
    rig.Click(OtherUrl());
    QCOMPARE(rig.store.links.asked, Url());
    rig.Close(OtherUrl());
    QCOMPARE(rig.store.links.asked, Url());
    rig.Close(Url());
    QVERIFY(rig.store.links.asked.isEmpty());
    rig.heard.clear();
    rig.Close(Url());
    QVERIFY(rig.heard.isEmpty());
    rig.Click(OtherUrl());
    QCOMPARE(rig.store.links.asked, OtherUrl());
}

void LinksTest::CopyAndItsClearing() {
    Rig rig;
    rig.Copy(QStringLiteral("hello"), QStringLiteral("<strong>hello</strong>"));
    QCOMPARE(rig.store.clipboard.text, QStringLiteral("hello"));
    QCOMPARE(rig.store.clipboard.html, QStringLiteral("<strong>hello</strong>"));
    QCOMPARE(rig.store.clipboard.copies, std::uint64_t{1});
    QVERIFY(rig.HeardPart(Part::Clipboard));

    rig.TimerRan();
    QVERIFY(rig.store.clipboard.text.isEmpty());
    QVERIFY(rig.store.clipboard.html.isEmpty());
    QCOMPARE(rig.store.clipboard.clears, std::uint64_t{1});
    rig.heard.clear();
    rig.TimerRan();
    QCOMPARE(rig.store.clipboard.clears, std::uint64_t{1});
    QVERIFY(rig.heard.isEmpty());

    rig.Copy(QString());
    QCOMPARE(rig.store.clipboard.copies, std::uint64_t{1});
}

void LinksTest::EveryLockClosesTheDialogAndClears() {
    for (const std::string_view mode : {keeper::kModeSoftLock, keeper::kModeSafeLock, keeper::kModeHardLock}) {
        Rig rig;
        rig.Click(Url());
        rig.Copy(QStringLiteral("hello"));
        rig.heard.clear();
        rig.Mode(mode);
        QVERIFY2(rig.store.links.asked.isEmpty(), mode.data());
        QVERIFY2(rig.store.clipboard.text.isEmpty(), mode.data());
        QCOMPARE(rig.store.clipboard.clears, std::uint64_t{1});
        QVERIFY(rig.HeardPart(Part::Links));
        QVERIFY(rig.HeardPart(Part::Clipboard));
    }
    {
        Rig rig;
        rig.Chooser(false);
        rig.Click(Url());
        rig.Mode(keeper::kModeSoftLock);
        QVERIFY(rig.store.links.opened.isEmpty());
        QCOMPARE(rig.store.links.opens, std::uint64_t{1});
    }
    {
        Rig rig;
        rig.Click(Url());
        rig.Copy(QStringLiteral("hello"));
        rig.heard.clear();
        rig.dispatcher.OnAction(Source::System, system_events::kKeeperGone);
        QVERIFY(rig.store.links.asked.isEmpty());
        QVERIFY(rig.store.clipboard.text.isEmpty());
        QCOMPARE(rig.store.clipboard.clears, std::uint64_t{1});
        QVERIFY(rig.HeardPart(Part::Links));
        QVERIFY(rig.HeardPart(Part::Clipboard));
    }
    {
        Rig rig;
        rig.Click(Url());
        rig.dispatcher.OnAction(Source::System, system_events::kSecondLaunch);
        QVERIFY(rig.store.lock.screen != em::screens::Screen::Messenger);
        QVERIFY(rig.store.links.asked.isEmpty());
        rig.Click(OtherUrl());
        QCOMPARE(rig.store.links.asked, OtherUrl());
    }
    Rig rig;
    rig.Copy(QStringLiteral("hello"));
    rig.Mode(keeper::kModeUnlocked);
    QCOMPARE(rig.store.clipboard.text, QStringLiteral("hello"));
    QCOMPARE(rig.store.clipboard.clears, std::uint64_t{0});
}

void LinksTest::NothingWhileLocked() {
    Rig rig;
    rig.Mode(keeper::kModeSoftLock);
    rig.heard.clear();
    rig.Chooser(false);
    rig.Click(Url());
    rig.store.links.asked = Url();
    rig.Open(Url(), person::kBrowserTor);
    rig.Copy(QStringLiteral("hello"));
    QCOMPARE(rig.store.links.opens, std::uint64_t{0});
    QCOMPARE(rig.store.clipboard.copies, std::uint64_t{0});
    QVERIFY(rig.heard.isEmpty());
}

void LinksTest::NoAddressOrTextInTheLog() {
    const LogCapture capture;
    {
        Rig rig;
        rig.Click(Url());
        rig.Open(Url(), person::kBrowserDefault);
        rig.Chooser(false);
        rig.Click(OtherUrl());
        rig.Copy(QStringLiteral("secret words"), QStringLiteral("<em>secret words</em>"));
        rig.TimerRan();
        rig.Click(QStringLiteral("javascript:hidden"));
    }
    QVERIFY(!CapturedLog().isEmpty());
    for (const QString& line : CapturedLog()) {
        for (const QString& word : {QStringLiteral("example"), QStringLiteral("secret"), QStringLiteral("hidden"),
                                    QStringLiteral("12")}) {
            QVERIFY2(!line.contains(word), qPrintable(line));
        }
    }
}

QTEST_GUILESS_MAIN(LinksTest)
#include "links_test.moc"
