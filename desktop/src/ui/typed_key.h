
#pragma once

#include <QChar>
#include <QKeyEvent>
#include <QList>

#include <algorithm>

namespace haoma::desktop {

constexpr char32_t kZeroWidthNonJoiner = 0x200C;
constexpr char32_t kZeroWidthJoiner = 0x200D;
inline bool Typable(char32_t code) {
    return QChar::isPrint(code) || code == kZeroWidthNonJoiner || code == kZeroWidthJoiner;
}

inline bool TypesText(const QKeyEvent& key) {
    if ((key.modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) != 0) {
        return false;
    }
    const QList<uint> codes = key.text().toUcs4();
    return !codes.isEmpty() && std::ranges::all_of(codes, [](uint code) { return Typable(code); });
}

}  
