
#pragma once

#include <QtTest/QtTest>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFileInfo>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QMutex>
#include <QMutexLocker>
#include <QPlainTextEdit>
#include <QFontDatabase>
#include <QFontDialog>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QSignalSpy>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextCursor>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <optional>

#include "src/app/app.h"
#include "src/app/local_settings.h"
#include "src/app/open_tabs.h"
#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/screens.h"
#include "src/ui/cover_window.h"
#include "src/ui/notes/format_actions.h"
#include "src/ui/notes/note_editor.h"
#include "src/ui/notes/note_editor_lumos.h"
#include "src/ui/notes/note_find_bar.h"

#include <lumos/qt/source_editor.hpp>
#include "src/ui/notes/notes_ask.h"
#include "src/ui/notes/notes_pane.h"
#include "src/ui/notes/notes_sort_model.h"
#include "src/ui/notes/notes_tree_model.h"
#include "src/ui/notes/version_window.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "src/ui/toolbar_icons.h"
#include "test/notes_ui_rig.h"

namespace window_rig {

using haoma::desktop::App;
using haoma::desktop::CoverWindow;
using haoma::desktop::KeeperLink;
using haoma::desktop::NoteEditor;
using haoma::desktop::Paths;
using haoma::desktop::theme::Role;
namespace theme = haoma::desktop::theme;

inline QApplication& Qapp() { return *qobject_cast<QApplication*>(QCoreApplication::instance()); }

inline void NoHostBus() {
    for (const char* name : {"DBUS_SYSTEM_BUS_ADDRESS", "DBUS_SESSION_BUS_ADDRESS"}) {
        qputenv(name, "unix:path=/nonexistent/no-bus");
    }
    qputenv("PIPEWIRE_REMOTE", "/nonexistent");
}

inline QColor Window() { return QApplication::palette().color(QPalette::Window); }

inline void WriteIni(const Paths& paths, const QList<std::pair<QString, QVariant>>& values) {
    QDir().mkpath(QFileInfo(paths.settingsFile).absolutePath());
    QSettings ini(paths.settingsFile, QSettings::IniFormat);
    for (const auto& [key, value] : values) {
        ini.setValue(key, value);
    }
    ini.sync();
}

inline QVariant IniValue(const Paths& paths, const QString& key) {
    const QSettings ini(paths.settingsFile, QSettings::IniFormat);
    return ini.value(key);
}

inline bool WaitForInputEnabled(App& app) {
    return QTest::qWaitFor([&app] { return app.window().centralWidget()->isEnabled(); });
}

namespace nr = notes_rig;
namespace em = haoma::desktop;
using em::NotesTreeModel;

constexpr QLatin1StringView kF1{"notes/f1"};
constexpr QLatin1StringView kF2{"notes/f2"};
constexpr QLatin1StringView kN1{"notes/f1/n1.md"};
constexpr QLatin1StringView kN2{"notes/f1/n2.md"};
constexpr QLatin1StringView kN3{"notes/n3.md"};
constexpr QLatin1StringView kPdf{"notes/x.pdf"};
constexpr QLatin1StringView kTrashed{"trash/t.md"};

inline QJsonObject F1() { return nr::Folder({.key = kF1, .parent = nr::kNotes, .id = QStringLiteral("f1"), .name = QStringLiteral("Alpha")}); }
inline QJsonObject F2() { return nr::Folder({.key = kF2, .parent = nr::kNotes, .id = QStringLiteral("f2"), .name = QStringLiteral("Beta")}); }
inline QJsonObject N1(bool draft = false) {
    return nr::Note({.key = kN1, .parent = kF1, .id = QStringLiteral("n1"), .title = QStringLiteral("One"), .draft = draft});
}
inline QJsonObject N2() { return nr::Note({.key = kN2, .parent = kF1, .id = QStringLiteral("n2"), .title = QStringLiteral("Two")}); }
inline QJsonObject N3() { return nr::Note({.key = kN3, .parent = nr::kNotes, .id = QStringLiteral("n3"), .title = QStringLiteral("Three")}); }
inline QJsonObject Pdf() {
    return nr::Imported({.key = kPdf, .parent = nr::kNotes, .name = QStringLiteral("x.pdf"), .opens = false});
}
inline QJsonObject Trashed() {
    return nr::Note({.key = kTrashed, .parent = nr::kTrash, .id = QStringLiteral("t"), .title = QStringLiteral("T")});
}

inline QJsonArray Base() { return nr::WithRoots({F1(), N1(), N2(), F2(), N3()}); }
inline QJsonArray Full() { return nr::WithRoots({F1(), N1(), N2(), F2(), N3(), Pdf(), Trashed()}); }

inline void ScanEdited(nr::Core& core, const QString& key) {
    core.System(em::system_events::kNotesScanTimer);
    core.Reply(core.LastId(), {{QStringLiteral("changed"), true},
                                {QStringLiteral("items"), Base()},
                                {QStringLiteral("garbage"), QJsonObject()},
                                {QStringLiteral("edited"), QJsonArray{key}}});
}

inline QJsonArray Without(const QJsonArray& items, const QString& key) {
    QJsonArray out;
    for (const QJsonValue& item : items) {
        if (item.toObject().value(QStringLiteral("key")).toString() != key) {
            out.append(item);
        }
    }
    return out;
}

inline QJsonArray With(QJsonArray items, const QJsonObject& item) {
    items.append(item);
    return items;
}

struct DraftOpen {
    QString key{};
    QString diskText{};
    QString modified{};
    QString draftText{};
};

inline QJsonObject OpenedWithDraft(const DraftOpen& open) {
    QJsonObject fields{
        {QStringLiteral("key"), open.key},
        {QStringLiteral("text"), open.diskText},
        {QStringLiteral("hash"), QStringLiteral("h")},
        {QStringLiteral("draft"), QJsonObject{{QStringLiteral("text"), open.draftText},
                                              {QStringLiteral("hash"), QStringLiteral("h")},
                                              {QStringLiteral("time"), QStringLiteral("2026-01-02T03:04:00Z")}}}};
    if (!open.modified.isEmpty()) {
        fields.insert(QStringLiteral("modified"), open.modified);
    }
    return fields;
}

inline QString KeyOf(const QModelIndex& index) { return index.data(NotesTreeModel::KeyRole).toString(); }

class ScriptedAsk final : public em::NotesAsk {
   public:
    std::optional<QString> Name(QWidget*  , em::NotesQuestion question, const QString& current) override {
        asked.append(question);
        currents.append(current);
        if (during) {
            during();
        }
        return names.isEmpty() ? std::nullopt : names.takeFirst();
    }
    bool Confirm(QWidget*  , em::NotesQuestion question) override {
        asked.append(question);
        if (during) {
            during();
        }
        return yes;
    }
    QList<std::optional<QString>> names;
    bool yes = true;
    std::function<void()> during;
    QList<em::NotesQuestion> asked;
    QStringList currents;
};

struct Sent {
    QString name;
    QJsonObject args;
};

struct SentRequest {
    QString name;
    QJsonObject args;
    QString id;
};

class NotesWindow {
   public:
    NotesWindow()
        : window(
              &core.store,
              [this](std::string_view action, const QJsonObject& args) {
                  sent.append({nr::Word(action), args});
                  order.append(nr::Word(action));
                  core.dispatcher.OnAction(em::Source::Person, action, args);
              },
              [this](std::string_view name, const QJsonObject& args) {
                  QString id;
                  if (nextRequestEmpty) {
                      nextRequestEmpty = false;
                  } else {
                      id = QStringLiteral("d%1").arg(++requestNum);
                  }
                  requests.append({nr::Word(name), args, id});
                  order.append(nr::Word(name));
                  return id;
              },
              nr::Roots(), {},
              {.system = [this](std::string_view event) { core.dispatcher.OnAction(em::Source::System, event); },
               .secret = [this](std::string_view verb, const em::SecretText& secret) {
                   order.append(nr::Word(verb));
                   return core.dispatcher.RequestSecret(verb, secret);
               },
               .change = [this](std::string_view verb, const em::SecretText& current,
                                const em::SecretText& next) {
                   return core.dispatcher.RequestSecretChange(verb, current, next);
               },
               .keeper = [this](std::string_view verb, const QJsonObject& args) {
                   return core.dispatcher.Request(em::Source::Keeper, verb, args);
               },
               .wipePin = [this](const em::SecretText& pin) {
                   order.append(QStringLiteral("wipe_pin"));
                   return core.dispatcher.RequestWipePin(pin);
               },
               .consentPin = [this](const em::SecretText& pin) {
                   order.append(QStringLiteral("consent_pin"));
                   return core.dispatcher.RequestPanicConsentPin(pin);
               }}) {
        core.onChange = [this] { window.FollowNotes(); };
        core.onLock = [this] { window.FollowLock(); };
        core.onChats = [this] { window.FollowChats(); };
        core.onTimeline = [this] { window.FollowTimeline(); };
        core.onDrafts = [this] { window.FollowDrafts(); };
        core.onLinks = [this] { window.FollowLinks(); };
        core.onStatus = [this] { window.FollowStatus(); };
        core.onLinked = [this] { window.FollowLinkedDevices(); };
        core.onInvites = [this] { window.FollowInvites(); };
        core.onErase = [this] { window.FollowErase(); };
        core.onFiles = [this] { window.FollowFiles(); };
        core.onSelf = [this] { window.FollowSelf(); };
        core.onSettings = [this] { window.Refresh(); };
        core.onText = [this](const QJsonObject& note) { window.TakeOpened(note); };
        core.onReloadRefused = [this](const QJsonObject& refused) { window.TakeReloadRefused(refused); };
        auto scripted = std::make_unique<ScriptedAsk>();
        ask = scripted.get();
        window.Notes().SetAsk(std::move(scripted));
        window.show();
    }
    NotesWindow(const NotesWindow&) = delete;
    NotesWindow& operator=(const NotesWindow&) = delete;
    NotesWindow(NotesWindow&&) = delete;
    NotesWindow& operator=(NotesWindow&&) = delete;
    ~NotesWindow() = default;

