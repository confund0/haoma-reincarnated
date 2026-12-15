
#pragma once

#include <QString>
#include <QStringList>

namespace haoma::desktop {

struct OpenTabsRead {
    QStringList keys;
    QString active;
};

class OpenTabs {
   public:
    explicit OpenTabs(QString path);

    [[nodiscard]] OpenTabsRead Read() const;
    bool Write(const QStringList& keys, const QString& active) const;
    void Delete() const;

   private:
    QString path_;
};

}  
