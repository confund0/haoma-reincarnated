
#pragma once

#include <QString>
#include <QtGlobal>

#include <cstdint>

#include "src/core/clipboard.h"

namespace haoma::desktop::copy_text {

enum class Form : std::uint8_t {
    Markers,
    Plain,
    Html,
};

[[nodiscard]] clipboard::Copy Whole(const QString& raw, Form form);

struct Part {
    qsizetype start = 0;
    qsizetype end = 0;
};
[[nodiscard]] clipboard::Copy OfPart(const QString& raw, Part part, Form form);

}  
