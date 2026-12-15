
#ifndef HAOMA_DEV_SCRIPT
#error "development code: only a build with HAOMA_DEV_SCRIPT=ON builds it"
#endif

#include <QCoreApplication>
#include <QFile>
#include <QLoggingCategory>
#include <QString>
#include <QStringList>
#include <QTextStream>

#include <cstdio>

#include "src/dev/script.h"

#ifndef HAOMA_WIRE_CORPUS_DIR
#error "CMake passes the wire corpus dir as HAOMA_WIRE_CORPUS_DIR"
#endif

int main(int argc, char* argv[]) {
    const QCoreApplication app(argc, argv);
    haoma::desktop::dev::Options options;
    options.corpusDir = QString::fromUtf8(HAOMA_WIRE_CORPUS_DIR);
    bool log = false;

    QTextStream err(stderr);
    const QStringList args = QCoreApplication::arguments();
    for (qsizetype i = 1; i < args.size(); ++i) {
        if (args.at(i) == QLatin1StringView("--corpus") && i + 1 < args.size()) {
            options.corpusDir = args.at(++i);
        } else if (args.at(i) == QLatin1StringView("--log")) {
            log = true;
        } else {
            err << "usage: haoma-desktop-drive [--corpus <dir>] [--log] < some.scenario" << Qt::endl;
            return 2;
        }
    }
    QLoggingCategory::setFilterRules(log ? QStringLiteral("haoma.dispatch.debug=true")
                                         : QStringLiteral("haoma.dispatch.debug=false"));

    QFile in;
    if (!in.open(stdin, QIODevice::ReadOnly)) {
        err << "haoma-desktop-drive: cannot read standard input" << Qt::endl;
        return 2;
    }
    const QString scenario = QString::fromUtf8(in.readAll());

    QTextStream out(stdout);
    const haoma::desktop::dev::Result result =
        haoma::desktop::dev::RunScenario(scenario, options, [&out](const QString& line) { out << line << Qt::endl; });
    return result.Ok() ? 0 : 1;
}
