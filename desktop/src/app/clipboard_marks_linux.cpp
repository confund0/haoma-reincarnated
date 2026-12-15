
#include <QByteArray>
#include <QMimeData>
#include <QString>

#include "src/app/clipboard_owner.h"

namespace haoma::desktop {

void MarkHidden(QMimeData& data) {
    data.setData(QStringLiteral("x-kde-passwordManagerHint"), QByteArrayLiteral("secret"));
}

}  
