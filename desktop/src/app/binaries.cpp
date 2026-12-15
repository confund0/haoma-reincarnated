
#include "src/app/binaries.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QLatin1StringView>
#include <QLoggingCategory>
#include <QStandardPaths>

namespace haoma::desktop::binaries {
namespace {

Q_LOGGING_CATEGORY(lcBinaries, "haoma.binaries")

constexpr QLatin1StringView kMissing("missing");

QString Absolute(const QString& path) { return path.isEmpty() ? path : QFileInfo(path).absoluteFilePath(); }

QString KeeperPath(const QString& program) {
    const QString found = program.isEmpty() || program.contains(QLatin1Char('/'))
                              ? program
                              : QStandardPaths::findExecutable(program);
    const QString canonical = QFileInfo(found).canonicalFilePath();
    return canonical.isEmpty() ? Absolute(found) : canonical;
}

QString BinOrSibling(const QString& given, const QString& keeperDir, QLatin1StringView name) {
    return Absolute(given.isEmpty() ? keeperDir + QLatin1Char('/') + name : given);
}

QString TorPath(const QString& given) {
    const QString bin = given.isEmpty() ? QStringLiteral("tor") : given;
    if (!bin.contains(QLatin1Char('/'))) {
        return QStandardPaths::findExecutable(bin);
    }
    return Absolute(bin);
}

QString HashOf(const QString& path) {
    if (path.isEmpty() || !QFileInfo(path).isFile()) {
        return kMissing;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        qCDebug(lcBinaries) << "cannot read" << path << ":" << file.errorString();
        return kMissing;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) {
        qCDebug(lcBinaries) << "read failed in" << path;
        return kMissing;
    }
    return QString::fromLatin1(hash.result().toHex());
}

}  

QList<File> Files(const CommandLine& line, const Programs& programs) {
    const QString keeper = KeeperPath(programs.keeperProgram);
    const QString keeperDir = QFileInfo(keeper).absolutePath();
    QList<File> files{
        {.name = QStringLiteral("haoma-notes"), .path = Absolute(programs.appFile)},
        {.name = QStringLiteral("haoma-keeper"), .path = keeper},
        {.name = QStringLiteral("haoma"), .path = BinOrSibling(line.haomaBin, keeperDir, QLatin1StringView("haoma"))},
        {.name = QStringLiteral("haomad"),
         .path = BinOrSibling(line.haomadBin, keeperDir, QLatin1StringView("haomad"))},
    };
    if (!line.systemTor) {
        files.append({.name = QStringLiteral("tor"), .path = TorPath(line.torBin)});
    }
    return files;
}

QJsonObject HashFiles(const QList<File>& files) {
    QJsonArray list;
    for (const File& file : files) {
        const QString sha256 = HashOf(file.path);
        qCDebug(lcBinaries) << "hashed" << file.name << "at" << file.path << ":" << sha256;
        list.append(QJsonObject{{QStringLiteral("name"), file.name}, {QStringLiteral("sha256"), sha256}});
    }
    return QJsonObject{{QStringLiteral("binaries"), list}};
}

}  
