
#pragma once

#include <QString>

#include <functional>

namespace haoma::desktop::dev {

using Print = std::function<void(const QString&)>;

struct Options {
    QString corpusDir;
};

struct Result {
    int passed = 0;
    int failed = 0;
    int events = 0;
    int parseErrors = 0;

    [[nodiscard]] bool Ok() const { return failed == 0 && parseErrors == 0 && passed > 0; }
};

Result RunScenario(const QString& text, const Options& options, const Print& print);

}  
