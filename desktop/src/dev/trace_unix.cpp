
#include "src/dev/trace.h"

#include <QProcess>
#include <QString>
#include <QStringList>

#include <cstdio>

namespace haoma::desktop::dev {

void TraceSelfDestruct(bool logCleared) {
    const QString line = logCleared ? QStringLiteral("self-destruct log=cleared")
                                    : QStringLiteral("self-destruct log=failed");
    const QStringList args{QStringLiteral("-t"), QStringLiteral("haoma-notes"), QStringLiteral("-p"),
                           QStringLiteral("user.notice"), line};
    if (!QProcess::startDetached(QStringLiteral("logger"), args)) {
        static_cast<void>(std::fputs("haoma-notes: debug trace: logger did not start\n", stderr));
    }
}

}  
