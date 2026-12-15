
#include "test/window_rig.h"

#include <QApplication>
#include <QMetaMethod>
#include <QSet>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextStream>

#include <cstring>
#include <vector>

#include "src/ui/theme/style.h"

#ifndef HAOMA_WINDOW_AREAS
#error "CMakeLists.txt sets HAOMA_WINDOW_AREAS, the count of test/window_*_test.cpp"
#endif

namespace window_rig {

void WindowTest::init() {
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
    paths_ = Paths::Under(dir_->path());
    QVERIFY(QDir().mkpath(paths_.stateDir));
    QApplication::setPalette(QPalette());
    Qapp().setStyleSheet(QString());
}

namespace {

const Area*& Last() noexcept {
    static const Area* last = nullptr;
    return last;
}

}  

Area::Area(Make make) noexcept : make_(make), next_(Last()) { Last() = this; }

const Area* Area::First() noexcept { return Last(); }

namespace {

constexpr int kMostFailed = 127;
constexpr std::size_t kAreaSources = HAOMA_WINDOW_AREAS;

bool IsTest(const QMetaMethod& method) {
    if (method.methodType() != QMetaMethod::Slot || method.access() != QMetaMethod::Private ||
        method.parameterCount() != 0 || method.returnType() != QMetaType::Void) {
        return false;
    }
    const QByteArray name = method.name();
    return !name.isEmpty() && !name.endsWith("_data") && name != "initTestCase" && name != "cleanupTestCase" &&
           name != "init" && name != "cleanup";
}

QStringList Tests(const QObject& area) {
    QStringList names;
    const QMetaObject& meta = *area.metaObject();
    for (int i = 0; i < meta.methodCount(); ++i) {
        const QMetaMethod method = meta.method(i);
        if (IsTest(method)) {
            names.append(QString::fromLatin1(method.name()));
        }
    }
    return names;
}

std::vector<std::unique_ptr<QObject>> MakeAreas() {
    std::vector<std::unique_ptr<QObject>> areas;
    for (const Area* area = Area::First(); area != nullptr; area = area->Next()) {
        areas.push_back(area->MakeTests());
    }
    std::ranges::sort(areas, [](const std::unique_ptr<QObject>& lhs, const std::unique_ptr<QObject>& rhs) {
        return std::strcmp(lhs->metaObject()->className(), rhs->metaObject()->className()) < 0;
    });
    return areas;
}

}  

}  

int main(int argc, char** argv) {
    window_rig::NoHostBus();
    const QTemporaryDir qtSettings;
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, qtSettings.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, qtSettings.path());
    QApplication app(argc, argv);
    QApplication::setAttribute(Qt::AA_Use96Dpi, true);
    QApplication::setStyle(haoma::desktop::theme::NewStyle(&app));

    const QStringList args = QApplication::arguments();
    QStringList options{args.value(0)};
    QStringList names;
    for (const QString& arg : args.mid(1)) {
        (arg.startsWith(QLatin1Char('-')) ? options : names).append(arg);
    }

    const std::vector<std::unique_ptr<QObject>> areas = window_rig::MakeAreas();
    if (areas.size() != window_rig::kAreaSources) {
        qWarning().noquote() << "Areas run:" << areas.size() << "of" << window_rig::kAreaSources
                             << "window_*_test.cpp sources: a source is not built, or has no kArea";
        return 1;
    }
    std::vector<QStringList> tests;
    QSet<QString> all;
    for (const std::unique_ptr<QObject>& area : areas) {
        tests.push_back(window_rig::Tests(*area));
        for (const QString& test : tests.back()) {
            if (all.contains(test)) {
                qWarning().noquote() << "Test function in two areas:" << test;
                return 1;
            }
            all.insert(test);
        }
    }

    if (options.contains(QStringLiteral("-functions"))) {
        QTextStream out(stdout);
        for (const QStringList& own : tests) {
            for (const QString& test : own) {
                out << test << "()\n";
            }
        }
        return 0;
    }

    int failed = 0;
    QSet<QString> found;
    for (std::size_t i = 0; i < areas.size(); ++i) {
        QStringList own;
        for (const QString& name : names) {
            if (tests.at(i).contains(name.section(QLatin1Char(':'), 0, 0))) {
                own.append(name);
                found.insert(name);
            }
        }
        if (!names.isEmpty() && own.isEmpty()) {
            continue;
        }
        failed += QTest::qExec(areas.at(i).get(), options + own);
    }
    for (const QString& name : names) {
        if (!found.contains(name)) {
            qWarning().noquote() << "Unknown test function:" << name;
            ++failed;
        }
    }
    return std::min(failed, window_rig::kMostFailed);
}
