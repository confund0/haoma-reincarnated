
#pragma once

#include <QString>

#include <cstdint>
#include <vector>

namespace haoma::desktop::linediff {

enum class DiffLineKind : std::uint8_t {
    Context,  
    Removed,  
    Added,    
};

struct DiffLine {
    DiffLineKind kind = DiffLineKind::Context;
    QString text;
};

struct DiffHunk {
    int oldStart = 0;
    int oldCount = 0;
    int newStart = 0;
    int newCount = 0;
    std::vector<DiffLine> lines;
};

struct LineDiff {
    std::vector<DiffHunk> hunks;
    bool tooMany = false;
};

inline constexpr int kDiffCap = 2000;

inline constexpr int kDiffContext = 3;

[[nodiscard]] LineDiff DiffLines(const QString& oldText, const QString& newText, int context = kDiffContext);

[[nodiscard]] QString FormatHunkHeader(const DiffHunk& hunk);

}  
