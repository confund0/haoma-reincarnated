
#pragma once

#include <QLatin1StringView>
#include <QString>

#include "src/core/store.h"

namespace haoma::desktop::links {

inline constexpr QLatin1StringView kForceChooserField("url_force_chooser");

bool Click(Store& store, const QString& url);
bool Open(Store& store, const QString& url, Browser browser);
bool CloseDialog(Store& store, const QString& url);
bool TakeLock(Store& store);
bool LeaveMessenger(Store& store);

}  
