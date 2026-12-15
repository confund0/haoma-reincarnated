
#ifndef HAOMA_DEV_SCRIPT
#error "development code: only a build with HAOMA_DEV_SCRIPT=ON builds it"
#endif

#include "src/dev/script.h"

#include <QDate>
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QStringList>
#include <QTime>
#include <QTimeZone>

#include <utility>

#include "src/core/dispatcher.h"
#include "src/core/store.h"
#include "src/dev/script_parse.h"
#include "src/dev/script_runner.h"
#include "src/notes/notes_key.h"

namespace haoma::desktop::dev {
namespace {

QDateTime ScenarioClock() {
    constexpr int kYear = 2026;
    constexpr int kMonth = 10;
    constexpr int kDay = 14;
    constexpr int kHour = 12;
    return {QDate(kYear, kMonth, kDay), QTime(kHour, 0), QTimeZone::UTC};
}

struct Windowless {
    Store store;
    Runner* runner = nullptr;
    ScriptOutbox outbox{[this](Sent sent) { runner->OnSent(std::move(sent)); }};
    Dispatcher dispatcher{&store, &outbox};
    quint16 digits = 0;  

    Windowless() {
        dispatcher.SetNoteKeyRule([this](const QString& folder, const QSet<QString>& ids) {
            return notes::NewNoteKey(folder, ids,
                                     notes::KeySource{ScenarioClock, [this]() -> quint16 { return ++digits; }});
        });
        dispatcher.SetNotesSink({.opened = [this](const QJsonObject& note) { runner->OnText(note); },
                                 .saved = {},
                                 .refused = {},
                                 .reloadRefused = {},
                                 .draft = {},
                                 .read = {},
                                 .restored = {},
                                 .search = {},
                                 .attached = {},
                                 .foundAttachment = {}});
    }
};

void PrintResults(const Result& result, const Print& print) {
    print(QStringLiteral("RESULTS"));
    print(QStringLiteral("  passed    %1").arg(result.passed));
    print(QStringLiteral("  failed    %1").arg(result.failed));
    print(QStringLiteral("  events    %1").arg(result.events));
    print(QStringLiteral("  unparsed  %1").arg(result.parseErrors));
    print(result.Ok() ? QStringLiteral("RESULT PASS") : QStringLiteral("RESULT FAIL"));
}

}  

Result RunScenario(const QString& text, const Options& options, const Print& print) {
    const QStringList lines = text.split(QLatin1Char('\n'));
    QList<Step> steps;
    Result parsed;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const int number = static_cast<int>(i + 1);
        Parsed step = ParseStep(number, lines.at(i));
        if (!step.error.isEmpty()) {
            ++parsed.parseErrors;
            print(QStringLiteral("FAIL %1 the line parses: %2").arg(number).arg(step.error));
        } else if (step.step) {
            steps.append(std::move(*step.step));
        }
    }
    if (parsed.parseErrors > 0) {
        PrintResults(parsed, print);
        return parsed;
    }
    Windowless windowless;
    Runner runner(options, print, &windowless.store, &windowless.dispatcher);
    windowless.runner = &runner;
    const Result result = runner.Run(steps);
    PrintResults(result, print);
    return result;
}

}  
