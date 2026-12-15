
#include "src/core/line_diff.h"

#include <QStringList>

#include <algorithm>
#include <utility>

namespace haoma::desktop::linediff {

namespace {

QStringList SplitLines(const QString& text) {
    if (text.isEmpty()) {
        return {};
    }
    QStringList lines = text.split(QLatin1Char('\n'));
    if (text.endsWith(QLatin1Char('\n'))) {
        lines.removeLast();
    }
    for (QString& line : lines) {
        if (line.endsWith(QLatin1Char('\r'))) {
            line.chop(1);
        }
    }
    return lines;
}

struct Move {
    int prevX = 0;
    int prevY = 0;
    int x = 0;
    int y = 0;
};

int GetV(const std::vector<int>& v, int k, int offset) {
    const int idx = k + offset;
    if (idx < 0 || idx >= static_cast<int>(v.size())) {
        return -1;
    }
    return v.at(static_cast<std::size_t>(idx));
}

bool MyersScript(const QStringList& a, const QStringList& b, int cap, std::vector<DiffLine>& out) {
    const int n = static_cast<int>(a.size());
    const int m = static_cast<int>(b.size());
    const int maxD = std::min(cap, n + m);
    const int offset = maxD + 1;
    const int width = 2 * maxD + 3;
    std::vector<int> v(static_cast<std::size_t>(width), -1);
    const int bootstrap = 1 + offset;  
    v.at(static_cast<std::size_t>(bootstrap)) = 0;
    std::vector<std::vector<int>> trace;
    const int traceSize = maxD + 1;
    trace.reserve(static_cast<std::size_t>(traceSize));
    int foundD = -1;
    for (int d = 0; d <= maxD; ++d) {
        trace.push_back(v);
        for (int k = -d; k <= d; k += 2) {
            int x = 0;
            if (k == -d || (k != d && GetV(v, k - 1, offset) < GetV(v, k + 1, offset))) {
                x = GetV(v, k + 1, offset);
            } else {
                x = GetV(v, k - 1, offset) + 1;
            }
            int y = x - k;
            while (x < n && y < m && a.at(x) == b.at(y)) {
                ++x;
                ++y;
            }
            const int at = k + offset;
            v.at(static_cast<std::size_t>(at)) = x;
            if (x >= n && y >= m) {
                foundD = d;
                break;
            }
        }
        if (foundD >= 0) {
            break;
        }
    }
    if (foundD < 0) {
        return false;
    }
    std::vector<Move> moves;
    int x = n;
    int y = m;
    for (int d = foundD; d >= 1; --d) {
        const std::vector<int>& prior = trace.at(static_cast<std::size_t>(d));
        const int k = x - y;
        int prevK = 0;
        if (k == -d || (k != d && GetV(prior, k - 1, offset) < GetV(prior, k + 1, offset))) {
            prevK = k + 1;
        } else {
            prevK = k - 1;
        }
        const int prevX = GetV(prior, prevK, offset);
        const int prevY = prevX - prevK;
        while (x > prevX && y > prevY) {
            moves.push_back(Move{x - 1, y - 1, x, y});
            --x;
            --y;
        }
        moves.push_back(Move{prevX, prevY, x, y});
        x = prevX;
        y = prevY;
    }
    std::reverse(moves.begin(), moves.end());
    out.clear();
    out.reserve(moves.size());
    for (const Move& move : moves) {
        if (move.x == move.prevX + 1 && move.y == move.prevY + 1) {
            out.push_back(DiffLine{DiffLineKind::Context, a.at(move.prevX)});
        } else if (move.y == move.prevY + 1) {
            out.push_back(DiffLine{DiffLineKind::Added, b.at(move.prevY)});
        } else {
            out.push_back(DiffLine{DiffLineKind::Removed, a.at(move.prevX)});
        }
    }
    return true;
}

struct LineNumbers {
    int oldLine = 0;
    int newLine = 0;
};

std::vector<LineNumbers> NumberLines(const std::vector<DiffLine>& script) {
    std::vector<LineNumbers> numbers(script.size());
    int oldCounter = 0;
    int newCounter = 0;
    for (std::size_t i = 0; i < script.size(); ++i) {
        switch (script.at(i).kind) {
            case DiffLineKind::Context:
                ++oldCounter;
                ++newCounter;
                numbers.at(i) = LineNumbers{oldCounter, newCounter};
                break;
            case DiffLineKind::Removed:
                ++oldCounter;
                numbers.at(i) = LineNumbers{oldCounter, newCounter};
                break;
            case DiffLineKind::Added:
                ++newCounter;
                numbers.at(i) = LineNumbers{oldCounter, newCounter};
                break;
        }
    }
    return numbers;
}

struct Window {
    int lo = 0;
    int hi = 0;
};

std::vector<Window> ChangeWindows(const std::vector<DiffLine>& script, int context) {
    std::vector<Window> windows;
    const int size = static_cast<int>(script.size());
    int i = 0;
    while (i < size) {
        if (script.at(static_cast<std::size_t>(i)).kind == DiffLineKind::Context) {
            ++i;
            continue;
        }
        int blockEnd = i;
        while (blockEnd < size && script.at(static_cast<std::size_t>(blockEnd)).kind != DiffLineKind::Context) {
            ++blockEnd;
        }
        const Window window{std::max(0, i - context), std::min(size, blockEnd + context)};
        if (!windows.empty() && window.lo <= windows.back().hi) {
            windows.back().hi = std::max(windows.back().hi, window.hi);
        } else {
            windows.push_back(window);
        }
        i = blockEnd;
    }
    return windows;
}

DiffHunk BuildHunk(const std::vector<DiffLine>& script, const std::vector<LineNumbers>& numbers, Window window) {
    DiffHunk hunk;
    int oldCount = 0;
    int newCount = 0;
    bool oldStartSet = false;
    bool newStartSet = false;
    for (int i = window.lo; i < window.hi; ++i) {
        const DiffLine& line = script.at(static_cast<std::size_t>(i));
        const LineNumbers& number = numbers.at(static_cast<std::size_t>(i));
        if (line.kind != DiffLineKind::Added) {
            ++oldCount;
            if (!oldStartSet) {
                hunk.oldStart = number.oldLine;
                oldStartSet = true;
            }
        }
        if (line.kind != DiffLineKind::Removed) {
            ++newCount;
            if (!newStartSet) {
                hunk.newStart = number.newLine;
                newStartSet = true;
            }
        }
        hunk.lines.push_back(line);
    }
    hunk.oldCount = oldCount;
    hunk.newCount = newCount;
    if (!oldStartSet) {
        hunk.oldStart = numbers.at(static_cast<std::size_t>(window.lo)).oldLine;
    }
    if (!newStartSet) {
        hunk.newStart = numbers.at(static_cast<std::size_t>(window.lo)).newLine;
    }
    return hunk;
}

qsizetype CommonFirstLines(const QStringList& a, const QStringList& b) {
    const qsizetype most = std::min(a.size(), b.size());
    qsizetype count = 0;
    while (count < most && a.at(count) == b.at(count)) {
        ++count;
    }
    return count;
}

qsizetype CommonLastLines(const QStringList& a, const QStringList& b, qsizetype prefix) {
    const qsizetype most = std::min(a.size(), b.size()) - prefix;
    qsizetype count = 0;
    while (count < most && a.at(a.size() - 1 - count) == b.at(b.size() - 1 - count)) {
        ++count;
    }
    return count;
}

}  

LineDiff DiffLines(const QString& oldText, const QString& newText, int context) {
    const QStringList a = SplitLines(oldText);
    const QStringList b = SplitLines(newText);

    const qsizetype prefix = CommonFirstLines(a, b);
    const qsizetype suffix = CommonLastLines(a, b, prefix);

    const QStringList aMid = a.mid(prefix, a.size() - prefix - suffix);
    const QStringList bMid = b.mid(prefix, b.size() - prefix - suffix);

    std::vector<DiffLine> middle;
    if (!MyersScript(aMid, bMid, kDiffCap, middle)) {
        return LineDiff{.hunks = {}, .tooMany = true};
    }

    std::vector<DiffLine> script;
    script.reserve(static_cast<std::size_t>(prefix) + middle.size() + static_cast<std::size_t>(suffix));
    for (qsizetype i = 0; i < prefix; ++i) {
        script.push_back(DiffLine{DiffLineKind::Context, a.at(i)});
    }
    for (DiffLine& line : middle) {
        script.push_back(std::move(line));
    }
    for (qsizetype i = 0; i < suffix; ++i) {
        script.push_back(DiffLine{DiffLineKind::Context, a.at(a.size() - suffix + i)});
    }

    const std::vector<LineNumbers> numbers = NumberLines(script);
    const std::vector<Window> windows = ChangeWindows(script, std::max(0, context));

    LineDiff result;
    result.hunks.reserve(windows.size());
    for (const Window& window : windows) {
        result.hunks.push_back(BuildHunk(script, numbers, window));
    }
    return result;
}

namespace {

QString FormatRange(int start, int count) {
    if (count == 1) {
        return QString::number(start);
    }
    return QStringLiteral("%1,%2").arg(start).arg(count);
}

}  

QString FormatHunkHeader(const DiffHunk& hunk) {
    return QStringLiteral("@@ -%1 +%2 @@")
        .arg(FormatRange(hunk.oldStart, hunk.oldCount), FormatRange(hunk.newStart, hunk.newCount));
}

}  
