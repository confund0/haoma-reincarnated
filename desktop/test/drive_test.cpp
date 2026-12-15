
#include <QtTest/QtTest>

#include <QLoggingCategory>
#include <QString>
#include <QStringList>

#include <algorithm>

#include "src/dev/script.h"

#ifndef HAOMA_WIRE_CORPUS_DIR
#error "CMake passes the wire corpus dir as HAOMA_WIRE_CORPUS_DIR"
#endif

namespace {

namespace dev = haoma::desktop::dev;

struct Ran {
    dev::Result result;
    QStringList lines;
};

Ran Run(const QString& text) {
    Ran ran;
    dev::Options options;
    options.corpusDir = QString::fromUtf8(HAOMA_WIRE_CORPUS_DIR);
    ran.result = dev::RunScenario(text, options, [&ran](const QString& line) { ran.lines.append(line); });
    return ran;
}

bool Has(const QStringList& lines, const QString& start, const QString& part) {
    return std::ranges::any_of(lines, [&](const QString& line) { return line.startsWith(start) && line.contains(part); });
}

QString Dump(const Ran& ran) { return ran.lines.join(QLatin1Char('\n')); }

constexpr QLatin1StringView kPinCheck{
    "keeper {\"event\":\"started\",\"first_run\":false,\"vault_exists\":true,\"mode\":\"hard-lock\"}\n"  
    "expect screen=cover mode=hard-lock\n"                                                               
    "system arm_keys\n"                                                                                  
    "person submit_unlock_pin\n"                                                                         
    "request keeper check_pin {\"pin\":\"pin-5521\"}\n"                                                  
    "expect sent keeper check_pin as $pin screen=cover\n"                                                
    "expect pin-checks=1 pending=1\n"                                                                    
    "keeper {\"id\":\"$pin\",\"ok\":true,\"match\":true}\n"                                              
    "expect screen=passphrase_window pending=0 pin-checks=0\n"};                                         

constexpr QLatin1StringView kTwoIdles{
    "keeper {\"event\":\"started\",\"first_run\":false,\"vault_exists\":true,\"mode\":\"hard-lock\"}\n"  
    "system idle_timer\n"                                                                                
    "expect sent keeper idle as $a\n"                                                                    
    "system screensaver\n"                                                                               
    "expect sent keeper idle as $b\n"                                                                    
    "keeper {\"id\":\"$a\",\"ok\":true,\"mode\":\"hard-lock\"}\n"                                        
    "keeper {\"id\":\"$b\",\"ok\":true,\"mode\":\"hard-lock\"}\n"                                        
    "expect pending=0 screen=cover\n"};                                                                  

constexpr QLatin1StringView kUnlockAndIdle{
    "keeper {\"event\":\"started\",\"first_run\":false,\"vault_exists\":true,\"mode\":\"hard-lock\"}\n"  
    "system arm_keys\n"                                                                                  
    "person submit_unlock_pin\n"                                                                         
    "request keeper check_pin {\"pin\":\"pin-5521\"}\n"                                                  
    "expect sent keeper check_pin as $pin\n"                                                             
    "keeper {\"id\":\"$pin\",\"ok\":true,\"match\":true}\n"                                              
    "person submit_passphrase\n"                                                                         
    "request keeper unlock {\"passphrase\":\"passphrase-7f3a\"}\n"                                       
    "expect sent keeper unlock as $unlock\n"                                                             
    "keeper {\"event\":\"mode_changed\",\"mode\":\"unlocked\",\"reason\":\"person\"}\n"                  
    "expect sent keeper read_settings as $read\n"                                                        
    "keeper {\"id\":\"$unlock\",\"ok\":true,\"api_addr\":\"127.0.0.1:4100\",\"cert_path\":"
    "\"frontend/cert.pem\",\"token_path\":\"frontend/token\"}\n"                                         
    "keeper {\"id\":\"$read\",\"ok\":true,\"pin_set\":true,\"fields\":{}}\n"                             
    "system haoma_connection_made\n"                                                                     
    "expect sent haoma hello as $hello\n"                                                                
    "system idle_timer\n"                                                                                
    "expect sent haoma client_focus\n"                                                                   
    "expect sent keeper idle as $idle\n"                                                                 
    "keeper {\"event\":\"mode_changed\",\"mode\":\"soft-lock\",\"reason\":\"idle\"}\n"                   
    "expect sent haoma client_lock_state\n"                                                              
    "keeper {\"id\":\"$idle\",\"ok\":true,\"mode\":\"soft-lock\"}\n"                                     
    "expect screen=cover mode=soft-lock haoma-addr=set pending=1\n"};                                    

constexpr QLatin1StringView kToMessenger{
    "keeper {\"event\":\"started\",\"first_run\":false,\"vault_exists\":true,\"mode\":\"hard-lock\"}\n"  
    "system arm_keys\n"                                                                                  
    "person submit_unlock_pin\n"                                                                         
    "request keeper check_pin {\"pin\":\"0000\"}\n"                                                      
    "expect sent keeper check_pin as $p\n"                                                               
    "keeper {\"id\":\"$p\",\"ok\":true,\"match\":true}\n"                                                
    "person submit_passphrase\n"                                                                         
    "request keeper unlock {\"passphrase\":\"right\"}\n"                                                 
    "expect sent keeper unlock as $u\n"                                                                  
    "keeper {\"event\":\"mode_changed\",\"mode\":\"unlocked\",\"reason\":\"person\"}\n"                  
    "expect sent keeper read_settings as $read\n"                                                        
    "keeper {\"id\":\"$u\",\"ok\":true,\"api_addr\":\"127.0.0.1:4100\",\"cert_path\":\"c\",\"token_path\":\"t\"}\n"  
    "keeper {\"id\":\"$read\",\"ok\":true,\"pin_set\":true,\"fields\":{}}\n"                             
    "expect screen=messenger\n"};                                                                        

constexpr QLatin1StringView kToSoftLock{
    "# a lie\n"
    "keeper {\"event\":\"started\",\"first_run\":false,\"vault_exists\":true,\"mode\":\"hard-lock\"}\n"
    "system arm_keys\n"
    "person submit_unlock_pin\n"
    "request keeper check_pin {\"pin\":\"0000\"}\n"
    "expect sent keeper check_pin as $pin1\n"
    "keeper {\"id\":\"$pin1\",\"ok\":true,\"match\":true}\n"
    "person submit_passphrase\n"
    "request keeper unlock {\"passphrase\":\"right\"}\n"
    "expect sent keeper unlock as $unlock1\n"
    "keeper {\"event\":\"mode_changed\",\"mode\":\"unlocked\",\"reason\":\"person\"}\n"
    "expect sent keeper read_settings as $autoRead\n"
    "keeper {\"id\":\"$unlock1\",\"ok\":true,\"api_addr\":\"127.0.0.1:4100\",\"cert_path\":\"c\",\"token_path\":\"t\"}\n"
    "keeper {\"id\":\"$autoRead\",\"ok\":true,\"pin_set\":true,\"fields\":{}}\n"
    "system idle_timer\n"
    "expect sent keeper idle as $idle1\n"
    "keeper {\"event\":\"mode_changed\",\"mode\":\"soft-lock\",\"reason\":\"idle\"}\n"
    "keeper {\"id\":\"$idle1\",\"ok\":true,\"mode\":\"soft-lock\"}\n"};

constexpr QLatin1StringView kLieFTail{
    "system arm_keys\n"                                         
    "person submit_unlock_pin\n"                                
    "request keeper check_pin {\"pin\":\"0000\"}\n"             
    "expect sent keeper check_pin as $pin2\n"                   
    "keeper {\"id\":\"$pin2\",\"ok\":true,\"match\":true}\n"    
    "expect screen=cover mode=soft-lock\n"                      
    "expect nothing-sent\n"};                                   

constexpr QLatin1StringView kLieHTail{
    "system arm_keys\n"                                         
    "person submit_unlock_pin\n"                                
    "request keeper check_pin {\"pin\":\"1\"}\n"                
    "expect sent keeper check_pin as $p1\n"                     
    "keeper {\"id\":\"$p1\",\"ok\":true,\"match\":false}\n"     
    "system arm_keys\n"                                         
    "person submit_unlock_pin\n"                                
    "request keeper check_pin {\"pin\":\"1\"}\n"                
    "expect sent keeper check_pin as $p2\n"                     
    "keeper {\"id\":\"$p2\",\"ok\":true,\"match\":false}\n"     
    "system arm_keys\n"                                         
    "person submit_unlock_pin\n"                                
    "request keeper check_pin {\"pin\":\"1\"}\n"                
    "expect sent keeper check_pin as $p3\n"                     
    "keeper {\"id\":\"$p3\",\"ok\":true,\"match\":false}\n"     
    "expect mode=soft-lock screen=cover\n"                      
    "expect nothing-sent\n"};                                   

QString LieF() { return QString(kToSoftLock) + kLieFTail; }
QString LieH() { return QString(kToSoftLock) + kLieHTail; }

constexpr QLatin1StringView kLieDg{
    "# lie d\n# lie g\n# lie e\n"
    "keeper {\"event\":\"started\",\"first_run\":false,\"vault_exists\":true,\"mode\":\"hard-lock\"}\n"   
    "system arm_keys\n"
    "person submit_unlock_pin\n"
    "request keeper check_pin {\"pin\":\"0000\"}\n"
    "expect sent keeper check_pin as $pin1\n"
    "keeper {\"id\":\"$pin1\",\"ok\":true,\"match\":true}\n"
    "person submit_passphrase\n"                                                                          
    "request keeper unlock {\"passphrase\":\"right\"}\n"
    "expect sent keeper unlock as $unlock1\n"
    "keeper {\"event\":\"mode_changed\",\"mode\":\"unlocked\",\"reason\":\"person\"}\n"
    "expect sent keeper read_settings as $autoRead\n"
    "keeper {\"id\":\"$unlock1\",\"ok\":true,\"api_addr\":\"127.0.0.1:4100\",\"cert_path\":\"c\",\"token_path\":\"t\"}\n"
    "keeper {\"id\":\"$autoRead\",\"ok\":true,\"pin_set\":true,\"fields\":{}}\n"
    "system idle_timer\n"                                                                                 
    "expect sent keeper idle as $idle1\n"
    "keeper {\"id\":\"$idle1\",\"ok\":true,\"mode\":\"unlocked\"}\n"                                      
    "expect screen=cover mode=unlocked\n"
    "system idle_timer\n"
    "expect sent keeper idle as $idle2\n"                                                                 
    "keeper {\"event\":\"mode_changed\",\"mode\":\"soft-lock\",\"reason\":\"idle\"}\n"
    "keeper {\"id\":\"$idle2\",\"ok\":true,\"mode\":\"soft-lock\"}\n"
    "request keeper read_settings\n"
    "expect sent keeper read_settings as $read1\n"
    "keeper {\"id\":\"$read1\",\"ok\":true,\"pin_set\":true,\"fields\":{}}\n"                              
    "keeper {\"event\":\"mode_changed\",\"mode\":\"unlocked\",\"reason\":\"person\"}\n"                   
    "expect mode=unlocked\n"
    "expect nothing-sent\n"};

QString Replace(QLatin1StringView text, const QString& from, const QString& to) {
    QString out = text;
    out.replace(from, to);
    return out;
}

constexpr QLatin1StringView kNotes{
    "system notes_start\n"                                                                        
    "expect sent disk scan as $scan\n"                                                            
    "disk {\"id\":\"$scan\",\"ok\":true,\"changed\":true,\"items\":[{\"key\":\"notes\",\"kind\":\"folder\",\"container\":true},"
    "{\"key\":\"trash\",\"kind\":\"folder\",\"container\":true},"
    "{\"key\":\"notes/20261012-221430-a3f9.md\",\"parent\":\"notes\",\"kind\":\"note\",\"id\":\"20261012-221430-a3f9\"}],"
    "\"garbage\":{}}\n"                                                                           
    "expect notes=1 pending=0\n"};                                                                

constexpr QLatin1StringView kScanAtTheMessenger{
    "keeper {\"event\":\"started\",\"first_run\":false,\"vault_exists\":true,\"mode\":\"hard-lock\"}\n"  
    "system notes_start\n"                                                                               
    "expect sent disk scan as $s\n"                                                                      
    "system arm_keys\n"                                                                                  
    "person submit_unlock_pin\n"                                                                         
    "request keeper check_pin {\"pin\":\"0000\"}\n"                                                      
    "expect sent keeper check_pin as $p\n"                                                               
    "keeper {\"id\":\"$p\",\"ok\":true,\"match\":true}\n"                                                
    "person submit_passphrase\n"                                                                         
    "request keeper unlock {\"passphrase\":\"right\"}\n"                                                 
    "expect sent keeper unlock as $u\n"                                                                  
    "keeper {\"event\":\"mode_changed\",\"mode\":\"unlocked\",\"reason\":\"person\"}\n"                  
    "expect sent keeper read_settings as $read\n"                                                        
    "keeper {\"id\":\"$u\",\"ok\":true,\"api_addr\":\"127.0.0.1:4100\",\"cert_path\":\"c\",\"token_path\":\"t\"}\n"  
    "keeper {\"id\":\"$read\",\"ok\":true,\"pin_set\":true,\"fields\":{}}\n"                             
    "expect screen=messenger pending=0\n"                                                                
    "disk {\"id\":\"$s\",\"ok\":true,\"changed\":true,\"items\":[{\"key\":\"notes\",\"kind\":\"folder\",\"container\":true}]}\n"  
    "expect notes=0 pending=0\n"};                                                                       

}  

