
#include <QtTest/QtTest>

#include <QApplication>
#include <QDirIterator>
#include <QFile>
#include <QRegularExpression>
#include <QSet>

#include <cmath>
#include <utility>

#include "src/ui/cover_window.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/roles.h"
#include "src/ui/theme/themes.h"

namespace {

using haoma::desktop::theme::Role;
namespace theme = haoma::desktop::theme;

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

double Channel(int value) {
    constexpr double kMax = 255.0;
    constexpr double kLinearBelow = 0.04045;
    constexpr double kLinearDivisor = 12.92;
    constexpr double kOffset = 0.055;
    constexpr double kScale = 1.055;
    constexpr double kGamma = 2.4;
    const double c = value / kMax;
    return c <= kLinearBelow ? c / kLinearDivisor : std::pow((c + kOffset) / kScale, kGamma);
}

double Luminance(const QColor& color) {
    constexpr double kR = 0.2126;
    constexpr double kG = 0.7152;
    constexpr double kB = 0.0722;
    return kR * Channel(color.red()) + kG * Channel(color.green()) + kB * Channel(color.blue());
}

double Contrast(const QColor& a, const QColor& b) {
    constexpr double kFlare = 0.05;
    const double la = Luminance(a);
    const double lb = Luminance(b);
    return (std::max(la, lb) + kFlare) / (std::min(la, lb) + kFlare);
}

QString ReadFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(file.readAll());
}

QString RawStylesheet(const QString& name) { return ReadFile(QStringLiteral(":/styles/") + name); }

QString WithoutComments(const QString& qss) {
    static const QRegularExpression kComment(QStringLiteral(R"(/\*.*?\*/)"),
                                             QRegularExpression::DotMatchesEverythingOption);
    QString out = qss;
    return out.remove(kComment);
}

std::optional<Role> RoleNamed(QStringView name) {
    for (const Role role : theme::kRoles) {
        if (name == ToQString(theme::RoleName(role))) {
            return role;
        }
    }
    return std::nullopt;
}

const QList<QRegularExpression>& ColourPatterns() {
    static const QList<QRegularExpression> kPatterns = {
        QRegularExpression(QStringLiteral(R"(#[0-9A-Fa-f]{3,8}\b)")),
        QRegularExpression(QStringLiteral(R"(\b(rgba?|hsla?|hsva?)\s*\()")),
        QRegularExpression(QStringLiteral(R"(\bpalette\s*\()")),
        QRegularExpression(
            QStringLiteral(R"(:\s*(white|black|red|green|blue|cyan|magenta|yellow|gray|grey|orange|purple|)"
                           R"(brown|pink|silver|navy|teal|olive|maroon|lime|aqua|fuchsia)\b)"),
            QRegularExpression::CaseInsensitiveOption),
    };
    return kPatterns;
}

const QList<QRegularExpression>& SourceColourPatterns() {
    static const QList<QRegularExpression> kPatterns = {
        QRegularExpression(QStringLiteral(R"("[^"\n]*#[0-9A-Fa-f]{3,8}\b)")),
        QRegularExpression(QStringLiteral(R"(\b0x[0-9A-Fa-f]{6}\b)")),
        QRegularExpression(QStringLiteral(R"(\bQColor\s*[({]\s*[0-9"])")),
        QRegularExpression(QStringLiteral(R"(\bQColor::from(Rgb|Rgba|Hsv|Hsl|Cmyk|String)\w*\s*\(\s*[0-9"])")),
        QRegularExpression(QStringLiteral(
            R"(\bQt::(white|black|red|green|blue|cyan|magenta|yellow|gray|darkGray|lightGray|darkRed|)"
            R"(darkGreen|darkBlue|darkCyan|darkMagenta|darkYellow|color0|color1)\b)")),
    };
    return kPatterns;
}

}  

class ThemeTest : public QObject {
    Q_OBJECT

   private slots:
    void ThemeIdsAreUniqueAndFound();
    void UnknownIdGivesTheDefault();
    void StylesheetsAreCompiledIn();
    void EveryPlaceholderIsARole();
    void NoColourValueInStylesheets();
    void NoColourValueInSources();
    void EveryTextPairPasses();
    void EveryMarkPairPasses();
    void EveryStylesheetPairPasses();
    void EveryPalettePairPasses();
    void PaletteFollowsTheRoles();
    void ZoomScalesTheBaseFont();
    void ApplySwitchesWithoutWarnings();
};

