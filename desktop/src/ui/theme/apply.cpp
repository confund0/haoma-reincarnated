
#include "src/ui/theme/apply.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLoggingCategory>
#include <QRegularExpression>

namespace haoma::desktop::theme {
namespace {

Q_LOGGING_CATEGORY(lcTheme, "haoma.theme")

constexpr QLatin1StringView kStylesDir(":/styles");
constexpr QLatin1StringView kBaseFontSize("base_font_size");
constexpr QLatin1StringView kSmallFontSize("small_font_size");
constexpr double kSmallScale = 0.9;
constexpr QLatin1StringView kNameFontSize("name_font_size");
constexpr double kNameScale = 1.15;
constexpr QLatin1StringView kGlyphFontSize("glyph_font_size");
constexpr double kGlyphScale = 1.6;

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

}  

QColor Color(const Theme& theme, Role role) { return QColor::fromRgb(theme.Rgb(role)); }

QString FontSize(double zoom) { return QString::number(kBaseFontPt * zoom, 'f', 1) + QStringLiteral("pt"); }

QStringList StylesheetNames() {
    QStringList names = QDir(kStylesDir).entryList({QStringLiteral("*.qss")}, QDir::Files, QDir::Name);
    return names;
}

QString CompiledStylesheets() {
    QString all;
    for (const QString& name : StylesheetNames()) {
        QFile file(QString(kStylesDir) + QLatin1Char('/') + name);
        if (!file.open(QIODevice::ReadOnly)) {
            qCWarning(lcTheme) << "stylesheet not readable:" << name;
            continue;
        }
        all += QString::fromUtf8(file.readAll());
        all += QLatin1Char('\n');
    }
    return all;
}

QString FillStylesheet(QStringView qss, const Theme& theme, double zoom, QStringList* unknown) {
    static const QRegularExpression kPlaceholder(QStringLiteral(R"(\{\{([a-z0-9_]+)\}\})"));
    QString out;
    out.reserve(qss.size());
    qsizetype last = 0;
    QRegularExpressionMatchIterator it = kPlaceholder.globalMatchView(qss);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        out += qss.mid(last, match.capturedStart() - last);
        last = match.capturedEnd();
        const QStringView name = match.capturedView(1);
        if (name == kBaseFontSize) {
            out += FontSize(zoom).chopped(2);
            continue;
        }
        if (name == kSmallFontSize) {
            out += FontSize(zoom * kSmallScale).chopped(2);
            continue;
        }
        if (name == kNameFontSize) {
            out += FontSize(zoom * kNameScale).chopped(2);
            continue;
        }
        if (name == kGlyphFontSize) {
            out += FontSize(zoom * kGlyphScale).chopped(2);
            continue;
        }
        bool found = false;
        for (const Role role : kRoles) {
            if (name == ToQString(RoleName(role))) {
                out += Color(theme, role).name(QColor::HexRgb);
                found = true;
                break;
            }
        }
        if (!found) {
            out += match.capturedView(0);
            if (unknown != nullptr) {
                unknown->append(name.toString());
            }
        }
    }
    out += qss.mid(last);
    return out;
}

QPalette PaletteFor(const Theme& theme) {
    QPalette palette;
    const auto set = [&palette, &theme](QPalette::ColorRole qtRole, Role role) {
        palette.setColor(qtRole, Color(theme, role));
    };
    set(QPalette::Window, Role::BgBase);
    set(QPalette::WindowText, Role::FgPrimary);
    set(QPalette::Base, Role::BgField);
    set(QPalette::AlternateBase, Role::BgBar);
    set(QPalette::Text, Role::FgPrimary);
    set(QPalette::PlaceholderText, Role::FgDim);
    set(QPalette::Button, Role::BgBar);
    set(QPalette::ButtonText, Role::FgPrimary);
    set(QPalette::BrightText, Role::FgPrimary);
    set(QPalette::Highlight, Role::SelBg);
    set(QPalette::HighlightedText, Role::SelFg);
    set(QPalette::Link, Role::FgLink);
    set(QPalette::LinkVisited, Role::FgLink);
    set(QPalette::ToolTipBase, Role::BgBanner);
    set(QPalette::ToolTipText, Role::FgPrimary);
    set(QPalette::Light, Role::BgField);
    set(QPalette::Midlight, Role::BgBanner);
    set(QPalette::Mid, Role::Divider);
    set(QPalette::Dark, Role::Divider);
    set(QPalette::Shadow, Role::Divider);
    for (const QPalette::ColorRole qtRole : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        palette.setColor(QPalette::Disabled, qtRole, Color(theme, Role::FgDim));
    }
    return palette;
}

void Apply(QApplication& app, const Theme& theme, double zoom) {
    QStringList unknown;
    const QString filled = FillStylesheet(CompiledStylesheets(), theme, zoom, &unknown);
    if (!unknown.isEmpty()) {
        qCWarning(lcTheme) << "stylesheets name roles that do not exist:" << unknown.join(QLatin1Char(' '));
    }
    QApplication::setPalette(PaletteFor(theme));
    app.setStyleSheet(filled);
    qCDebug(lcTheme) << "theme applied:" << ToQString(theme.id) << "zoom" << zoom;
}

}  
