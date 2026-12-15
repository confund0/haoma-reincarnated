
#pragma once

#include <QColor>
#include <QFont>
#include <QString>
#include <QTextCharFormat>

class QTextDocument;

namespace haoma::desktop::styled_text {

inline constexpr double kEmojiScale = 1.3;

[[nodiscard]] QString EmojiFamily();

[[nodiscard]] QTextCharFormat EmojiFormat(const QFont& base, double scale);

void Build(QTextDocument& document, const QString& raw, const QFont& font, const QColor& link);

}  
