
#pragma once

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTest>
#include <QToolButton>
#include <QWheelEvent>

#include <algorithm>
#include <string_view>

#include "src/core/settings_draft.h"
#include "src/ui/messenger/section_tabs.h"
#include "src/ui/messenger/settings_page.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"
#include "test/window_settings_rig.h"

namespace window_rig {

namespace sd = em::settings_draft;

inline QString ShowBody() { return QStringLiteral("notify_show_body"); }

inline em::SettingsPage* Page(NotesWindow& r) { return r.window.findChild<em::SettingsPage*>(); }
inline em::SectionTabs& Tabs(NotesWindow& r) { return *r.window.findChild<em::SectionTabs*>(); }

template <typename T>
T* Keyed(NotesWindow& r, const char* name, const QString& key) {
    for (T* widget : r.window.findChildren<T*>(QLatin1StringView(name))) {
        if (widget->property("key").toString() == key) {
            return widget;
        }
    }
    return nullptr;
}

inline QCheckBox* Switch(NotesWindow& r, const QString& key) { return Keyed<QCheckBox>(r, "settingsSwitch", key); }
inline QLineEdit* NickField(NotesWindow& r) { return Keyed<QLineEdit>(r, "settingsNick", nr::Word(sd::kNickKey)); }
inline QToolButton* Reset(NotesWindow& r, const QString& key) { return Keyed<QToolButton>(r, "settingsReset", key); }
inline QFrame* Mark(NotesWindow& r, const QString& key) {
    return Reset(r, key)->parentWidget()->findChild<QFrame*>(QStringLiteral("settingsMark"));
}
inline QLabel* ReasonOf(NotesWindow& r, const QString& key) {
    return Reset(r, key)->parentWidget()->findChild<QLabel*>(QStringLiteral("settingsReason"));
}

template <typename T>
T* In(NotesWindow& r, const char* name) {
    return r.window.findChild<T*>(QLatin1StringView(name));
}

inline QString Count(NotesWindow& r) { return In<QLabel>(r, "settingsCount")->text(); }
inline QPushButton* SaveButton(NotesWindow& r) { return In<QPushButton>(r, "settingsSave"); }

inline bool Marked(NotesWindow& r) { return Tabs(r).Marked(Tabs(r).indexOf(Page(r))); }

inline bool OpenAliceSettings(NotesWindow& r) {
    if (!OpenAlice(r)) {
        return false;
    }
    return OpenSettings(r) != nullptr;
}

inline void TypeNick(NotesWindow& r, const QString& text) {
    QLineEdit* nick = NickField(r);
    nick->setFocus();
    nick->selectAll();
    QTest::keyClicks(nick, text);
}

inline void RefuseWrite(NotesWindow& r, const QString& code, const QJsonObject& badFields = {}) {
    QJsonObject answer{{QStringLiteral("ok"), false}, {QStringLiteral("code"), code}};
    if (!badFields.isEmpty()) {
        answer.insert(QStringLiteral("bad_fields"), badFields);
    }
    AnswerKeeper(r, em::keeper::kWriteSettings, answer);
}

inline void SaveWrite(NotesWindow& r, const QJsonObject& fields) {
    AnswerKeeper(r, em::keeper::kWriteSettings, {{QStringLiteral("fields"), fields}});
}

inline void AnswerNick(NotesWindow& r, const QJsonObject& payload, bool refused) {
    const QList<QJsonObject> sent = HaomaFrames(r, haoma::wire::kSetNick);
    const QJsonObject frame{{QStringLiteral("type"), nr::Word(refused ? haoma::wire::kError : haoma::wire::kNick)},
                            {QStringLiteral("id"), sent.isEmpty() ? QString() : sent.last().value(QStringLiteral("id")).toString()},
                            {QStringLiteral("payload"), payload}};
    r.core.dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
}

inline QMessageBox* Question(NotesWindow& r) {
    for (QMessageBox* box : r.window.findChildren<QMessageBox*>(QStringLiteral("settingsLeave"))) {
        if (box->isVisible()) {
            return box;
        }
    }
    return nullptr;
}

inline void CloseSettingsTab(NotesWindow& r) { emit Tabs(r).tabCloseRequested(Tabs(r).indexOf(Page(r))); }

inline qsizetype Index(sd::Section section) {
    return std::ranges::find(sd::kSections, section) - sd::kSections.begin();
}

inline QComboBox* Levels(NotesWindow& r) {
    return Keyed<QComboBox>(r, "settingsLevels", nr::Word(sd::kRetentionKey));
}

inline QComboBox* Choice(NotesWindow& r, std::string_view key) {
    return Keyed<QComboBox>(r, "settingsChoice", nr::Word(key));
}
inline QSpinBox* Seconds(NotesWindow& r, std::string_view key) {
    return Keyed<QSpinBox>(r, "settingsSeconds", nr::Word(key));
}

inline void Pick(QComboBox* box, const QString& text) { emit box->activated(box->findText(text)); }

inline void WheelDown(QWidget* control) {
    constexpr int kNotch = -120;
    const QPointF middle(control->width() / 2.0, control->height() / 2.0);
    QWheelEvent wheel(middle, control->mapToGlobal(middle), QPoint(), QPoint(0, kNotch), Qt::NoButton, Qt::NoModifier,
                      Qt::NoScrollPhase, false);
    QApplication::sendEvent(control, &wheel);
}

inline void ShowSection(NotesWindow& r, sd::Section section) {
    Page(r)->findChildren<QPushButton*>(QStringLiteral("settingsSectionItem")).at(Index(section))->click();
    QApplication::processEvents();
}

struct HaomaAnswer {
    std::string_view request;
    std::string_view reply;
    QJsonObject payload;
};

inline void AnswerHaoma(NotesWindow& r, const HaomaAnswer& answer) {
    const QList<QJsonObject> sent = HaomaFrames(r, answer.request);
    const QJsonObject frame{{QStringLiteral("type"), nr::Word(answer.reply)},
                            {QStringLiteral("id"), sent.isEmpty() ? QString() : sent.last().value(QStringLiteral("id")).toString()},
                            {QStringLiteral("payload"), answer.payload}};
    r.core.dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
}

inline void PushChatDefaults(NotesWindow& r, qint64 retention, bool receipts) {
    const QJsonObject frame{
        {QStringLiteral("type"), nr::Word(haoma::wire::kChatDefaultsChanged)},
        {QStringLiteral("payload"),
         QJsonObject{{QStringLiteral("retention_sec"), retention}, {QStringLiteral("send_receipts"), receipts}}}};
    r.core.dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
}

inline void Lock(NotesWindow& r, const char* mode) {
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QString::fromUtf8(mode)},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

}  
