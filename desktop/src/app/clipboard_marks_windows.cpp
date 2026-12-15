
#include <QByteArray>
#include <QMimeData>
#include <QString>

#include "src/app/clipboard_owner.h"

namespace haoma::desktop {
namespace {

QString WindowsFormat(const char* name) {
    return QStringLiteral("application/x-qt-windows-mime;value=\"%1\"").arg(QLatin1StringView(name));
}

}  

void MarkHidden(QMimeData& data) {
    const QByteArray zero(4, '\0');
    data.setData(WindowsFormat("ExcludeClipboardContentFromMonitorProcessing"), zero);
    data.setData(WindowsFormat("CanIncludeInClipboardHistory"), zero);
    data.setData(WindowsFormat("CanUploadToCloudClipboard"), zero);
}

}  
