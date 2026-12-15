
#pragma once

#include <QList>
#include <QString>
#include <QtGlobal>

#include <cstdint>

#include "src/core/store.h"

namespace haoma::desktop::chatlist {

[[nodiscard]] QString Label(const ChatEntry& chat);

[[nodiscard]] bool LabelIsAnId(const ChatEntry& chat);

[[nodiscard]] QString RelativeTime(qint64 now, qint64 at);

enum class Chatty : std::uint8_t {
    None,
    Available,
    Away,
    Busy,
};

[[nodiscard]] Chatty ChattyOf(const QString& chatty);

[[nodiscard]] QList<ChatEntry> Sorted(const QList<ChatEntry>& rows);

[[nodiscard]] QString RetentionWord(qint64 seconds);

[[nodiscard]] QString OwnNick(const ChatEntry& chat, const QString& globalNick);

[[nodiscard]] QString RenamedFrom(const PeerEntry& peer);

}  
