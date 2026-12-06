#include "DisplayMapper.h"

#include <algorithm>
#include <utility>

namespace mdedit
{
    namespace
    {

        void append(DisplayBlock &block, QStringView text, InlineStyles styles, std::optional<SourceRange> source, qsizetype footnoteTarget = -1)
        {
            if (!text.isEmpty())
            {
                block.spans.append({block.text.size(), text.size(), styles, source, footnoteTarget});
                block.text.append(text);
            }
        }

        void appendSpans(DisplayBlock &display, QStringView source, const QList<SyntaxSpan> &spans)
        {
            for (const auto &span : spans)
            {
                QStringView text = span.replacement;
                if (span.replacement.isNull() && span.source)
                {
                    text = source.sliced(span.source->start, span.source->end - span.source->start);
                }
                append(display, text, span.styles, span.source, span.footnoteTarget);
            }
        }

        DisplayBlock mapSpans(DisplayBlock display, QStringView source);

        QList<DisplayCell> projectCells(QStringView source, const QList<TableCell> &row)
        {
            QList<DisplayCell> cells;
            cells.reserve(row.size());
            for (const auto &cell : row)
            {
                DisplayBlock text;
                text.source = cell.source;
                appendSpans(text, source, cell.spans);
                if (cell.source)
                {
                    text = mapSpans(std::move(text), source);
                }
                cells.append({std::move(text.text), std::move(text.spans), cell.source});
            }
            return cells;
        }

        DisplayBlock project(QStringView source, const SyntaxBlock &block)
        {
            DisplayBlock display;
            display.style = block.style;
            display.source = block.source;
            display.language = block.language;
            appendSpans(display, source, block.spans);
            if (block.table)
            {
                DisplayTable table;
                table.columns = block.table->columns;
                for (const auto &row : block.table->rows)
                {
                    table.rows.append(projectCells(source, row));
                }
                display.table = std::move(table);
            }
            return display;
        }

        DisplayBlock projectTableRow(QStringView source, const SyntaxBlock &block, qsizetype row)
        {
            DisplayBlock display;
            display.style = block.style;
            display.style.compact = true;
            display.style.footnoteLabel &= row == 0;
            if (row > 0)
            {
                display.style.listLabel.clear();
                display.style.task.reset();
            }
            display.source = block.table->rowSources[row];
            display.table = DisplayTable{block.table->columns, {projectCells(source, block.table->rows[row])}, row};
            return display;
        }

        SourceRange lineBounds(QStringView source, SourceRange range)
        {
            const auto start = source.first(range.start).lastIndexOf(u'\n') + 1;
            auto       last = range.end;
            while (last > range.start && source[last - 1] == u'\n')
            {
                --last;
            }
            const auto end = source.indexOf(u'\n', last);
            return {start, end < 0 ? source.size() : end};
        }

        bool contains(SourceRange range, qsizetype offset)
        {
            return offset >= range.start && offset <= range.end;
        }

        DisplayBlock rawBlock(QStringView source, SourceRange range, BlockStyle style)
        {
            DisplayBlock block;
            block.style = std::move(style);
            block.source = range;
            block.text = source.sliced(range.start, range.end - range.start).toString();
            block.text.replace(u'\n', QChar::LineSeparator);
            block.spans.append({0, block.text.size(), {}, range});
            return block;
        }

