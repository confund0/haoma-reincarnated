
#pragma once

#include <QString>

#include "src/core/store.h"

namespace haoma::desktop::read_gate {

[[nodiscard]] bool Holds(const Store& store);
[[nodiscard]] ClientFocus Wanted(const Store& store);

void Follow(Store& store, bool marks);
void FocusSent(Store& store);
void MarkSent(Store& store);

bool TakeWindowActive(Store& store, bool active);
bool TakeChatTab(Store& store, bool chatTab);
bool TakeBottom(Store& store, const QString& chatId, bool atBottom);
bool LeaveBottom(Store& store);
bool LeaveMessenger(Store& store);
bool ConnectionLost(Store& store);

}  
