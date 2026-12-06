#pragma once

#include "SourcePositionMap.h"

#include <QFlags>
#include <QString>

namespace mdedit {

enum class BlockKind { Paragraph, Heading, Code, ThematicBreak, Raw, Image, Table };

enum class InlineStyle {
    Bold = 1,
    Italic = 2,
    Strike = 4,
    Code = 8,
    Link = 16,
    Image = 64,
    Footnote = 128,
};
Q_DECLARE_FLAGS(InlineStyles, InlineStyle)

struct TaskCheckbox {
    qsizetype position;
    bool checked;
};

struct BlockStyle {
    BlockKind kind = BlockKind::Paragraph;
    int headingLevel = 0;
    int quoteDepth = 0;
    int listDepth = 0;
    QString listLabel;
    bool compact = false;
    std::optional<TaskCheckbox> task { };
    int footnote = 0;
    bool footnoteLabel = false;
    // No spacing below the block, because an empty line follows it and spaces it already.
    bool flush = false;
};

struct SyntaxSpan {
    std::optional<SourceRange> source;
    InlineStyles styles;
    // A null string selects the source slice. cmark literals cover decoded and uncertain spans.
    QString replacement;
    qsizetype footnoteTarget = -1;
};

struct SyntaxElement {
    SourceRange range;
    QList<SourceRange> markers;
    InlineStyles styles;
    QString destination { };
};

enum class ColumnAlignment { Left, Center, Right };

struct TableCell {
    std::optional<SourceRange> source;
    QList<SyntaxSpan> spans;
};

struct SyntaxTable {
    QList<ColumnAlignment> columns;
    QList<QList<TableCell>> rows;
    QList<SourceRange> rowSources;
};

struct SyntaxBlock {
    BlockStyle style;
    std::optional<SourceRange> source;
    // Retained source spans are ordered. Markdown delimiters lie in the omitted source gaps.
    QList<SyntaxSpan> spans;
    QList<SyntaxElement> elements;
    QString language { };
    std::optional<SyntaxTable> table { };
};

using SyntaxMap = QList<SyntaxBlock>;

} // namespace mdedit