        bool anchorLiteralLines(DisplayBlock &block, QStringView source, qsizetype syntaxStart)
        {
            const auto   bounds = *block.source;
            DisplayBlock anchored;
            anchored.style = block.style;
            anchored.source = bounds;
            anchored.language = block.language;
            auto rawStart = bounds.start;
            if (block.style.kind == BlockKind::Code)
            {
                const auto code = source.sliced(syntaxStart, bounds.end - syntaxStart);
                if (code.startsWith(u"```") || code.startsWith(u"~~~"))
                {
                    const auto openingEnd = source.indexOf(u'\n', syntaxStart);
                    if (openingEnd >= 0 && openingEnd < bounds.end)
                    {
                        rawStart = openingEnd + 1;
                    }
                }
            }
            qsizetype textStart = 0;
            for (;;)
            {
                const auto nextTextLine = block.text.indexOf(QChar::LineSeparator, textStart);
                const auto textEnd = nextTextLine < 0 ? block.text.size() : nextTextLine;
                const auto line = QStringView(block.text).sliced(textStart, textEnd - textStart);
                for (;;)
                {
                    const auto nextRawLine = source.indexOf(u'\n', rawStart);
                    const auto rawEnd = nextRawLine < 0 ? bounds.end : qMin(nextRawLine, bounds.end);
                    if (source.sliced(rawStart, rawEnd - rawStart).endsWith(line))
                    {
                        if (block.text.isEmpty())
                        {
                            anchored.spans.append({0, 0, {}, SourceRange{rawEnd, rawEnd}});
                        }
                        else
                        {
                            append(anchored, line, {}, SourceRange{rawEnd - line.size(), rawEnd});
                        }
                        if (nextTextLine < 0)
                        {
                            block = std::move(anchored);
                            return true;
                        }
                        if (rawEnd == bounds.end)
                        {
                            return false;
                        }
                        append(anchored, u"\u2028", {}, SourceRange{rawEnd, rawEnd + 1});
                        rawStart = rawEnd + 1;
                        break;
                    }
                    if (rawEnd == bounds.end)
                    {
                        return false;
                    }
                    rawStart = rawEnd + 1;
                }
                textStart = textEnd + 1;
            }
        }

        void splitReplacement(DisplayBlock &display, QStringView source, QStringView text, const DisplaySpan &span)
        {
            const auto range = *span.source;
            const auto raw = source.sliced(range.start, range.end - range.start);
            if (span.styles.testFlag(InlineStyle::Footnote))
            {
                append(display, text, span.styles, range, span.footnoteTarget);
                return;
            }
            if (text.size() != raw.size() && raw.startsWith(u'&') && raw.endsWith(u';'))
            {
                append(display, text, span.styles, range);
                return;
            }
            qsizetype prefix = 0;
            while (prefix < qMin(text.size(), raw.size()) && text[prefix] == raw[prefix])
            {
                ++prefix;
            }
            qsizetype suffix = 0;
            while (suffix < qMin(text.size(), raw.size()) - prefix && text[text.size() - suffix - 1] == raw[raw.size() - suffix - 1])
            {
                ++suffix;
            }
            append(display, text.first(prefix), span.styles, SourceRange{range.start, range.start + prefix});
            // Markdown turns a newline inside inline code into a space. While editing, each line of
            // the file keeps its own row, so show it as a line break instead.
            auto       middle = text.sliced(prefix, text.size() - prefix - suffix).toString();
            const auto rawMiddle = raw.sliced(prefix, raw.size() - prefix - suffix);
            if (middle.size() == rawMiddle.size())
            {
                for (qsizetype i = 0; i < middle.size(); ++i)
                {
                    if (rawMiddle[i] == u'\n' && middle[i] == u' ')
                    {
                        middle[i] = QChar::LineSeparator;
                    }
                }
            }
            else if (middle == u" " && rawMiddle.contains(u'\n'))
            {
                middle = QChar::LineSeparator;
            }
            append(display, middle, span.styles, SourceRange{range.start + prefix, range.end - suffix});
            append(display, text.last(suffix), span.styles, SourceRange{range.end - suffix, range.end});
        }

        void inferSpans(DisplayBlock &block, QStringView source)
        {
            auto previous = block.source->start;
            for (qsizetype i = 0; i < block.spans.size(); ++i)
            {
                auto &span = block.spans[i];
                if (!span.source || span.source->start < previous || span.source->end > block.source->end)
                {
                    const auto next = std::find_if(block.spans.cbegin() + i + 1, block.spans.cend(), [previous, &block](const auto &candidate) {
                        return candidate.source && candidate.source->start >= previous && candidate.source->end <= block.source->end;
                    });
                    const auto end = next == block.spans.cend() ? block.source->end : next->source->start;
                    const auto newline = source.indexOf(u'\n', previous);
                    if (span.length == 1 && newline >= previous && newline < end && (block.text[span.start] == u' ' || block.text[span.start] == QChar::LineSeparator))
                    {
                        // While editing, each line of the file keeps its own row, as in a word
                        // processor, so a soft break shows as a line break rather than a space.
                        block.text[span.start] = QChar::LineSeparator;
                        span.source = SourceRange{newline, newline + 1};
                    }
                    else
                    {
                        span.source = SourceRange{previous, end};
                    }
                }
                previous = span.source->end;
            }
        }

