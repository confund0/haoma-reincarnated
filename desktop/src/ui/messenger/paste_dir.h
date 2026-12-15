
#pragma once

#include <QImage>
#include <QString>
#include <QtGlobal>

namespace haoma::desktop::paste_dir {

void Init(const QString& instance);
void InitAt(const QString& root);
[[nodiscard]] QString Write(const QImage& image, qint64 maxBytes);
[[nodiscard]] bool Holds(const QString& path);
[[nodiscard]] bool Any();
void Empty();

}  