void ThemeTest::ThemeIdsAreUniqueAndFound() {
    QSet<QString> ids;
    QSet<QString> names;
    for (const theme::Theme& item : theme::Themes()) {
        ids.insert(ToQString(item.id));
        names.insert(ToQString(item.name));
        QCOMPARE(ToQString(theme::FindTheme(ToQString(item.id)).id), ToQString(item.id));
    }
    QCOMPARE(ids.size(), static_cast<qsizetype>(theme::Themes().size()));
    QCOMPARE(names.size(), static_cast<qsizetype>(theme::Themes().size()));
    QCOMPARE(ToQString(theme::DefaultTheme().id), QStringLiteral("gruvbox"));
}

void ThemeTest::UnknownIdGivesTheDefault() {
    for (const QString& id : {QString(), QStringLiteral("dark"), QStringLiteral("GRUVBOX"), QStringLiteral(" gruvbox")}) {
        QCOMPARE(ToQString(theme::FindTheme(id).id), ToQString(theme::DefaultTheme().id));
    }
}

void ThemeTest::StylesheetsAreCompiledIn() {
    const QStringList names = theme::StylesheetNames();
    QVERIFY(names.contains(QStringLiteral("10-base.qss")));
    QVERIFY(names.contains(QStringLiteral("20-cover.qss")));
    for (const QString& name : names) {
        QVERIFY2(!RawStylesheet(name).trimmed().isEmpty(), qPrintable(name));
    }
}

void ThemeTest::EveryPlaceholderIsARole() {
    for (const QString& name : theme::StylesheetNames()) {
        for (const theme::Theme& item : theme::Themes()) {
            QStringList unknown;
            const QString filled = theme::FillStylesheet(RawStylesheet(name), item, 1.0, &unknown);
            QVERIFY2(unknown.isEmpty(), qPrintable(name + QStringLiteral(": ") + unknown.join(QLatin1Char(' '))));
            QVERIFY2(!filled.contains(QStringLiteral("{{")), qPrintable(name));
            QVERIFY2(!filled.contains(QStringLiteral("}}")), qPrintable(name));
        }
    }
    QStringList unknown;
    const QString filled = theme::FillStylesheet(u"a { color: {{no_role}}; }", theme::DefaultTheme(), 1.0, &unknown);
    QCOMPARE(unknown, QStringList{QStringLiteral("no_role")});
    QVERIFY(filled.contains(QStringLiteral("{{no_role}}")));
}

void ThemeTest::NoColourValueInStylesheets() {
    for (const QString& name : theme::StylesheetNames()) {
        const QString qss = WithoutComments(RawStylesheet(name));
        for (const QRegularExpression& pattern : ColourPatterns()) {
            const QRegularExpressionMatch match = pattern.match(qss);
            QVERIFY2(!match.hasMatch(), qPrintable(name + QStringLiteral(": ") + match.captured(0)));
        }
    }
}

void ThemeTest::NoColourValueInSources() {
    const QString themesFile = QStringLiteral("ui/theme/themes.cpp");
    const QString pictureFile = QStringLiteral("notes/notes_picture.cpp");
    int read = 0;
    QDirIterator it(QStringLiteral(HAOMA_DESKTOP_SRC_DIR), {QStringLiteral("*.h"), QStringLiteral("*.cpp")},
                    QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (path.endsWith(themesFile) || path.endsWith(pictureFile)) {
            continue;
        }
        ++read;
        const QString text = ReadFile(path);
        for (const QRegularExpression& pattern : SourceColourPatterns()) {
            const QRegularExpressionMatch match = pattern.match(text);
            QVERIFY2(!match.hasMatch(), qPrintable(path + QStringLiteral(": ") + match.captured(0)));
        }
    }
    QVERIFY(read > 3);
    QVERIFY(SourceColourPatterns().at(1).match(QStringLiteral("x = 0x1D2021;")).hasMatch());
    QVERIFY(SourceColourPatterns().at(2).match(QStringLiteral("QColor(29, 32, 33)")).hasMatch());
    QVERIFY(SourceColourPatterns().at(4).match(QStringLiteral("Qt::black")).hasMatch());
    QVERIFY(ColourPatterns().at(0).match(QStringLiteral("color: #fff;")).hasMatch());
    QVERIFY(ColourPatterns().at(3).match(QStringLiteral("color: White;")).hasMatch());
    QVERIFY(!ColourPatterns().at(3).match(QStringLiteral("background: transparent;")).hasMatch());
}

