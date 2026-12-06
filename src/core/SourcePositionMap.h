#pragma once

#include <QList>
#include <QStringView>

#include <optional>

namespace mdedit {

struct SourceRange {
    qsizetype start;
    qsizetype end;
    bool operator==(const SourceRange&) const = default;
};

struct SourceEdit {
    SourceRange removed;
    qsizetype added;

    [[nodiscard]] qsizetype delta() const { return added - (removed.end - removed.start); }
    [[nodiscard]] qsizetype shifted(qsizetype offset) const
    {
        return offset < removed.end ? offset : offset + delta();
    }
    void shift(SourceRange& range) const { range = { shifted(range.start), shifted(range.end) }; }
    void shift(std::optional<SourceRange>& range) const
    {
        if (range) {
            shift(*range);
        }
    }
};

class SourcePositionMap {
public:
    explicit SourcePositionMap(QStringView source);

    // Lines are 1-based. The byte boundary is the number of UTF-8 bytes before it.
    [[nodiscard]] std::optional<qsizetype> offsetAtByteBoundary(
        int line, qsizetype byteBoundary) const;

    // cmark reports 1-based columns with an inclusive end. Return [start, end) in UTF-16.
    [[nodiscard]] std::optional<SourceRange> range(
        int startLine, int startColumn, int endLine, int endColumn) const;

private:
    struct MultibyteCharacter {
        qsizetype byteStart;
        qsizetype byteEnd;
        qsizetype utf16End;
    };

    struct Line {
        qsizetype start = 0;
        qsizetype byteLength = 0;
        QList<MultibyteCharacter> multibyteCharacters;
    };

    QList<Line> m_lines;
};

} // namespace mdedit