    [[nodiscard]] em::NotesPane& Pane() { return window.Notes(); }
    [[nodiscard]] em::NotesTreeView& Tree() { return *Pane().Tree(); }
    [[nodiscard]] QTabWidget& Tabs() { return *Pane().Tabs(); }
    [[nodiscard]] QModelIndex Px(const QString& key) {
        return Pane().Proxy()->mapFromSource(Pane().Model()->IndexOf(key));
    }
    [[nodiscard]] QModelIndex Src(const QString& key) { return Pane().Model()->IndexOf(key); }
    void Click(const QString& key) {
        const QModelIndex at = Px(key);
        Tree().scrollTo(at);
        QTest::mouseClick(Tree().viewport(), Qt::LeftButton, {}, Tree().visualRect(at).center());
    }
    [[nodiscard]] QPoint PointOf(const QString& key) {
        const QModelIndex at = Px(key);
        Tree().scrollTo(at);
        return Tree().visualRect(at).center();
    }
    [[nodiscard]] QStringList SentNames() const {
        QStringList names;
        for (const Sent& one : sent) {
            names.append(one.name);
        }
        return names;
    }
    [[nodiscard]] qsizetype Count(std::string_view name) const { return SentNames().count(nr::Word(name)); }
    [[nodiscard]] QWidget* TabOf(const QString& key) {
        NoteEditor* editor = Pane().PageOf(key);
        return editor != nullptr ? editor->parentWidget() : nullptr;
    }
    [[nodiscard]] QString BannerSeverity(const QString& key) {
        QWidget* tab = TabOf(key);
        QWidget* banner = tab != nullptr ? tab->findChild<QWidget*>(QStringLiteral("coverNoteBanner")) : nullptr;
        return banner != nullptr ? banner->property("severity").toString() : QString();
    }
    void CloseTab(const QString& key) {
        QTabBar* bar = Tabs().tabBar();
        const int index = Tabs().indexOf(TabOf(key));
        QWidget* button = bar->tabButton(index, QTabBar::RightSide);
        if (button == nullptr) {
            button = bar->tabButton(index, QTabBar::LeftSide);
        }
        QVERIFY(button != nullptr);
        QTest::mouseClick(button, Qt::LeftButton);
    }
    [[nodiscard]] bool Shows(const QString& text) const {
        const auto pages = window.findChildren<NoteEditor*>();
        return std::ranges::any_of(pages, [&text](const NoteEditor* page) { return page->Text().contains(text); });
    }
    [[nodiscard]] QString LastRequestId() const { return requests.isEmpty() ? QString() : requests.last().id; }
    void Type(const QString& key, QStringView text) {
        NoteEditor* editor = Pane().PageOf(key);
        QVERIFY(editor != nullptr);
        editor->setFocus();
        QWidget* focused = QApplication::focusWidget();
        QVERIFY(focused != nullptr);
        QTest::keyClick(focused, Qt::Key_End, Qt::ControlModifier);
        QTest::keyClicks(focused, text.toString());
    }
    [[nodiscard]] QString TabText(const QString& key) { return Tabs().tabText(Tabs().indexOf(TabOf(key))); }
    [[nodiscard]] QStringList RequestNames() const {
        QStringList names;
        for (const SentRequest& one : requests) {
            names.append(one.name);
        }
        return names;
    }