        DisplayBlock mapSpans(DisplayBlock display, QStringView source)
        {
            inferSpans(display, source);
            DisplayBlock result;
            result.style = display.style;
            result.source = display.source;
            result.language = display.language;
            auto previous = display.source->start;
            for (const auto &span : display.spans)
            {
                // Markdown drops spaces before a line break. Show them so a space typed at the end
                // of a line appears at once.
                if (span.source && span.source->start > previous && span.source->start < source.size() && source[span.source->start] == u'\n')
                {
                    const auto gap = source.sliced(previous, span.source->start - previous);
                    if (std::all_of(gap.cbegin(), gap.cend(), [](QChar ch) {
                            return ch == u' ' || ch == u'\t';
                        }))
                    {
                        append(result, gap, {}, SourceRange{previous, span.source->start});
                    }
                }
                splitReplacement(result, source, QStringView(display.text).sliced(span.start, span.length), span);
                if (span.source)
                {
                    previous = qMax(previous, span.source->end);
                }
            }
            return result;
        }

        // Markdown drops whitespace at the end of a block, so a space just typed there would not
        // appear until the next word. Show it while editing so the caret moves as the user types.
        void appendTrailingSpace(DisplayBlock &block, QStringView source, SourceRange bounds)
        {
            auto end = bounds.start;
            for (const auto &span : block.spans)
            {
                if (span.source)
                {
                    end = qMax(end, span.source->end);
                }
            }
            if (end >= bounds.end)
            {
                return;
            }
            const auto rest = source.sliced(end, bounds.end - end);
            if (std::all_of(rest.cbegin(), rest.cend(), [](QChar ch) {
                    return ch == u' ' || ch == u'\t';
                }))
            {
                append(block, rest, {}, SourceRange{end, bounds.end});
            }
        }

        DisplayBlock editingBlock(QStringView source, const SyntaxBlock &block, SourceRange bounds)
        {
            auto display = project(source, block);
            display.source = bounds;
            // Text typed on an empty line right after a block usually joins the block. Put that
            // line where the block's next line will be, so the text does not jump when it joins.
            if (bounds.end < source.size())
            {
                const auto next = source.indexOf(u'\n', bounds.end + 1);
                const auto line = source.sliced(bounds.end + 1, (next < 0 ? source.size() : next) - bounds.end - 1);
                display.style.flush = line.trimmed().isEmpty();
            }
            if ((block.style.kind == BlockKind::Code || block.style.kind == BlockKind::Raw) && anchorLiteralLines(display, source, block.source->start))
            {
                return display;
            }
            if (display.text.isEmpty() && block.style.kind != BlockKind::ThematicBreak)
            {
                display.spans.append({0, 0, {}, SourceRange{bounds.end, bounds.end}});
                return display;
            }
            auto mapped = mapSpans(std::move(display), source);
            if (block.style.kind == BlockKind::Paragraph || block.style.kind == BlockKind::Heading)
            {
                appendTrailingSpace(mapped, source, bounds);
            }
            return mapped;
        }

        DisplayBlock fragment(const DisplayBlock &block, SourceRange range)
        {
            DisplayBlock part;
            part.style = block.style;
            part.source = range;
            const auto first = DisplayMapper::toDisplay(block, range.start);
            const auto last = DisplayMapper::toDisplay(block, range.end);
            for (const auto &span : block.spans)
            {
                const auto start = qMax(first, span.start);
                const auto end = qMin(last, span.start + span.length);
                if (start >= end)
                {
                    continue;
                }
                auto source = span.source;
                if (source && source->end - source->start == span.length)
                {
                    const auto rawStart = source->start;
                    source = SourceRange{rawStart + start - span.start, rawStart + end - span.start};
                }
                append(part, QStringView(block.text).sliced(start, end - start), span.styles, source, span.footnoteTarget);
            }
            return part;
        }

