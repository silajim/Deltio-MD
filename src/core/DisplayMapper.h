#pragma once

#include "SyntaxMap.h"

namespace mdedit {

struct DisplaySpan {
    qsizetype start;
    qsizetype length;
    InlineStyles styles;
    std::optional<SourceRange> source;
    qsizetype footnoteTarget = -1;
};

struct DisplayCell {
    QString text;
    QList<DisplaySpan> spans;
    std::optional<SourceRange> source;
};

struct DisplayTable {
    QList<ColumnAlignment> columns;
    QList<QList<DisplayCell>> rows;
    qsizetype firstRow = 0;
};

struct DisplayBlock {
    BlockStyle style;
    QString text;
    QList<DisplaySpan> spans;
    std::optional<SourceRange> source;
    QString language { };
    QString imageSource { };
    std::optional<DisplayTable> table { };
};

enum class Boundary { Before, After };

struct DisplayRegion {
    SourceRange range;
    QList<DisplayBlock> blocks;
};

class DisplayMapper {
public:
    [[nodiscard]] static QList<DisplayBlock> formatted(QStringView source, const SyntaxMap& syntax);
    [[nodiscard]] static QList<DisplayBlock> raw(QStringView source);
    [[nodiscard]] static QList<DisplayBlock> editable(QStringView source, const SyntaxMap& syntax);
    [[nodiscard]] static DisplayRegion region(
        QStringView source, const SyntaxMap& syntax, qsizetype position);
    [[nodiscard]] static DisplayRegion rawLine(QStringView source, qsizetype position);

    [[nodiscard]] static qsizetype toSource(
        const DisplayBlock& block, qsizetype offset, Boundary affinity);
    [[nodiscard]] static qsizetype toDisplay(const DisplayBlock& block, qsizetype offset);
    [[nodiscard]] static qsizetype toSource(
        const DisplayCell& cell, qsizetype offset, Boundary affinity);
    [[nodiscard]] static qsizetype toDisplay(const DisplayCell& cell, qsizetype offset);
};

} // namespace mdedit