void ThemeTest::EveryTextPairPasses() {
    for (const theme::Theme& item : theme::Themes()) {
        for (const auto& [text, back] : theme::kTextPairs) {
            const double ratio = Contrast(theme::Color(item, text), theme::Color(item, back));
            QVERIFY2(ratio >= theme::kMinTextContrast,
                     qPrintable(QStringLiteral("%1: %2 on %3 is %4")
                                    .arg(ToQString(item.id), ToQString(theme::RoleName(text)),
                                         ToQString(theme::RoleName(back)), QString::number(ratio, 'f', 2))));
        }
    }
}

void ThemeTest::EveryMarkPairPasses() {
    for (const theme::Theme& item : theme::Themes()) {
        for (const auto& [mark, back] : theme::kMarkPairs) {
            const double ratio = Contrast(theme::Color(item, mark), theme::Color(item, back));
            QVERIFY2(ratio >= theme::kMinMarkContrast,
                     qPrintable(QStringLiteral("%1: %2 on %3 is %4")
                                    .arg(ToQString(item.id), ToQString(theme::RoleName(mark)),
                                         ToQString(theme::RoleName(back)), QString::number(ratio, 'f', 2))));
        }
    }
}

void ThemeTest::EveryStylesheetPairPasses() {
    static const QRegularExpression kPlaceholder(QStringLiteral(R"(\{\{([a-z0-9_]+)\}\})"));
    static const QRegularExpression kRule(QStringLiteral(R"(([^{}]+)\{([^}]*)\})"));
    static const QRegularExpression kColor(QStringLiteral(R"((?:^|[;\s])color\s*:\s*@([a-z0-9_]+)@)"));
    static const QRegularExpression kBack(QStringLiteral(R"((?:^|[;\s])background(?:-color)?\s*:\s*@([a-z0-9_]+)@)"));
    int pairs = 0;
    for (const QString& name : theme::StylesheetNames()) {
        const QString qss = WithoutComments(RawStylesheet(name)).replace(kPlaceholder, QStringLiteral("@\\1@"));
        QRegularExpressionMatchIterator rules = kRule.globalMatch(qss);
        while (rules.hasNext()) {
            const QRegularExpressionMatch rule = rules.next();
            const QString body = rule.captured(2);
            const QRegularExpressionMatch color = kColor.match(body);
            const QRegularExpressionMatch back = kBack.match(body);
            if (!color.hasMatch() || !back.hasMatch()) {
                continue;
            }
            const std::optional<Role> text = RoleNamed(color.capturedView(1));
            const std::optional<Role> fill = RoleNamed(back.capturedView(1));
            if (!text || !fill) {
                QFAIL(qPrintable(QStringLiteral("not a role in ") + rule.captured(1).trimmed()));
                return;
            }
            ++pairs;
            for (const theme::Theme& item : theme::Themes()) {
                const double ratio = Contrast(theme::Color(item, *text), theme::Color(item, *fill));
                QVERIFY2(ratio >= theme::kMinTextContrast,
                         qPrintable(QStringLiteral("%1 %2: %3").arg(ToQString(item.id), rule.captured(1).trimmed(),
                                                                    QString::number(ratio, 'f', 2))));
            }
        }
    }
    QVERIFY(pairs > 5);
}