class DriveTest : public QObject {
    Q_OBJECT

   private slots:
    static void initTestCase() { QLoggingCategory::setFilterRules(QStringLiteral("haoma.dispatch.debug=false")); }

    void GoodScenariosPass();
    void UnknownLabelFails();
    void LiteralIdFails();
    void OutOfOrderKeeperReplyFails();
    void KeeperLineWithNoEventAndNoIdFails();
    void UnansweredKeeperRequestFails();
    void WrongNameInExpectSentFails();
    void WrongScreenInExpectSentFails();
    void UncheckedRequestAtTheEndFails();
    void NoCheckFails();
    void RequestNotRightAfterItsActionFails();
    void ActionThatDidNotMoveTheScreenFails();
    void LabelOnARequestWithNoReplyFails();
    void StaleThatIsNotStaleFails();
    void ReplyToNothingPendingFails();
    void HaomaReplyOfAnotherRequestFails();
    void FixtureReplyWithoutLabelFails();
    void LineThatDoesNotParseRunsNothing();
    void FailedCheckFails();
    void DeliveryAndHaomaAddrKeys();
    void NoSecretInTheTranscript();

    void StartedIsFirstOnceAndLocked();
    void ReplyModeIsTheKeepersMode();
    void UnlockReplyComesAtUnlockedWithHaomasAddress();
    void ModeChangedFitsItsReason();
    void NoScreenSendsIdleLockOrPanic();
    void FileQuitIsTheLastAction();
    void SoftLockedFieldIsChecked();
    void ThemeAndZoomKeys();
    void ModeChangeIsFollowedByItsReply();
    void PinMatchAtSoftLockComesUnlocked();
    void RepliesFitTheirMode();
    void ThirdMissAtSoftLockLocks();
    void DeadlinePassedRightAfterItsSafeLock();
    void FileQuitLetsTheKeeperFinish();

    void DiskScenarioPasses();
    void RequestDiskFromAScreenFails();
    void DiskLineIdIsABoundLabel();
    void DiskLineOfAnotherSourceFails();
    void DiskReplyToNothingPendingFails();
    void UnansweredDiskRequestFails();
    void DiskReplyOkAndCodeAreChecked();
    void NewNoteKeysAndTexts();
    void NotesKeys();
    void DiskRepliesComeAfterFileQuit();
    void ReplyForgottenAtTheMessengerIsAccepted();
};

