
#pragma once

#include <QJsonObject>
#include <QString>

#include <optional>

#include "src/core/store.h"

namespace haoma::desktop::send {

struct BoxText {
    QString chatId;
    QString text;
};

bool Type(Store& store, const BoxText& box);
bool Ask(Store& store, const BoxText& box);
struct Refusal {
    QString requestId;
    QString code;
};
bool Refused(Store& store, const Refusal& refusal);
bool ConnectionLost(Store& store);

struct ReplyAt {
    QString chatId;
    QString msgId;
};
bool StartReply(Store& store, const ReplyAt& at);
bool CancelReply(Store& store, const QString& chatId);

using EditAt = ReplyAt;
bool StartEdit(Store& store, const EditAt& at);
bool CancelEdit(Store& store, const QString& chatId);
struct EditSave {
    QString chatId;
    QString msgId;
    QString text;
};
bool SaveEdit(Store& store, const EditSave& save);
std::optional<QJsonObject> SendEditBody(const Store& store, const EditSave& save);
bool EditSent(Store& store, const QString& requestId);
bool EditDone(Store& store, const QString& requestId);
bool EditRefused(Store& store, const Refusal& refusal);

struct ReactPick {
    QString chatId;
    QString msgId;
    QString emoji;
};
std::optional<QJsonObject> SendReactionBody(const Store& store, const ReactPick& pick);

}  
