
#pragma once

#include <QJsonObject>
#include <QString>

namespace haoma::desktop {

struct Paths {
    QString settingsFile{};
    QString dataDir{};
    QString logFile{};
    QString stateDir{};

    [[nodiscard]] static Paths Standard();
    [[nodiscard]] static Paths Under(const QString& root);
};

class LocalSettings {
   public:
    struct Saved {
        QString theme;
        double zoom = 1.0;
        bool revealOpenNote = false;
        bool restoreTabs = true;
        int noteMaxWidth = 0;
        QString noteFont;
    };

    explicit LocalSettings(QString path);

    [[nodiscard]] QJsonObject Read() const;
    [[nodiscard]] bool DebugLog() const;
    [[nodiscard]] int TrashTtlDays() const;
    bool Write(const Saved& saved);

   private:
    QString path_;
};

}  