void DriveTest::DiskScenarioPasses() {
    const Ran ran = Run(kNotes);
    QVERIFY2(ran.result.Ok(), qPrintable(Dump(ran)));
    QVERIFY(Has(ran.lines, QStringLiteral("3 in disk reply scan id d1"), QString()));
    const Ran save = Run(QString(kNotes) +
                         QStringLiteral("person edit_note {\"key\":\"notes/20261012-221430-a3f9.md\"}\n"
                                        "expect sent disk open_note as $open\n"
                                        "disk {\"id\":\"$open\",\"ok\":true,\"key\":\"notes/20261012-221430-a3f9.md\","
                                        "\"read_only\":false,\"hash\":\"h\",\"text\":\"x\"}\n"
                                        "request disk save_note {\"key\":\"notes/20261012-221430-a3f9.md\",\"hash\":\"h\","
                                        "\"revision\":1,\"text\":\"secret-note-text\"}\n"
                                        "expect sent disk save_note as $save\n"
                                        "disk {\"id\":\"$save\",\"ok\":false,\"error\":\"not_found\"}\n"
                                        "expect disk-error=not_found\n"));
    QVERIFY2(save.result.Ok(), qPrintable(Dump(save)));
    QVERIFY(!Dump(save).contains(QStringLiteral("secret-note-text")));
    QVERIFY(!Dump(save).contains(QLatin1Char('{')));
}

void DriveTest::RequestDiskFromAScreenFails() {
    const Ran ran = Run(QString(kNotes) + QStringLiteral("request disk trash {\"key\":\"notes/20261012-221430-a3f9.md\"}\n"
                                                         "expect notes=1\n"));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 5 request disk trash comes only from an action"),
                 QStringLiteral("a screen sent it; not sent")),
             qPrintable(Dump(ran)));
    QVERIFY(!Dump(ran).contains(QStringLiteral("out disk trash")));
    const Ran ok = Run(QString(kNotes) +
                       QStringLiteral("request disk write_draft {\"key\":\"notes/20261012-221430-a3f9.md\",\"text\":\"t\"}\n"
                                      "expect sent disk write_draft as $x\n"
                                      "disk {\"id\":\"$x\",\"ok\":true}\n"
                                      "expect pending=0\n"));
    QVERIFY2(ok.result.Ok(), qPrintable(Dump(ok)));
}

void DriveTest::DiskLineIdIsABoundLabel() {
    const Ran literal = Run(Replace(kNotes, QStringLiteral("{\"id\":\"$scan\",\"ok\""), QStringLiteral("{\"id\":\"d1\",\"ok\"")));
    QVERIFY(!literal.result.Ok());
    QVERIFY2(Has(literal.lines, QStringLiteral("FAIL 3 the disk line's id is a $label"), QStringLiteral("a literal id")),
             qPrintable(Dump(literal)));
    const Ran none = Run(Replace(kNotes, QStringLiteral("{\"id\":\"$scan\",\"ok\""), QStringLiteral("{\"ok\"")));
    QVERIFY2(Has(none.lines, QStringLiteral("FAIL 3 the disk line's id is a $label"), QStringLiteral("it has no id")),
             qPrintable(Dump(none)));
    const Ran unbound = Run(Replace(kNotes, QStringLiteral("{\"id\":\"$scan\",\"ok\""), QStringLiteral("{\"id\":\"$nope\",\"ok\"")));
    QVERIFY2(Has(unbound.lines, QStringLiteral("FAIL 3 $nope is bound"), QStringLiteral("no line before binds it")),
             qPrintable(Dump(unbound)));
}

void DriveTest::DiskLineOfAnotherSourceFails() {
    const Ran ran = Run(QStringLiteral(
        "keeper {\"event\":\"started\",\"first_run\":false,\"vault_exists\":true,\"mode\":\"hard-lock\"}\n"
        "system idle_timer\n"
        "expect sent keeper idle as $i\n"
        "disk {\"id\":\"$i\",\"ok\":true}\n"
        "keeper {\"id\":\"$i\",\"ok\":true,\"mode\":\"hard-lock\"}\n"
        "expect pending=0\n"));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 4 $i is a disk request"), QStringLiteral("k-1 is no disk request")),
             qPrintable(Dump(ran)));
}

void DriveTest::DiskReplyToNothingPendingFails() {
    const Ran ran = Run(QString(kNotes) + QStringLiteral("disk {\"id\":\"$scan\",\"ok\":true,\"changed\":false}\n"
                                                         "expect notes=1\n"));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 5 $scan is pending before its reply, or was when the messenger opened"),
                 QStringLiteral("not pending")),
             qPrintable(Dump(ran)));
}

void DriveTest::UnansweredDiskRequestFails() {
    const Ran ran = Run(QString(kNotes) + QStringLiteral("person new_note {\"folder\":\"notes\"}\n"
                                                         "expect sent disk create_note as $n\n"
                                                         "expect sent disk open_note as $o\n"
                                                         "expect pending=2\n"));
    QVERIFY(!ran.result.Ok());
    QCOMPARE(ran.result.failed, 1);
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 8 every disk request is answered"),
                 QStringLiteral("create_note d2, open_note d3")),
             qPrintable(Dump(ran)));
}

void DriveTest::NewNoteKeysAndTexts() {
    const QString script = QStringLiteral(
        "system notes_start\n"
        "expect sent disk scan as $scan\n"
        "disk {\"id\":\"$scan\",\"ok\":true,\"changed\":true,\"items\":[{\"key\":\"notes\",\"kind\":\"folder\",\"container\":true},"
        "{\"key\":\"trash\",\"kind\":\"folder\",\"container\":true},"
        "{\"key\":\"trash/20261014-120000-0001.md\",\"parent\":\"trash\",\"kind\":\"note\",\"id\":\"20261014-120000-0001\"}],"
        "\"garbage\":{}}\n"
        "person new_note\n"
        "expect sent disk create_note as $c\n"
        "expect sent disk open_note as $o\n"
        "expect open=notes/20261014-120000-0002.md active=notes/20261014-120000-0002.md loading=notes/20261014-120000-0002.md\n"
        "disk {\"id\":\"$c\",\"ok\":true}\n"
        "disk {\"id\":\"$o\",\"ok\":true,\"key\":\"notes/20261014-120000-0002.md\",\"text\":\"secret-note-text\"}\n"
        "expect loading=none texts=1 pending=0\n"
        "person new_note\n"
        "expect sent disk create_note as $c2\n"
        "expect sent disk open_note as $o2\n"
        "expect active=notes/20261014-120000-0003.md texts=1\n"
        "disk {\"id\":\"$c2\",\"ok\":false,\"error\":\"taken\"}\n"
        "disk {\"id\":\"$o2\",\"ok\":false,\"error\":\"not_found\"}\n"
        "expect open=notes/20261014-120000-0002.md disk-error=taken texts=1 pending=0\n");
    const Ran ran = Run(script);
    QVERIFY2(ran.result.Ok(), qPrintable(Dump(ran)));
    QVERIFY(Has(ran.lines, QStringLiteral("9 text notes/20261014-120000-0002.md"), QString()));
    QVERIFY(!Dump(ran).contains(QStringLiteral("secret-note-text")));
}

void DriveTest::DiskReplyOkAndCodeAreChecked() {
    const Ran notBool = Run(Replace(kNotes, QStringLiteral("\"ok\":true,\"changed\":true"),
                                    QStringLiteral("\"ok\":\"yes\",\"changed\":true")));
    QVERIFY2(Has(notBool.lines, QStringLiteral("FAIL 3 the disk reply's ok is true or false"), QString()),
             qPrintable(Dump(notBool)));
    const Ran badCode = Run(QStringLiteral("system notes_start\n"
                                           "expect sent disk scan as $scan\n"
                                           "disk {\"id\":\"$scan\",\"ok\":false,\"error\":\"bogus\"}\n"
                                           "expect pending=0\n"));
    QVERIFY(!badCode.result.Ok());
    QVERIFY2(Has(badCode.lines, QStringLiteral("FAIL 3 the disk refusal's error is a known code"),
                 QStringLiteral("bogus is no code")),
             qPrintable(Dump(badCode)));
}