        void appendWithImages(QList<DisplayBlock> &result, DisplayBlock block, const SyntaxBlock &syntax)
        {
            if (!block.source || block.style.kind == BlockKind::Table)
            {
                result.append(std::move(block));
                return;
            }
            const auto bounds = *block.source;
            auto       start = bounds.start;
            auto       style = block.style;
            bool       split = false;
            const auto add = [&](DisplayBlock part) {
                part.style = style;
                if (!part.imageSource.isEmpty())
                {
                    part.style.kind = BlockKind::Image;
                }
                result.append(std::move(part));
                style.listLabel.clear();
                style.task.reset();
                style.footnoteLabel = false;
            };
            for (const auto &element : syntax.elements)
            {
                const auto image = element.range;
                if (!element.styles.testFlag(InlineStyle::Image) || element.destination.isEmpty() || image.start < start || image.end > bounds.end)
                {
                    continue;
                }
                auto prefix = fragment(block, {start, image.start});
                if (!prefix.text.trimmed().isEmpty())
                {
                    add(std::move(prefix));
                }
                auto preview = fragment(block, image);
                preview.imageSource = element.destination;
                add(std::move(preview));
                start = image.end;
                split = true;
            }
            if (!split)
            {
                result.append(std::move(block));
            }
            else if (start < bounds.end)
            {
                auto suffix = fragment(block, {start, bounds.end});
                if (!suffix.text.trimmed().isEmpty())
                {
                    add(std::move(suffix));
                }
            }
        }

    } // namespace

    QList<DisplayBlock> DisplayMapper::formatted(QStringView source, const SyntaxMap &syntax)
    {
        QList<DisplayBlock> result;
        result.reserve(syntax.size());
        for (const auto &block : syntax)
        {
            appendWithImages(result, project(source, block), block);
        }
        return result;
    }

    QList<DisplayBlock> DisplayMapper::raw(QStringView source)
    {
        QList<DisplayBlock> result;
        qsizetype           start = 0;
        for (qsizetype end = 0; end <= source.size(); ++end)
        {
            const bool atEnd = end == source.size();
            if (!atEnd && source[end] != u'\r' && source[end] != u'\n')
            {
                continue;
            }
            DisplayBlock block;
            block.style.compact = true;
            block.source = SourceRange{start, end};
            block.text = source.sliced(start, end - start).toString();
            block.spans.append({0, end - start, {}, SourceRange{start, end}});
            result.append(std::move(block));
            if (!atEnd && source[end] == u'\r' && end + 1 < source.size() && source[end + 1] == u'\n')
            {
                ++end;
            }
            start = end + 1;
        }
        return result;
    }

    QList<DisplayBlock> DisplayMapper::editable(QStringView source, const SyntaxMap &syntax)
    {
        QList<DisplayBlock> result;
        qsizetype           nextLine = 0;
        const auto          appendGaps = [&](qsizetype before) {
            while (nextLine < before && nextLine <= source.size())
            {
                const auto        newline = source.indexOf(u'\n', nextLine);
                const auto        end = newline < 0 ? source.size() : newline;
                const SourceRange range{nextLine, end};
                BlockStyle        style;
                style.compact = true;
                if (source.sliced(nextLine, end - nextLine).trimmed().isEmpty())
                {
                    result.append(rawBlock(source, range, style));
                }
                nextLine = end + 1;
            }
        };
        QList<const SyntaxBlock *> inSourceOrder;
        for (const auto &block : syntax)
        {
            if (block.source)
            {
                inSourceOrder.append(&block);
            }
        }
        std::stable_sort(inSourceOrder.begin(), inSourceOrder.end(), [](const auto *a, const auto *b) {
            if (a->source->start == b->source->start)
            {
                return a->source->end < b->source->end;
            }
            return a->source->start < b->source->start;
        });
        for (const auto *block : std::as_const(inSourceOrder))
        {
            auto bounds = lineBounds(source, *block->source);
            if (bounds.start < nextLine)
            {
                // A container-only item may share the line with its first child.
                if (!block->spans.isEmpty() && !result.isEmpty() && result.constLast().text.isEmpty() && result.constLast().source && result.constLast().source->start == bounds.start)
                {
                    result.removeLast();
                }
                else
                {
                    continue;
                }
            }
            appendGaps(bounds.start);
            if (block->table)
            {
                for (qsizetype row = 0; row < block->table->rows.size(); ++row)
                {
                    result.append(projectTableRow(source, *block, row));
                }
            }
            else
            {
                appendWithImages(result, editingBlock(source, *block, bounds), *block);
            }
            nextLine = bounds.end + 1;
        }
        appendGaps(source.size() + 1);
        if (result.isEmpty())
        {
            result.append(rawBlock(source, {source.size(), source.size()}, {}));
        }
        return result;
    }

