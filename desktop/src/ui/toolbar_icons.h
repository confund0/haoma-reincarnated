
#pragma once

#include <QColor>
#include <QIcon>

#include <cstdint>

namespace haoma::desktop {

enum class ToolIcon : std::uint8_t {
    Bold,
    Italic,
    Strike,
    Code,
    Link,
    BulletList,
    OrderedList,
    TaskList,
    Quote,
    Renumber,
    HorizontalLine,
    CodeBlock,
    Table,
    FormatTable,
    Attach,
    Search,
    Eye,
    EyeOff,
    Person,
    Plus,
    Gear,
    BellOff,
    ArrowDown,
    Timer,
    Pencil,
    Close,
    StatusLights,
    Smile,
    Send,
    ArrowUp,
    Info,
    Copy,
    QrScan,
};

[[nodiscard]] QIcon ToolbarIcon(ToolIcon kind);
[[nodiscard]] QIcon ToolbarIcon(ToolIcon kind, const QColor& colour);

}  
