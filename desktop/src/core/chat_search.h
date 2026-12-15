
#pragma once

#include <QJsonObject>
#include <QString>

#include "src/core/store.h"

namespace haoma::desktop::chat_search {

inline constexpr int kChasePages = 100;

bool Open(Store& store, const QString& chatId);
struct SearchAsk {
    QString chatId;
    QString query;
    int delta = 1;
};

bool Run(Store& store, const SearchAsk& ask);
bool Close(Store& store);
void Sent(Store& store, const QString& requestId);
bool TakeReply(Store& store, const QString& requestId, const QJsonObject& body);
bool Refused(Store& store, const QString& requestId);
bool NoSearchOut(Store& store);
bool Chase(Store& store);

struct ReplyAt {
    QString chatId;
    QString msgId;
};

bool OpenReply(Store& store, const ReplyAt& at);
[[nodiscard]] bool Jump(const ChatSearch& search);

[[nodiscard]] bool Loading(const ChatSearch& search);
[[nodiscard]] QString Counter(const ChatSearch& search);

}  
