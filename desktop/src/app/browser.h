
#pragma once

#include <QString>
#include <QStringList>

#include "src/core/store.h"

namespace haoma::desktop {

struct TorBrowser {
    QString program;
    QStringList arguments;
};
[[nodiscard]] TorBrowser FindTorBrowser();

bool OpenLink(const QString& url, Browser browser);

}  
