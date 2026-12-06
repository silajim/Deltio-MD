#include "SourcePositionMap.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace mdedit {

SourcePositionMap::SourcePositionMap(QStringView source)
{
    Line line;
    for (qsizetype offset = 0; offset < source.size();) {
        const QChar character = source[offset++];
        if (character == u'\r' || character == u'\n') {
            if (character == u'\r' && offset < source.size() && source[offset] == u'\n') {
                ++offset;
            }
            m_lines.append(std::move(line));
            line = Line { };
            line.start = offset;
            continue;
        }

        qsizetype byteWidth = 1;
        if (character.isHighSurrogate() && offset < source.size()
            && source[offset].isLowSurrogate()) {
            ++offset;
            byteWidth = 4;
        } else if (character.unicode() >= 0x80 && !character.isSurrogate()) {
            byteWidth = character.unicode() < 0x800 ? 2 : 3;
        }
        const auto byteStart = line.byteLength;
        line.byteLength += byteWidth;
        if (byteWidth > 1) {
            line.multibyteCharacters.append({ byteStart, line.byteLength, offset - line.start });
        }
    }
    m_lines.append(std::move(line));
}

std::optional<qsizetype> SourcePositionMap::offsetAtByteBoundary(
    int lineNumber, qsizetype byteBoundary) const
{
    if (lineNumber < 1 || lineNumber > m_lines.size()) {
        return std::nullopt;
    }
    const auto& line = m_lines[lineNumber - 1];
    if (byteBoundary < 0 || byteBoundary > line.byteLength) {
        return std::nullopt;
    }

    const auto first = line.multibyteCharacters.cbegin();
    const auto last = line.multibyteCharacters.cend();
    const auto next = std::partition_point(first, last,
        [byteBoundary](const auto& character) { return character.byteEnd <= byteBoundary; });
    if (next != last && byteBoundary > next->byteStart) {
        return std::nullopt;
    }
    if (next == first) {
        return line.start + byteBoundary;
    }
    const auto& previous = *std::prev(next);
    return line.start + previous.utf16End + (byteBoundary - previous.byteEnd);
}

std::optional<SourceRange> SourcePositionMap::range(
    int startLine, int startColumn, int endLine, int endColumn) const
{
    if (startColumn < 1) {
        return std::nullopt;
    }
    const auto start = offsetAtByteBoundary(startLine, startColumn - 1);
    const auto end = offsetAtByteBoundary(endLine, endColumn);
    if (!start || !end || *end < *start) {
        return std::nullopt;
    }
    return SourceRange { *start, *end };
}

} // namespace mdedit