void DriveTest::NotesKeys() {
    const QString good = QString(kNotes) + QStringLiteral("expect open=none disk-error=none sort=notes:modified:desc "
                                                          "imported=0 gone=0 trash=0 garbage=0 drafts=0 "
                                                          "read-only=0 loading=none active=none texts=0 tree-rev=1 "
                                                          "trash-old=no sort=trash:modified:desc\n");
    QVERIFY2(Run(good).result.Ok(), qPrintable(Dump(Run(good))));
    const Ran open = Run(QString(kNotes) + QStringLiteral("expect open=notes/x.md\n"));
    QVERIFY2(Has(open.lines, QStringLiteral("FAIL 5 open=notes/x.md"), QStringLiteral(": none")), qPrintable(Dump(open)));
    const Ran sort = Run(QString(kNotes) + QStringLiteral("expect sort=notes:name:asc\n"));
    QVERIFY2(Has(sort.lines, QStringLiteral("FAIL 5 sort=notes:name:asc"), QStringLiteral(": notes:modified:desc")),
             qPrintable(Dump(sort)));
    const Ran count = Run(QString(kNotes) + QStringLiteral("expect notes=2\n"));
    QVERIFY2(Has(count.lines, QStringLiteral("FAIL 5 notes=2"), QStringLiteral(": 1")), qPrintable(Dump(count)));
    for (const QString& bad : {QStringLiteral("expect notes=x"), QStringLiteral("expect sort=notes"),
                               QStringLiteral("expect open="), QStringLiteral("expect disk-error="),
                               QStringLiteral("expect loading="), QStringLiteral("expect active="),
                               QStringLiteral("expect texts=x"), QStringLiteral("expect tree-rev=x"),
                               QStringLiteral("expect trash-old=maybe"),
                               QStringLiteral("disk {not json"), QStringLiteral("request disk no_such_request"),
                               QStringLiteral("expect sent disk no_such_request")}) {
        const Ran ran = Run(QStringLiteral("system notes_start\n") + bad + QStringLiteral("\nexpect notes=0\n"));
        QCOMPARE(ran.result.parseErrors, 1);
        QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 2 the line parses"), QString()), qPrintable(Dump(ran)));
    }
}

void DriveTest::DiskRepliesComeAfterFileQuit() {
    const QString exit = QStringLiteral(
        "keeper {\"event\":\"started\",\"first_run\":false,\"vault_exists\":true,\"mode\":\"hard-lock\"}\n"  
        "system notes_start\n"                                                                               
        "expect sent disk scan as $scan\n"                                                                   
        "person file_quit\n"                                                                                 
        "expect sent keeper lock as $lock\n"                                                                 
        "keeper {\"id\":\"$lock\",\"ok\":true,\"mode\":\"hard-lock\"}\n"                                     
        "disk {\"id\":\"$scan\",\"ok\":true,\"changed\":true,\"items\":[{\"path\":\"notes\",\"kind\":\"folder\",\"container\":true}]}\n"  
        "expect pending=0\n");                                                                               
    const Ran ran = Run(exit);
    QVERIFY2(ran.result.Ok(), qPrintable(Dump(ran)));
    const Ran timer = Run(exit + QStringLiteral("system notes_scan_timer\n"));
    QVERIFY2(Has(timer.lines, QStringLiteral("FAIL 9 File, Quit is the last action"), QStringLiteral("line 4")),
             qPrintable(Dump(timer)));
}

void DriveTest::ReplyForgottenAtTheMessengerIsAccepted() {
    const Ran ran = Run(kScanAtTheMessenger);
    QVERIFY2(ran.result.Ok(), qPrintable(Dump(ran)));
    const Ran twice = Run(QString(kScanAtTheMessenger) +
                          QStringLiteral("disk {\"id\":\"$s\",\"ok\":true,\"changed\":false}\nexpect notes=0\n"));
    QVERIFY(!twice.result.Ok());
    QVERIFY2(Has(twice.lines, QStringLiteral("FAIL 19 $s is pending before its reply"), QStringLiteral("not pending")),
             qPrintable(Dump(twice)));
}

void DriveTest::StartedIsFirstOnceAndLocked() {
    QVERIFY2(Run(kToMessenger).result.Ok(), qPrintable(Dump(Run(kToMessenger))));
    const Ran lie4 = Run(QString(kToMessenger) +
                         QStringLiteral("keeper {\"event\":\"started\",\"first_run\":false,\"vault_exists\":true,"
                                        "\"mode\":\"unlocked\"}\n"
                                        "expect screen=messenger\n"
                                        "keeper {\"event\":\"mode_changed\",\"mode\":\"unlocked\",\"reason\":\"person\"}\n"
                                        "expect mode=unlocked\n"));
    QVERIFY(!lie4.result.Ok());
    QVERIFY2(Has(lie4.lines, QStringLiteral("FAIL 15 started is the keeper's first line, once"), QString()),
             qPrintable(Dump(lie4)));
    QVERIFY2(Has(lie4.lines, QStringLiteral("FAIL 15 the keeper starts at hard-lock or safe-lock"),
                 QStringLiteral("started at unlocked")),
             qPrintable(Dump(lie4)));
    const Ran lie7 = Run(QStringLiteral("system arm_keys\n"
                                        "expect screen=cover mode=none\n"
                                        "keeper {\"event\":\"mode_changed\",\"mode\":\"hard-lock\",\"reason\":\"panic\"}\n"
                                        "keeper {\"event\":\"mode_changed\",\"mode\":\"hard-lock\",\"reason\":\"panic\"}\n"
                                        "system arm_keys\n"
                                        "expect screen=armed\n"));
    QVERIFY(!lie7.result.Ok());
    QVERIFY2(Has(lie7.lines, QStringLiteral("FAIL 3 the keeper's first line is started"),
                 QStringLiteral("mode_changed came first")),
             qPrintable(Dump(lie7)));
    QString safe = kToMessenger;
    safe.replace(QStringLiteral("\"mode\":\"hard-lock\"}"), QStringLiteral("\"mode\":\"safe-lock\"}"));
    QVERIFY2(Run(safe).result.Ok(), qPrintable(Dump(Run(safe))));
}

void DriveTest::ReplyModeIsTheKeepersMode() {
    const QString tail = QStringLiteral("system triple_escape\n"
                                        "expect sent keeper panic as $x\n"
                                        "keeper {\"id\":\"$x\",\"ok\":true,\"mode\":\"soft-lock\"}\n"
                                        "expect screen=cover\n");
    const Ran lie1 = Run(QString(kToMessenger) + tail);
    QVERIFY(!lie1.result.Ok());
    QVERIFY2(Has(lie1.lines, QStringLiteral("FAIL 17 the reply's mode is the mode the keeper reported"),
                 QStringLiteral("soft-lock; the keeper reported unlocked")),
             qPrintable(Dump(lie1)));
    QString real = tail;
    real.replace(QStringLiteral("keeper {\"id\":\"$x\",\"ok\":true,\"mode\":\"soft-lock\"}\n"),
                 QStringLiteral("keeper {\"event\":\"mode_changed\",\"mode\":\"safe-lock\",\"reason\":\"panic\"}\n"
                                "keeper {\"id\":\"$x\",\"ok\":true,\"mode\":\"safe-lock\"}\n"));
    const Ran good = Run(QString(kToMessenger) + real);
    QVERIFY2(good.result.Ok(), qPrintable(Dump(good)));
}

void DriveTest::UnlockReplyComesAtUnlockedWithHaomasAddress() {
    const Ran lie3 = Run(Replace(kToMessenger,
                                 QStringLiteral("keeper {\"event\":\"mode_changed\",\"mode\":\"unlocked\",\"reason\":"
                                                "\"person\"}\n"),
                                 QStringLiteral("# no mode_changed\n")));
    QVERIFY(!lie3.result.Ok());
    QVERIFY2(Has(lie3.lines, QStringLiteral("FAIL 12 an ok unlock reply comes at unlocked"),
                 QStringLiteral("the keeper reported hard-lock")),
             qPrintable(Dump(lie3)));
    const Ran bare = Run(Replace(kToMessenger, QStringLiteral(",\"token_path\":\"t\""), QString()));
    QVERIFY(!bare.result.Ok());
    QVERIFY2(Has(bare.lines, QStringLiteral("FAIL 12 an ok unlock reply carries api_addr, cert_path and token_path"),
                 QStringLiteral("no token_path")),
             qPrintable(Dump(bare)));
}

