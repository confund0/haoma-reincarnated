
#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

#include "src/app/command_line.h"

namespace haoma::desktop::binaries {

struct File {
    QString name;
    QString path;
};

struct Programs {
    QString appFile;
    QString keeperProgram;
};
[[nodiscard]] QList<File> Files(const CommandLine& line, const Programs& programs);

[[nodiscard]] QJsonObject HashFiles(const QList<File>& files);

}  