    DisplayRegion DisplayMapper::region(QStringView source, const SyntaxMap &syntax, qsizetype position)
    {
        const auto         line = lineBounds(source, {position, position});
        const SyntaxBlock *selected = nullptr;
        for (const auto &block : syntax)
        {
            if (!block.source || block.source->start > line.end)
            {
                break;
            }
            if (block.source->end < line.start || !contains(lineBounds(source, *block.source), position))
            {
                continue;
            }
            if (!selected || (selected->spans.isEmpty() && !block.spans.isEmpty() && lineBounds(source, *selected->source).start == lineBounds(source, *block.source).start))
            {
                selected = &block;
            }
        }
        if (selected)
        {
            if (selected->table)
            {
                const auto &rows = selected->table->rowSources;
                const auto  row = std::lower_bound(rows.cbegin(), rows.cend(), position, [](SourceRange range, qsizetype offset) {
                    return range.end < offset;
                });
                if (row != rows.cend() && contains(*row, position))
                {
                    return {*row, {projectTableRow(source, *selected, row - rows.cbegin())}};
                }
                return {line, {}};
            }
            const auto    bounds = lineBounds(source, *selected->source);
            DisplayRegion result{bounds, {}};
            appendWithImages(result.blocks, editingBlock(source, *selected, bounds), *selected);
            return result;
        }

        DisplayRegion result{line, {}};
        if (source.sliced(line.start, line.end - line.start).trimmed().isEmpty())
        {
            BlockStyle style;
            style.compact = true;
            result.blocks.append(rawBlock(source, line, style));
        }
        return result;
    }

    DisplayRegion DisplayMapper::rawLine(QStringView source, qsizetype position)
    {
        const auto range = lineBounds(source, {position, position});
        BlockStyle style;
        style.compact = true;
        return {range, {rawBlock(source, range, style)}};
    }

    namespace
    {

        qsizetype sourceOffset(const auto &block, qsizetype offset, Boundary affinity)
        {
            auto previous = block.source ? block.source->start : 0;
            for (const auto &span : block.spans)
            {
                if (!span.source)
                {
                    continue;
                }
                const auto range = *span.source;
                if (offset <= span.start)
                {
                    return affinity == Boundary::Before && span.start > 0 ? previous : range.start;
                }
                if (offset < span.start + span.length)
                {
                    const auto inside = offset - span.start;
                    if (span.length == range.end - range.start)
                    {
                        return range.start + inside;
                    }
                    return inside * 2 < span.length ? range.start : range.end;
                }
                if (offset == span.start + span.length && affinity == Boundary::Before)
                {
                    return range.end;
                }
                previous = range.end;
            }
            return previous;
        }

        qsizetype displayOffset(const auto &block, qsizetype offset)
        {
            for (const auto &span : block.spans)
            {
                if (!span.source)
                {
                    continue;
                }
                if (offset <= span.source->start)
                {
                    return span.start;
                }
                if (offset < span.source->end)
                {
                    const auto length = span.source->end - span.source->start;
                    const auto inside = offset - span.source->start;
                    if (length == span.length)
                    {
                        return span.start + inside;
                    }
                    return inside * 2 < length ? span.start : span.start + span.length;
                }
            }
            return block.text.size();
        }

    } // namespace

    qsizetype DisplayMapper::toSource(const DisplayBlock &block, qsizetype offset, Boundary affinity)
    {
        return sourceOffset(block, offset, affinity);
    }

    qsizetype DisplayMapper::toDisplay(const DisplayBlock &block, qsizetype offset)
    {
        return displayOffset(block, offset);
    }

    qsizetype DisplayMapper::toSource(const DisplayCell &cell, qsizetype offset, Boundary affinity)
    {
        return sourceOffset(cell, offset, affinity);
    }

    qsizetype DisplayMapper::toDisplay(const DisplayCell &cell, qsizetype offset)
    {
        return displayOffset(cell, offset);
    }

} // namespace mdedit