void DriveTest::ModeChangedFitsItsReason() {
    const Ran same = Run(QStringLiteral(
        "keeper {\"event\":\"started\",\"first_run\":false,\"vault_exists\":true,\"mode\":\"hard-lock\"}\n"
        "keeper {\"event\":\"mode_changed\",\"mode\":\"hard-lock\",\"reason\":\"panic\"}\n"
        "expect mode=hard-lock\n"));
    QVERIFY(!same.result.Ok());
    QVERIFY2(Has(same.lines, QStringLiteral("FAIL 2 mode_changed changes the mode"),
                 QStringLiteral("the keeper is at hard-lock already")),
             qPrintable(Dump(same)));
    const QString softPanic = QString(kToMessenger) +
                              QStringLiteral("system triple_escape\n"
                                             "expect sent keeper panic as $x\n"
                                             "keeper {\"event\":\"mode_changed\",\"mode\":\"soft-lock\",\"reason\":\"panic\"}\n"
                                             "keeper {\"id\":\"$x\",\"ok\":true,\"mode\":\"soft-lock\"}\n"
                                             "expect screen=cover\n");
    const Ran soft = Run(softPanic);
    QVERIFY2(soft.result.Ok(), qPrintable(Dump(soft)));
    const Ran lower = Run(softPanic + QStringLiteral("system triple_escape\n"
                                                     "expect sent keeper panic as $y\n"
                                                     "keeper {\"event\":\"mode_changed\",\"mode\":\"unlocked\","
                                                     "\"reason\":\"panic\"}\n"));
    QVERIFY(!lower.result.Ok());
    QVERIFY2(Has(lower.lines, QStringLiteral("FAIL 22 mode_changed soft-lock -> unlocked fits its reason panic"),
                 QStringLiteral("the keeper never sends it")),
             qPrintable(Dump(lower)));
    const Ran idle = Run(QString(kToMessenger) +
                         QStringLiteral("keeper {\"event\":\"mode_changed\",\"mode\":\"safe-lock\",\"reason\":\"idle\"}\n"
                                        "keeper {\"event\":\"mode_changed\",\"mode\":\"unlocked\",\"reason\":\"idle\"}\n"
                                        "expect screen=cover\n"));
    QVERIFY(!idle.result.Ok());
    QVERIFY2(Has(idle.lines, QStringLiteral("FAIL 16 mode_changed safe-lock -> unlocked fits its reason idle"),
                 QStringLiteral("the keeper never sends it")),
             qPrintable(Dump(idle)));
}

constexpr QLatin1StringView kDaemonFailed{
    "keeper {\"event\":\"started\",\"first_run\":false,\"vault_exists\":true,\"mode\":\"hard-lock\"}\n"  
    "system arm_keys\n"                                                                                  
    "person submit_unlock_pin\n"                                                                         
    "request keeper check_pin {\"pin\":\"0000\"}\n"                                                      
    "expect sent keeper check_pin as $p\n"                                                               
    "keeper {\"id\":\"$p\",\"ok\":true,\"match\":true}\n"                                                
    "person submit_passphrase\n"                                                                         
    "request keeper unlock {\"passphrase\":\"right\"}\n"                                                 
    "expect sent keeper unlock as $u\n"                                                                  
    "keeper {\"event\":\"mode_changed\",\"mode\":\"safe-lock\",\"reason\":\"daemon_failed\"}\n"          
    "keeper {\"id\":\"$u\",\"ok\":false,\"code\":\"daemon_failed\"}\n"                                   
    "expect screen=passphrase_window mode=safe-lock refused=daemon_failed\n"};                           

void DriveTest::ModeChangeIsFollowedByItsReply() {
    QVERIFY2(Run(kDaemonFailed).result.Ok(), qPrintable(Dump(Run(kDaemonFailed))));
    const Ran wrongCode = Run(Replace(kDaemonFailed, QStringLiteral("\"code\":\"daemon_failed\"}"),
                                      QStringLiteral("\"code\":\"vault_failed\"}")));
    QVERIFY(!wrongCode.result.Ok());
    QVERIFY2(Has(wrongCode.lines, QStringLiteral("FAIL 11 the mode_changed at line 10 is followed by unlock's refusal"),
                 QStringLiteral("another reply came")),
             qPrintable(Dump(wrongCode)));
    const Ran uncaused = Run(QStringLiteral(
        "keeper {\"event\":\"started\",\"first_run\":false,\"vault_exists\":true,\"mode\":\"hard-lock\"}\n"
        "keeper {\"event\":\"mode_changed\",\"mode\":\"unlocked\",\"reason\":\"person\"}\n"
        "expect mode=unlocked\n"));
    QVERIFY(!uncaused.result.Ok());
    QVERIFY2(Has(uncaused.lines,
                 QStringLiteral("FAIL 2 mode_changed unlocked with reason person comes from the request unlock"),
                 QStringLiteral("no keeper request waits")),
             qPrintable(Dump(uncaused)));
    const Ran apart = Run(Replace(kToMessenger, QStringLiteral("\"reason\":\"person\"}\n"),
                                  QStringLiteral("\"reason\":\"person\"}\n"
                                                 "keeper {\"event\":\"daemon_died\",\"name\":\"haoma\"}\n")));
    QVERIFY(!apart.result.Ok());
    QVERIFY2(Has(apart.lines, QStringLiteral("FAIL 11 the mode_changed at line 10 is followed by unlock's ok reply"),
                 QStringLiteral("daemon_died came")),
             qPrintable(Dump(apart)));
    const Ran dg = Run(QString(kLieDg));
    QVERIFY(!dg.result.Ok());
    QVERIFY2(Has(dg.lines,
                 QStringLiteral("FAIL 28 mode_changed unlocked with reason person comes from the request check_pin"),
                 QStringLiteral("no keeper request waits")),
             qPrintable(Dump(dg)));
    const Ran gone = Run(Replace(kDaemonFailed, QStringLiteral("keeper {\"id\":\"$u\",\"ok\":false,\"code\":\"daemon_failed\"}\n"),
                                 QStringLiteral("system keeper_gone\n")));
    QVERIFY(!Has(gone.lines, QStringLiteral("FAIL"), QStringLiteral("is followed by")));
}

void DriveTest::PinMatchAtSoftLockComesUnlocked() {
    const Ran ran = Run(LieF());
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 23 a PIN match at soft-lock comes after mode_changed unlocked"),
                 QStringLiteral("the keeper reported soft-lock")),
             qPrintable(Dump(ran)));
}

