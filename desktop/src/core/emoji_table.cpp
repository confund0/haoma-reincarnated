
#include "src/core/emoji_table.h"

#include <QStringList>

#include <algorithm>

namespace haoma::desktop::emoji {
namespace {

QStringList SplitLower(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()))
        .toLower()
        .split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

bool PartOfOne(const QString& term, const QStringList& parts) {
    return std::ranges::any_of(parts, [&term](const QString& part) { return part.contains(term); });
}

}  

QList<const Emoji*> Search(const QString& query) {
    const QStringList terms = query.toLower().simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QList<const Emoji*> found;
    if (terms.isEmpty()) {
        return found;
    }
    for (const Category& category : Categories()) {
        for (const Emoji& row : category.rows) {
            const QStringList words = SplitLower(row.words);
            const QStringList faces = SplitLower(row.faces);
            const bool all = std::ranges::all_of(
                terms, [&](const QString& term) { return PartOfOne(term, words) || PartOfOne(term, faces); });
            if (all) {
                found.append(&row);
            }
        }
    }
    return found;
}

}  