    nr::Core core;
    QList<Sent> sent;
    QList<SentRequest> requests;
    QStringList order;
    bool nextRequestEmpty = false;
    int requestNum = 0;
    CoverWindow window;
    ScriptedAsk* ask = nullptr;
};

inline QString MakeFreshNote(NotesWindow& r) {
    r.window.NewNoteAction()->trigger();
    const QString key = r.core.Notes().active;
    const QString create = r.core.IdOf(em::disk::kCreateNote);
    const QString open = r.core.IdOf(em::disk::kOpenNote);
    const QString id = key.section(QLatin1Char('/'), 1).section(QStringLiteral(".md"), 0, 0);
    r.core.Reply(create, {{QStringLiteral("items"),
                           With(Base(), nr::Note({.key = key, .parent = nr::kNotes, .id = id, .title = QStringLiteral("Untitled")}))}});
    r.core.Opened(open, key, QStringLiteral("# Untitled"));
    QCoreApplication::sendPostedEvents();
    return key;
}

inline QAction* ActionOf(const QMenu& menu, const QString& text) {
    for (QAction* action : menu.actions()) {
        if (action->text() == text) {
            return action;
        }
    }
    return nullptr;
}

struct WindowLog {
    QMutex mutex;
    QStringList lines;
};

inline WindowLog& WindowLogLines() {
    static WindowLog log;
    return log;
}

inline void ClearWindowLines() {
    const QMutexLocker lock(&WindowLogLines().mutex);
    WindowLogLines().lines.clear();
}

inline QStringList WindowLinesNow() {
    const QMutexLocker lock(&WindowLogLines().mutex);
    return WindowLogLines().lines;
}

inline void KeepWindowLine(QtMsgType  , const QMessageLogContext&  , const QString& msg) {
    const QMutexLocker lock(&WindowLogLines().mutex);
    WindowLogLines().lines.append(msg);
}

inline QtMessageHandler& ForwardedHandler() {
    static QtMessageHandler handler = nullptr;
    return handler;
}

inline void KeepAndForwardWindowLine(QtMsgType type, const QMessageLogContext& context, const QString& msg) {
    KeepWindowLine(type, context, msg);
    if (ForwardedHandler() != nullptr) {
        ForwardedHandler()(type, context, msg);
    }
}

inline QtMessageHandler KeepAndForwardWindowLines() {
    ForwardedHandler() = qInstallMessageHandler(KeepAndForwardWindowLine);
    return ForwardedHandler();
}

inline QAction* FileAction(const em::CoverWindow& window, const QString& text) {
    for (QAction* action : window.findChildren<QAction*>()) {
        if (action->text() == text) {
            return action;
        }
    }
    return nullptr;
}

class WindowTest : public QObject {
    Q_OBJECT

   protected slots:
    void init();

   protected:
    [[nodiscard]] const Paths& TestPaths() const { return paths_; }
    [[nodiscard]] QTemporaryDir& TestDir() { return *dir_; }

   private:
    std::unique_ptr<QTemporaryDir> dir_;
    Paths paths_;
};

class Area {
   public:
    using Make = std::unique_ptr<QObject> (*)();

    explicit Area(Make make) noexcept;

    [[nodiscard]] static const Area* First() noexcept;
    [[nodiscard]] const Area* Next() const noexcept { return next_; }
    [[nodiscard]] std::unique_ptr<QObject> MakeTests() const { return make_(); }

   private:
    Make make_;
    const Area* next_;
};

template <typename Tests>
std::unique_ptr<QObject> MakeArea() {
    return std::make_unique<Tests>();
}

}  