void DriveTest::RepliesFitTheirMode() {
    const Ran dg = Run(QString(kLieDg));
    QVERIFY2(Has(dg.lines, QStringLiteral("FAIL 19 after the first unlock an idle reply is never unlocked"),
                 QStringLiteral(": unlocked")),
             qPrintable(Dump(dg)));
    QVERIFY2(Has(dg.lines, QStringLiteral("FAIL 27 an ok read_settings reply comes at unlocked"),
                 QStringLiteral("the keeper reported soft-lock")),
             qPrintable(Dump(dg)));
    const Ran early = Run(Replace(kTwoIdles, QStringLiteral("keeper {\"id\":\"$a\""),
                                  QStringLiteral("keeper {\"event\":\"mode_changed\",\"mode\":\"soft-lock\",\"reason\":"
                                                 "\"idle\"}\nkeeper {\"id\":\"$a\"")));
    QVERIFY2(Has(early.lines, QStringLiteral("FAIL 6 before the first unlock idle keeps the mode"), QString()),
             qPrintable(Dump(early)));
    const QString panicSoft = QString(kToMessenger) +
                              QStringLiteral("system idle_timer\n"
                                             "expect sent keeper idle as $i\n"
                                             "keeper {\"event\":\"mode_changed\",\"mode\":\"soft-lock\",\"reason\":\"idle\"}\n"
                                             "keeper {\"id\":\"$i\",\"ok\":true,\"mode\":\"soft-lock\"}\n"
                                             "system triple_escape\n"
                                             "expect sent keeper panic as $x\n"
                                             "keeper {\"id\":\"$x\",\"ok\":true,\"mode\":\"soft-lock\"}\n"
                                             "expect mode=soft-lock\n");
    const Ran unknown = Run(panicSoft);
    QVERIFY2(unknown.result.Ok(), qPrintable(Dump(unknown)));
    const QString noFields = QStringLiteral("\"fields\":{}");
    QString none = panicSoft;
    none.replace(noFields, QStringLiteral("\"fields\":{\"panic_action\":\"\"}"));
    const Ran noAction = Run(none);
    QVERIFY2(noAction.result.Ok(), qPrintable(Dump(noAction)));
    QString safe = panicSoft;
    safe.replace(noFields, QStringLiteral("\"fields\":{\"panic_action\":\"safe-lock\"}"));
    const Ran panic = Run(safe);
    QVERIFY2(Has(panic.lines, QStringLiteral("FAIL 21 panic locks to safe-lock"), QStringLiteral(": soft-lock")),
             qPrintable(Dump(panic)));
    const Ran open = Run(QString(kToMessenger) + QStringLiteral("system triple_escape\n"
                                                                "expect sent keeper panic as $x\n"
                                                                "keeper {\"id\":\"$x\",\"ok\":true,\"mode\":\"unlocked\"}\n"));
    QVERIFY2(Has(open.lines, QStringLiteral("FAIL 17 an ok panic reply is never unlocked"), QStringLiteral(": unlocked")),
             qPrintable(Dump(open)));
    const QString twice = QString(kToMessenger) +
                          QStringLiteral("system idle_timer\n"
                                         "expect sent keeper idle as $i\n"
                                         "keeper {\"event\":\"mode_changed\",\"mode\":\"soft-lock\",\"reason\":\"idle\"}\n"
                                         "keeper {\"id\":\"$i\",\"ok\":true,\"mode\":\"soft-lock\"}\n"
                                         "system arm_keys\n"
                                         "person submit_unlock_pin\n"
                                         "request keeper check_pin {\"pin\":\"0000\"}\n"
                                         "expect sent keeper check_pin as $q\n"
                                         "keeper {\"event\":\"mode_changed\",\"mode\":\"unlocked\",\"reason\":\"person\"}\n"
                                         "expect sent keeper read_settings as $read2\n"
                                         "keeper {\"id\":\"$q\",\"ok\":true,\"match\":true}\n"
                                         "keeper {\"id\":\"$read2\",\"ok\":true,\"pin_set\":true,\"fields\":{}}\n"
                                         "system idle_timer\n"
                                         "expect sent keeper idle as $j\n"
                                         "keeper {\"event\":\"mode_changed\",\"mode\":\"safe-lock\",\"reason\":\"idle\"}\n"
                                         "keeper {\"id\":\"$j\",\"ok\":true,\"mode\":\"safe-lock\"}\n"
                                         "expect mode=safe-lock\n");
    const Ran changed = Run(twice);
    QVERIFY2(Has(changed.lines, QStringLiteral("FAIL 29 the idle action is the same for the whole keeper life"),
                 QStringLiteral("soft-lock, then safe-lock")),
             qPrintable(Dump(changed)));
    QString written = twice;
    written.replace(QStringLiteral("system idle_timer\nexpect sent keeper idle as $j\n"),
                    QStringLiteral("request keeper write_settings {\"fields\":{\"idle_action\":\"safe-lock\"}}\n"
                                   "expect sent keeper write_settings as $w\n"
                                   "keeper {\"id\":\"$w\",\"ok\":true,\"fields\":{\"idle_action\":\"safe-lock\","
                                   "\"panic_action\":\"safe-lock\"}}\n"
                                   "system idle_timer\nexpect sent keeper idle as $j\n"));
    const Ran ok = Run(written);
    QVERIFY2(ok.result.Ok(), qPrintable(Dump(ok)));
}

void DriveTest::ThirdMissAtSoftLockLocks() {
    const Ran ran = Run(LieH());
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines,
                 QStringLiteral("FAIL 33 the third wrong PIN at soft-lock comes after mode_changed safe-lock pin_attempts"),
                 QString()),
             qPrintable(Dump(ran)));
    QString early = LieH();
    early.replace(QStringLiteral("expect sent keeper check_pin as $p2\nkeeper {\"id\":\"$p2\",\"ok\":true,\"match\":false}"),
                  QStringLiteral("expect sent keeper check_pin as $p2\n"
                                 "keeper {\"event\":\"mode_changed\",\"mode\":\"safe-lock\",\"reason\":\"pin_attempts\"}\n"
                                 "keeper {\"id\":\"$p2\",\"ok\":true,\"match\":false}"));
    const Ran once = Run(early);
    QVERIFY2(Has(once.lines, QStringLiteral("FAIL 28 pin_attempts comes with the third wrong PIN at soft-lock"),
                 QStringLiteral("1 wrong PINs came before it")),
             qPrintable(Dump(once)));
}

void DriveTest::FileQuitLetsTheKeeperFinish() {
    const Ran ran = Run(QString(kToMessenger) +
                        QStringLiteral("person file_quit\n"
                                       "expect sent keeper lock as $lock\n"
                                       "haoma @timeline-event.text-outbound-read\n"
                                       "keeper {\"event\":\"mode_changed\",\"mode\":\"hard-lock\",\"reason\":\"person\"}\n"
                                       "system keeper_gone\n"
                                       "expect mode=none rows=0\n"));
    QVERIFY2(!Has(ran.lines, QStringLiteral("FAIL"), QStringLiteral("File, Quit is the last action")),
             qPrintable(Dump(ran)));
    QVERIFY2(ran.result.Ok(), qPrintable(Dump(ran)));
}

void DriveTest::DeadlinePassedRightAfterItsSafeLock() {
    const Ran ran = Run(Replace(kPinCheck, QStringLiteral("{\"id\":\"$pin\",\"ok\":true,\"match\":true}"),
                                QStringLiteral("{\"id\":\"$pin\",\"ok\":false,\"code\":\"deadline_passed\"}")));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 8 deadline_passed comes right after the deadline's mode_changed"),
                 QString()),
             qPrintable(Dump(ran)));

    const Ran late = Run(QStringLiteral(
        "keeper {\"event\":\"started\",\"first_run\":false,\"vault_exists\":true,\"mode\":\"hard-lock\"}\n"
        "system arm_keys\n"
        "person submit_unlock_pin\n"
        "request keeper check_pin {\"pin\":\"0000\"}\n"
        "expect sent keeper check_pin as $pin1\n"
        "keeper {\"id\":\"$pin1\",\"ok\":true,\"match\":true}\n"
        "person submit_passphrase\n"
        "request keeper unlock {\"passphrase\":\"right\"}\n"
        "expect sent keeper unlock as $unlock1\n"
        "keeper {\"event\":\"mode_changed\",\"mode\":\"unlocked\",\"reason\":\"person\"}\n"
        "expect sent keeper read_settings as $read1\n"
        "keeper {\"id\":\"$unlock1\",\"ok\":true,\"api_addr\":\"127.0.0.1:4100\",\"cert_path\":\"c\",\"token_path\":\"t\"}\n"
        "keeper {\"id\":\"$read1\",\"ok\":true,\"pin_set\":true,\"fields\":{}}\n"
        "system idle_timer\n"
        "expect sent keeper idle as $idle1\n"
        "keeper {\"event\":\"mode_changed\",\"mode\":\"soft-lock\",\"reason\":\"idle\"}\n"
        "keeper {\"id\":\"$idle1\",\"ok\":true,\"mode\":\"soft-lock\"}\n"
        "system arm_keys\n"
        "person submit_unlock_pin\n"
        "request keeper check_pin {\"pin\":\"0000\"}\n"
        "expect sent keeper check_pin as $pin2\n"
        "keeper {\"event\":\"mode_changed\",\"mode\":\"safe-lock\",\"reason\":\"daemon_failed\"}\n"
        "keeper {\"id\":\"$pin2\",\"ok\":false,\"code\":\"deadline_passed\"}\n"
        "expect mode=safe-lock screen=cover\n"
        "expect nothing-sent\n"));
    QVERIFY2(late.result.Ok(), qPrintable(Dump(late)));
}

