
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>

#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

#include "src/core/events_map.h"
#include "src/core/screens.h"

namespace haoma::desktop::dev {

QString ToQString(std::string_view text);
std::string_view View(const QByteArray& utf8);
QString SourceWord(Source source);
bool IsLabel(const QString& word);
bool IsNotesCount(const QString& key);
bool IsNotesKeyList(const QString& key);

enum class Verb : std::uint8_t {
    System,
    Person,
    Request,
    Keeper,
    Haoma,
    Disk,
    ExpectSent,
    ExpectNothingSent,
    ExpectStale,
    ExpectState,
};

struct Step {
    int line = 0;
    Verb verb = Verb::System;
    Source source = Source::System;  
    QString name;                    
    QString text;                    
    QJsonObject json;                
    bool fixture = false;
    QString label;                                
    std::optional<screens::Screen> sentOn;        
    std::optional<bool> softLocked;               
    std::optional<bool> reload;                   
    std::optional<bool> check;                    
    QList<std::pair<QString, QString>> pairs;     
};

struct Parsed {
    std::optional<Step> step;  
    QString error;
};

Parsed ParseStep(int number, const QString& raw);

}  