void ThemeTest::EveryPalettePairPasses() {
    const std::array<std::pair<QPalette::ColorRole, QPalette::ColorRole>, 8> kPairs = {{
        {QPalette::WindowText, QPalette::Window},
        {QPalette::Text, QPalette::Base},
        {QPalette::ButtonText, QPalette::Button},
        {QPalette::HighlightedText, QPalette::Highlight},
        {QPalette::ToolTipText, QPalette::ToolTipBase},
        {QPalette::Link, QPalette::Base},
        {QPalette::PlaceholderText, QPalette::Base},
        {QPalette::Text, QPalette::AlternateBase},
    }};
    for (const theme::Theme& item : theme::Themes()) {
        const QPalette palette = theme::PaletteFor(item);
        for (const QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive}) {
            for (const auto& [text, back] : kPairs) {
                const double ratio = Contrast(palette.color(group, text), palette.color(group, back));
                QVERIFY2(ratio >= theme::kMinTextContrast,
                         qPrintable(QStringLiteral("%1: palette pair %2/%3 is %4")
                                        .arg(ToQString(item.id), QString::number(text), QString::number(back),
                                             QString::number(ratio, 'f', 2))));
            }
        }
    }
}

void ThemeTest::PaletteFollowsTheRoles() {
    for (const theme::Theme& item : theme::Themes()) {
        const QPalette palette = theme::PaletteFor(item);
        for (const QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
            QCOMPARE(palette.color(group, QPalette::Window), theme::Color(item, Role::BgBase));
            QCOMPARE(palette.color(group, QPalette::Base), theme::Color(item, Role::BgField));
            QCOMPARE(palette.color(group, QPalette::Highlight), theme::Color(item, Role::SelBg));
            QCOMPARE(palette.color(group, QPalette::HighlightedText), theme::Color(item, Role::SelFg));
        }
        QCOMPARE(palette.color(QPalette::Active, QPalette::Text), theme::Color(item, Role::FgPrimary));
        QCOMPARE(palette.color(QPalette::Disabled, QPalette::Text), theme::Color(item, Role::FgDim));
    }
}

void ThemeTest::ZoomScalesTheBaseFont() {
    const QString qss = QStringLiteral("a { font-size: {{base_font_size}}pt; }");
    QVERIFY(theme::FillStylesheet(qss, theme::DefaultTheme(), 1.0).contains(QStringLiteral("11.0pt")));
    QCOMPARE(theme::FontSize(1.0), QStringLiteral("11.0pt"));
    constexpr double kLarger = 1.5;
    QVERIFY(theme::FillStylesheet(qss, theme::DefaultTheme(), kLarger).contains(QStringLiteral("16.5pt")));
    QVERIFY(theme::FillStylesheet(qss, theme::DefaultTheme(), haoma::desktop::SettingsPart::kMinZoom)
                .contains(QStringLiteral("5.5pt")));
}

namespace {
QStringList gWarnings;
void Collect(QtMsgType type, const QMessageLogContext& context, const QString& msg) {
    const bool platform = msg.contains(QStringLiteral("does not support propagateSizeHints"));
    if (type != QtDebugMsg && type != QtInfoMsg && !platform) {
        gWarnings.append(QString::fromLatin1(context.category != nullptr ? context.category : "") +
                         QStringLiteral(": ") + msg);
    }
}
}  

void ThemeTest::ApplySwitchesWithoutWarnings() {
    auto* app = qobject_cast<QApplication*>(QCoreApplication::instance());
    QVERIFY(app != nullptr);
    haoma::desktop::Store store;
    haoma::desktop::CoverWindow window(&store, [](std::string_view, const QJsonObject&) {},
                                       [](std::string_view, const QJsonObject&) { return QString(); },
                                       {QStringLiteral("notes"), QStringLiteral("trash")});
    window.show();
    gWarnings.clear();
    const QtMessageHandler previous = qInstallMessageHandler(Collect);
    for (const double zoom : {1.0, haoma::desktop::SettingsPart::kMaxZoom}) {
        for (const theme::Theme& item : theme::Themes()) {
            theme::Apply(*app, item, zoom);
            QCoreApplication::processEvents();
            window.update();
            QCoreApplication::processEvents();
            QCOMPARE(QApplication::palette().color(QPalette::Window), theme::Color(item, Role::BgBase));
            QVERIFY(!app->styleSheet().contains(QStringLiteral("{{")));
            QVERIFY(app->styleSheet().contains(theme::Color(item, Role::BgField).name()));
        }
    }
    qInstallMessageHandler(previous);
    QVERIFY2(gWarnings.isEmpty(), qPrintable(gWarnings.join(QLatin1Char('\n'))));
}

QTEST_MAIN(ThemeTest)
#include "theme_test.moc"