void DriveTest::NoScreenSendsIdleLockOrPanic() {
    const Ran lie2 = Run(QString(kToMessenger) +
                         QStringLiteral("request keeper panic\n"
                                        "expect screen=messenger\n"));
    QVERIFY(!lie2.result.Ok());
    QVERIFY2(Has(lie2.lines, QStringLiteral("FAIL 15 request keeper panic comes only from an action"), QString()),
             qPrintable(Dump(lie2)));
    QVERIFY(!Dump(lie2).contains(QStringLiteral("out keeper panic")));
}

void DriveTest::FileQuitIsTheLastAction() {
    const QString exit = QStringLiteral("person file_quit\n"
                                        "expect sent keeper lock as $lock\n"
                                        "keeper {\"event\":\"mode_changed\",\"mode\":\"hard-lock\",\"reason\":\"person\"}\n"
                                        "keeper {\"id\":\"$lock\",\"ok\":true,\"mode\":\"hard-lock\"}\n"
                                        "expect mode=hard-lock\n");
    const Ran good = Run(QString(kToMessenger) + exit);
    QVERIFY2(good.result.Ok(), qPrintable(Dump(good)));
    const Ran ran = Run(QString(kToMessenger) + exit + QStringLiteral("system arm_keys\n"));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 20 File, Quit is the last action"),
                 QStringLiteral("File, Quit came at line 15")),
             qPrintable(Dump(ran)));
}

void DriveTest::SoftLockedFieldIsChecked() {
    const QString yes = Replace(kUnlockAndIdle, QStringLiteral("expect sent haoma client_lock_state\n"),
                                QStringLiteral("expect sent haoma client_lock_state soft_locked=yes\n"));
    QVERIFY2(Run(yes).result.Ok(), qPrintable(Dump(Run(yes))));
    const Ran ran = Run(Replace(kUnlockAndIdle, QStringLiteral("expect sent haoma client_lock_state\n"),
                                QStringLiteral("expect sent haoma client_lock_state soft_locked=no\n")));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 20 sent haoma client_lock_state soft_locked=no"),
                 QStringLiteral(": soft_locked=yes")),
             qPrintable(Dump(ran)));
    QCOMPARE(Run(QStringLiteral("expect sent keeper idle soft_locked=no\n")).result.parseErrors, 1);
}

void DriveTest::ThemeAndZoomKeys() {
    const QString text = QStringLiteral("expect theme=none zoom=1\n"
                                        "person choose_theme {\"theme\":\"dark\"}\n"
                                        "person change_zoom {\"zoom\":1.25}\n"
                                        "expect theme=dark zoom=1.25\n");
    QVERIFY2(Run(text).result.Ok(), qPrintable(Dump(Run(text))));
    const Ran ran = Run(text + QStringLiteral("expect zoom=1.5\n"));
    QVERIFY(Has(ran.lines, QStringLiteral("FAIL 5 zoom=1.5"), QStringLiteral(": 1.25")));
}

void DriveTest::GoodScenariosPass() {
    for (const QLatin1StringView text : {kPinCheck, kTwoIdles, kUnlockAndIdle}) {
        const Ran ran = Run(text);
        QVERIFY2(ran.result.Ok(), qPrintable(Dump(ran)));
        QVERIFY(ran.result.passed > 0);
        QCOMPARE(ran.result.failed, 0);
        QVERIFY(ran.lines.last() == QStringLiteral("RESULT PASS"));
    }
    const Ran welcome = Run(QStringLiteral("system haoma_connection_made\n"
                                           "expect sent haoma hello as $hello\n"
                                           "haoma @welcome $hello\n"
                                           "expect sent haoma subscribe\n"
                                           "expect sent haoma list_peers\n"
                                           "expect sent haoma list_chats\n"
                                           "expect sent haoma system_info\n"
                                           "expect sent haoma list_inherited_contacts\n"
                                           "expect sent haoma invitations_list\n"
                                           "expect sent haoma external_probe_burst\n"
                                           "expect sent haoma devicelinks_list\n"
                                           "expect sent haoma get_destroy_pin\n"
                                           "expect sent haoma client_focus\n"
                                           "expect nothing-sent\n"
                                           "expect haoma=up pending=9\n"));
    QVERIFY2(welcome.result.Ok(), qPrintable(Dump(welcome)));
    const Ran error = Run(QStringLiteral("system haoma_connection_made\n"
                                         "expect sent haoma hello as $hello\n"
                                         "haoma {\"type\":\"system.error\",\"id\":\"$hello\",\"payload\":{\"code\":\"bad_frame\"}}\n"
                                         "expect pending=0\n"));
    QVERIFY2(error.result.Ok(), qPrintable(Dump(error)));
}

void DriveTest::UnknownLabelFails() {
    const Ran ran = Run(Replace(kPinCheck, QStringLiteral("\"id\":\"$pin\""), QStringLiteral("\"id\":\"$nope\"")));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 8 $nope is bound"), QStringLiteral("no line before binds it")),
             qPrintable(Dump(ran)));
}

void DriveTest::LiteralIdFails() {
    const Ran ran = Run(Replace(kPinCheck, QStringLiteral("\"id\":\"$pin\""), QStringLiteral("\"id\":\"k-1\"")));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 8 the keeper line's id is a $label"), QStringLiteral("a literal id")),
             qPrintable(Dump(ran)));
}

void DriveTest::OutOfOrderKeeperReplyFails() {
    QString text = kTwoIdles;
    text.replace(QStringLiteral("{\"id\":\"$a\""), QStringLiteral("{\"id\":\"$x\""));
    text.replace(QStringLiteral("{\"id\":\"$b\""), QStringLiteral("{\"id\":\"$a\""));
    text.replace(QStringLiteral("{\"id\":\"$x\""), QStringLiteral("{\"id\":\"$b\""));
    const Ran ran = Run(text);
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 6 $b answers the oldest keeper request"),
                 QStringLiteral("$b is k-2; the oldest is k-1")),
             qPrintable(Dump(ran)));
}

void DriveTest::KeeperLineWithNoEventAndNoIdFails() {
    const Ran ran = Run(Replace(kTwoIdles, QStringLiteral("{\"id\":\"$a\",\"ok\":true"), QStringLiteral("{\"ok\":true")));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 6 the keeper line has an event or an id"),
                 QStringLiteral("it has neither")),
             qPrintable(Dump(ran)));
}

void DriveTest::UnansweredKeeperRequestFails() {
    const Ran ran = Run(Replace(kTwoIdles, QStringLiteral("keeper {\"id\":\"$b\",\"ok\":true,\"mode\":\"hard-lock\"}\n"),
                                QStringLiteral("# no answer\n")));
    QVERIFY(!ran.result.Ok());
    QCOMPARE(ran.result.failed, 2);  
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 8 every keeper request is answered"), QStringLiteral("idle k-2")),
             qPrintable(Dump(ran)));
    const Ran gone = Run(Replace(kTwoIdles, QStringLiteral("keeper {\"id\":\"$b\",\"ok\":true,\"mode\":\"hard-lock\"}\n"),
                                 QStringLiteral("system keeper_gone\n")));
    QVERIFY2(gone.result.Ok(), qPrintable(Dump(gone)));
}

void DriveTest::WrongNameInExpectSentFails() {
    const Ran ran = Run(Replace(kTwoIdles, QStringLiteral("expect sent keeper idle as $b"),
                                QStringLiteral("expect sent keeper lock as $b")));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 5 sent keeper lock as $b"), QStringLiteral("keeper idle was sent")),
             qPrintable(Dump(ran)));
}

void DriveTest::WrongScreenInExpectSentFails() {
    const Ran ran = Run(Replace(kPinCheck, QStringLiteral("screen=cover\n"), QStringLiteral("screen=armed\n")));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 6 sent keeper check_pin"), QStringLiteral("sent on cover")),
             qPrintable(Dump(ran)));
}

void DriveTest::UncheckedRequestAtTheEndFails() {
    const Ran ran = Run(Replace(kTwoIdles, QStringLiteral("expect pending=0 screen=cover\n"),
                                QStringLiteral("expect pending=0 screen=cover\nsystem idle_timer\n")));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 9 every request is checked by expect sent"),
                 QStringLiteral("keeper idle")),
             qPrintable(Dump(ran)));
}

void DriveTest::NoCheckFails() {
    const Ran ran = Run(QStringLiteral("system arm_keys\n"));
    QVERIFY(!ran.result.Ok());
    QCOMPARE(ran.result.events, 1);
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 1 the scenario checks something"), QStringLiteral("no expect line")),
             qPrintable(Dump(ran)));
    QCOMPARE(ran.lines.last(), QStringLiteral("RESULT FAIL"));
}

void DriveTest::RequestNotRightAfterItsActionFails() {
    const Ran ran = Run(Replace(kPinCheck, QStringLiteral("person submit_unlock_pin\n"),
                                QStringLiteral("person submit_unlock_pin\nsystem arm_keys\n")));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 6 request keeper check_pin right after person submit_unlock_pin"),
                 QStringLiteral("line 5 is the event before it")),
             qPrintable(Dump(ran)));
}

void DriveTest::ActionThatDidNotMoveTheScreenFails() {
    const Ran ran = Run(Replace(kPinCheck, QStringLiteral("system arm_keys\n"), QStringLiteral("# not armed\n")));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 5 request keeper check_pin right after person submit_unlock_pin moved"),
                 QStringLiteral("line 4 did not move the screen")),
             qPrintable(Dump(ran)));
}

void DriveTest::LabelOnARequestWithNoReplyFails() {
    const Ran ran = Run(Replace(kUnlockAndIdle, QStringLiteral("haoma client_lock_state\n"),
                                QStringLiteral("haoma client_lock_state as $state\n")));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 20 sent haoma client_lock_state as $state"),
                 QStringLiteral("it has no id")),
             qPrintable(Dump(ran)));
}

void DriveTest::StaleThatIsNotStaleFails() {
    const Ran ran = Run(Replace(kPinCheck, QStringLiteral("as $pin screen=cover\n"),
                                QStringLiteral("as $pin screen=cover\nexpect stale $pin\n")));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 7 stale $pin"), QStringLiteral("is still waited for")),
             qPrintable(Dump(ran)));
    const Ran panic = Run(Replace(kPinCheck, QStringLiteral("as $pin screen=cover\n"),
                                  QStringLiteral("as $pin screen=cover\nsystem triple_escape\nexpect sent keeper panic "
                                                 "as $panic\nexpect stale $pin\n")));
    QVERIFY2(Has(panic.lines, QStringLiteral("PASS 9 stale $pin"), QString()), qPrintable(Dump(panic)));
}

void DriveTest::ReplyToNothingPendingFails() {
    const Ran ran = Run(Replace(kPinCheck, QStringLiteral("keeper {\"id\":\"$pin\""),
                                QStringLiteral("system keeper_gone\nkeeper {\"id\":\"$pin\"")));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 9 $pin is pending before its reply"), QStringLiteral("not pending")),
             qPrintable(Dump(ran)));
}

void DriveTest::HaomaReplyOfAnotherRequestFails() {
    const Ran ran = Run(QStringLiteral("system haoma_connection_made\n"
                                       "expect sent haoma hello as $hello\n"
                                       "haoma @peers-listed $hello\n"
                                       "expect haoma=up\n"));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 3 $hello answers its request"),
                 QStringLiteral("peers_listed does not answer hello")),
             qPrintable(Dump(ran)));
}

void DriveTest::FixtureReplyWithoutLabelFails() {
    const Ran ran = Run(QStringLiteral("system haoma_connection_made\n"
                                       "expect sent haoma hello as $hello\n"
                                       "haoma @welcome\n"
                                       "expect haoma=up\n"));
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 3 fixture welcome is a push or has a $label"),
                 QStringLiteral("it is a reply and has no $label")),
             qPrintable(Dump(ran)));
    const Ran missing = Run(QStringLiteral("haoma @no-such-frame\nexpect haoma=down\n"));
    QVERIFY(Has(missing.lines, QStringLiteral("FAIL 1 fixture no-such-frame is read"), QString()));
}

void DriveTest::LineThatDoesNotParseRunsNothing() {
    for (const QString& bad :
         {QStringLiteral("frobnicate now"), QStringLiteral("expect colour=blue"), QStringLiteral("expect screen=nowhere"),
          QStringLiteral("system no_such_event"), QStringLiteral("request keeper no_such_verb"),
          QStringLiteral("keeper {not json"), QStringLiteral("keeper @started"),
          QStringLiteral("expect sent keeper idle as pin"), QStringLiteral("expect haoma-addr=yes"),
          QStringLiteral("expect delivery=nomsg")}) {
        const Ran ran = Run(QStringLiteral("system idle_timer\n") + bad + QStringLiteral("\nexpect screen=cover\n"));
        QVERIFY2(!ran.result.Ok(), qPrintable(bad));
        QCOMPARE(ran.result.parseErrors, 1);
        QCOMPARE(ran.result.events, 0);
        QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 2 the line parses"), QString()), qPrintable(Dump(ran)));
    }
}

void DriveTest::FailedCheckFails() {
    const Ran ran = Run(Replace(kPinCheck, QStringLiteral("screen=passphrase_window"), QStringLiteral("screen=armed")));
    QVERIFY(!ran.result.Ok());
    QCOMPARE(ran.result.failed, 1);
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 9 screen=armed"), QStringLiteral(": passphrase_window")),
             qPrintable(Dump(ran)));
}

void DriveTest::DeliveryAndHaomaAddrKeys() {
    const QString text = QStringLiteral(
        "haoma @timeline-event.text-outbound-read\n"
        "expect rows=1 delivery=9c1e4d7a3f80426bb52c8e0f19a73d65:read haoma-addr=empty\n");
    QVERIFY2(Run(text).result.Ok(), qPrintable(Dump(Run(text))));
    QString wrong = text;
    wrong.replace(QStringLiteral(":read"), QStringLiteral(":sent"));
    const Ran ran = Run(wrong);
    QVERIFY(!ran.result.Ok());
    QVERIFY2(Has(ran.lines, QStringLiteral("FAIL 2 delivery=9c1e4d7a3f80426bb52c8e0f19a73d65:sent"),
                 QStringLiteral(": 9c1e4d7a3f80426bb52c8e0f19a73d65:read")),
             qPrintable(Dump(ran)));
    const Ran none = Run(QStringLiteral("expect delivery=nosuchmsg:read\n"));
    QVERIFY(Has(none.lines, QStringLiteral("FAIL 1 delivery=nosuchmsg:read"), QStringLiteral("no row")));
}

void DriveTest::NoSecretInTheTranscript() {
    QString text = kUnlockAndIdle;
    text.replace(QStringLiteral("request keeper unlock {\"passphrase\":\"passphrase-7f3a\"}\n"
                                "expect sent keeper unlock as $unlock\n"),
                 QStringLiteral("request keeper unlock {\"passphrase\":\"passphrase-7f3a\"}\n"
                                "expect sent keeper unlock as $wrong\n"
                                "keeper {\"id\":\"$wrong\",\"ok\":false,\"code\":\"wrong_passphrase\"}\n"
                                "expect screen=passphrase_window strikes=1 refused=wrong_passphrase haoma-addr=empty\n"
                                "person submit_passphrase\n"
                                "request keeper unlock {\"passphrase\":\"passphrase-7f3a\"}\n"
                                "expect sent keeper unlock as $unlock\n"));
    const Ran ran = Run(text);
    QVERIFY2(ran.result.Ok(), qPrintable(Dump(ran)));
    const QString all = Dump(ran);
    QVERIFY(all.contains(QStringLiteral("out keeper check_pin id k-1")));
    QVERIFY(all.contains(QStringLiteral("out keeper unlock id k-2")));
    QVERIFY(all.contains(QStringLiteral("out keeper unlock id k-3")));
    QVERIFY(Has(ran.lines, QStringLiteral("PASS "), QStringLiteral("haoma-addr=set")));
    for (const QString& secret : {QStringLiteral("pin-5521"), QStringLiteral("passphrase-7f3a"),
                                  QStringLiteral("127.0.0.1"), QStringLiteral("cert.pem")}) {
        QVERIFY2(!all.contains(secret), qPrintable(secret));
    }
    QVERIFY(!all.contains(QLatin1Char('{')));
}

QTEST_MAIN(DriveTest)
#include "drive_test.moc"
