#include "Commands.h"

#include <QHash>
#include <QSet>
#include <QUrl>

#include <algorithm>
#include <utility>

namespace mdedit
{
    namespace
    {

        using ListType = Commands::ListType;

        bool space(QChar ch)
        {
            return ch == u' ' || ch == u'\t';
        }

        qsizetype skipSpace(QStringView source, qsizetype start, qsizetype end)
        {
            while (start < end && space(source[start]))
            {
                ++start;
            }
            return start;
        }

        int columns(QStringView text, int indent = 0)
        {
            for (const auto ch : text)
            {
                indent += ch == u'\t' ? 4 - indent % 4 : 1;
            }
            return indent;
        }

        QStringView slice(QStringView source, SourceRange range)
        {
            return source.sliced(range.start, range.end - range.start);
        }

        struct Line
        {
            SourceRange range;
            SourceRange quote{};
            SourceRange heading{};
            qsizetype   indentStart;
            qsizetype   marker;
            qsizetype   task;
            qsizetype   body;
            int         quoteDepth = 0;
            int         indent = 0;
            int         contentIndent = 0;
            int         headingLevel = 0;
            ListType    list = Commands::NoList;
            QChar       delimiter;
            uint        number = 0;
            bool        ordered = false;
        };

        Line scanLine(QStringView source, SourceRange range)
        {
            Line line{};
            line.range = range;
            auto       start = range.start;
            const auto end = range.end;
            for (;;)
            {
                const auto token = skipSpace(source, start, end);
                if (token >= end || source[token] != u'>' || columns(source.sliced(start, token - start)) > 3)
                {
                    break;
                }
                start = token + 1;
                if (start < end && space(source[start]))
                {
                    ++start;
                }
                line.quote = {token, start};
                ++line.quoteDepth;
            }

            line.indentStart = start;
            line.marker = skipSpace(source, start, end);
            line.indent = columns(source.sliced(start, line.marker - start));
            line.body = line.marker;
            auto markerEnd = line.marker;
            while (markerEnd < end && source[markerEnd] >= u'0' && source[markerEnd] <= u'9')
            {
                ++markerEnd;
            }
            const auto digits = markerEnd - line.marker;
            const bool ordered = digits > 0 && digits <= 9 && markerEnd < end && (source[markerEnd] == u'.' || source[markerEnd] == u')');
            const bool bullet = digits == 0 && markerEnd < end && (source[markerEnd] == u'-' || source[markerEnd] == u'+' || source[markerEnd] == u'*');
            if ((ordered || bullet) && (markerEnd + 1 == end || space(source[markerEnd + 1])))
            {
                line.list = ordered ? Commands::OrderedList : Commands::BulletList;
                line.ordered = ordered;
                line.delimiter = source[markerEnd];
                if (ordered)
                {
                    line.number = source.sliced(line.marker, digits).toUInt();
                }
                line.task = skipSpace(source, markerEnd + 1, end);
                const auto afterMarker = line.indent + static_cast<int>(digits) + 1;
                const auto padding = columns(source.sliced(markerEnd + 1, line.task - markerEnd - 1), afterMarker) - afterMarker;
                line.contentIndent = afterMarker + (padding >= 1 && padding <= 4 ? padding : 1);
                line.body = line.task;
                if (line.body + 3 <= end && source[line.body] == u'[' && source[line.body + 2] == u']' && (line.body + 3 == end || space(source[line.body + 3])))
                {
                    const auto checked = source[line.body + 1];
                    if (checked == u' ' || checked == u'x' || checked == u'X')
                    {
                        line.list = Commands::TaskList;
                        line.body = skipSpace(source, line.body + 3, end);
                    }
                }
            }

            auto headingEnd = line.body;
            while (headingEnd < end && source[headingEnd] == u'#')
            {
                ++headingEnd;
            }
            const auto hashes = headingEnd - line.body;
            if (hashes > 0 && hashes <= 6 && (headingEnd == end || space(source[headingEnd])))
            {
                line.headingLevel = static_cast<int>(hashes);
                line.heading = {line.body, skipSpace(source, headingEnd, end)};
            }
            return line;
        }

        QList<Line> linesOf(QStringView source)
        {
            QList<Line> lines;
            for (qsizetype start = 0; start <= source.size();)
            {
                const auto newline = source.indexOf(u'\n', start);
                const auto end = newline < 0 ? source.size() : newline;
                lines.append(scanLine(source, {start, end}));
                start = end + 1;
            }
            return lines;
        }

        Line lineAt(QStringView source, qsizetype position)
        {
            const auto start = source.first(position).lastIndexOf(u'\n') + 1;
            const auto newline = source.indexOf(u'\n', position);
            return scanLine(source, {start, newline < 0 ? source.size() : newline});
        }

        qsizetype lineIndex(const QList<Line> &lines, qsizetype position)
        {
            const auto after = std::upper_bound(lines.cbegin(), lines.cend(), position, [](qsizetype offset, const Line &line) {
                return offset < line.range.start;
            });
            return qMax<qsizetype>(0, after - lines.cbegin() - 1);
        }

        SourceRange selectedLines(const QList<Line> &lines, SourceRange selection)
        {
            return {lineIndex(lines, selection.start), lineIndex(lines, qMax(selection.start, selection.end - 1)) + 1};
        }

        const SyntaxBlock *blockAt(const SyntaxMap &syntax, const Line &line)
        {
            for (const auto &block : syntax)
            {
                if (block.source && block.source->start <= line.range.end && block.source->end >= line.body)
                {
                    return &block;
                }
            }
            return nullptr;
        }

        bool literalBlock(const SyntaxBlock *block)
        {
            return block && (block->style.kind == BlockKind::Code || block->style.kind == BlockKind::Raw || block->style.kind == BlockKind::Table);
        }

        bool contains(SourceRange range, SourceRange selection)
        {
            if (selection.start == selection.end)
            {
                return selection.start > range.start && selection.end < range.end;
            }
            return selection.start >= range.start && selection.end <= range.end;
        }

        const SyntaxElement *elementAt(const SyntaxMap &syntax, InlineStyle style, SourceRange selection)
        {
            const SyntaxElement *closest = nullptr;
            for (const auto &block : syntax)
            {
                for (const auto &element : block.elements)
                {
                    if (element.styles.testFlag(style) && contains(element.range, selection) && (!closest || element.range.end - element.range.start < closest->range.end - closest->range.start))
                    {
                        closest = &element;
                    }
                }
            }
            return closest;
        }

        qsizetype remap(const QList<MarkdownEdit> &edits, qsizetype position, bool after)
        {
            qsizetype delta = 0;
            for (const auto &edit : edits)
            {
                const auto [start, end] = edit.range;
                if (position < start)
                {
                    break;
                }
                if (position < end || (position == start && start == end))
                {
                    return start + delta + (after ? edit.text.size() : 0);
                }
                delta += edit.text.size() - (end - start);
            }
            return position + delta;
        }

        MarkdownChange change(QList<MarkdownEdit> edits, SourceRange selection)
        {
            std::stable_sort(edits.begin(), edits.end(), [](const auto &a, const auto &b) {
                return a.range.start < b.range.start;
            });
            const auto start = remap(edits, selection.start, true);
            const auto end = remap(edits, selection.end, selection.start == selection.end);
            return {std::move(edits), {start, qMax(start, end)}};
        }

        MarkdownChange replacement(SourceRange range, QString text, SourceRange outputSelection)
        {
            return {{{range, std::move(text)}}, outputSelection};
        }

        SourceRange trim(QStringView source, SourceRange range)
        {
            while (range.start < range.end && source[range.start].isSpace())
            {
                ++range.start;
            }
            while (range.end > range.start && source[range.end - 1].isSpace())
            {
                --range.end;
            }
            return range;
        }

        QString defaultMarker(InlineStyle style)
        {
            switch (style)
            {
                case InlineStyle::Bold:
                    return QStringLiteral("**");
                case InlineStyle::Italic:
                    return QStringLiteral("*");
                case InlineStyle::Strike:
                    return QStringLiteral("~~");
                case InlineStyle::Code:
                    return QStringLiteral("`");
                default:
                    return {};
            }
        }

        std::optional<SourceRange> pendingMarkers(QStringView source, qsizetype position, InlineStyle style)
        {
            const auto marker = defaultMarker(style);
            const auto size = marker.size();
            if (size == 0 || position < size || position + size > source.size() || source.sliced(position - size, size) != marker || source.sliced(position, size) != marker)
            {
                return std::nullopt;
            }
            const auto start = position - size;
            const auto end = position + size;
            if ((start > 0 && source[start - 1] == marker.front()) || (end < source.size() && source[end] == marker.front()))
            {
                return std::nullopt;
            }
            return SourceRange{start, end};
        }

        qsizetype longestRun(QStringView text, QChar character)
        {
            qsizetype longest = 0;
            qsizetype run = 0;
            for (const auto ch : text)
            {
                run = ch == character ? run + 1 : 0;
                longest = qMax(longest, run);
            }
            return longest;
        }

        QString markerFor(InlineStyle style, QStringView text)
        {
            if (style != InlineStyle::Code)
            {
                return defaultMarker(style);
            }
            return QString(longestRun(text, u'`') + 1, u'`');
        }

        bool padInlineCode(InlineStyle style, QStringView text)
        {
            return style == InlineStyle::Code && !text.isEmpty() && (text.startsWith(u'`') || text.endsWith(u'`') || (text.startsWith(u' ') && text.endsWith(u' ') && !text.trimmed().isEmpty()));
        }

        QString wrapped(QStringView source, SourceRange range, InlineStyle style)
        {
            const auto content = style == InlineStyle::Code ? range : trim(source, range);
            const auto body = slice(source, content);
            if (body.isEmpty())
            {
                return slice(source, range).toString();
            }
            const auto marker = markerFor(style, body);
            const auto padding = padInlineCode(style, body) ? QStringLiteral(" ") : QString();
            auto       result = source.sliced(range.start, content.start - range.start).toString();
            return result.append(marker).append(padding).append(body).append(padding).append(marker).append(source.sliced(content.end, range.end - content.end));
        }

        MarkdownChange toggleInline(QStringView source, const SyntaxMap &syntax, SourceRange selection, InlineStyle style)
        {
            if (const auto *element = elementAt(syntax, style, selection))
            {
                const SourceRange body{element->markers.first().end, element->markers.last().start};
                if (selection.start < selection.end && selection.start >= body.start && selection.end <= body.end && (selection.start > body.start || selection.end < body.end))
                {
                    auto middle = selection;
                    // Keep nested delimiters paired when a selection ends inside another inline
                    // element.
                    for (const auto &block : syntax)
                    {
                        for (const auto &inner : block.elements)
                        {
                            if (&inner != element && contains(body, inner.range) && inner.range.start < middle.end && inner.range.end > middle.start)
                            {
                                middle.start = qMin(middle.start, inner.range.start);
                                middle.end = qMax(middle.end, inner.range.end);
                            }
                        }
                    }
                    const auto before = wrapped(source, {body.start, middle.start}, style);
                    const auto after = wrapped(source, {middle.end, body.end}, style);
                    const auto newStart = element->range.start + before.size() + selection.start - middle.start;
                    return replacement(element->range, before + slice(source, middle).toString() + after, {newStart, newStart + selection.end - selection.start});
                }
                return change({{element->markers.first(), {}}, {element->markers.last(), {}}}, selection);
            }

            const auto lines = linesOf(source);
            const auto affected = selectedLines(lines, selection);
            if (selection.start == selection.end)
            {
                if (const auto pending = pendingMarkers(source, selection.start, style))
                {
                    return change({{*pending, {}}}, selection);
                }
                if (literalBlock(blockAt(syntax, lines[affected.start])))
                {
                    return {};
                }
                const auto marker = defaultMarker(style);
                const auto inside = selection.start + marker.size();
                return replacement(selection, marker + marker, {inside, inside});
            }

            QList<MarkdownEdit> edits;
            for (auto i = affected.start; i < affected.end; ++i)
            {
                const auto &line = lines[i];
                if (literalBlock(blockAt(syntax, line)))
                {
                    continue;
                }
                const auto textStart = line.headingLevel > 0 ? line.heading.end : line.body;
                const auto start = qMax(textStart, selection.start);
                const auto end = qMin(line.range.end, selection.end);
                if (start >= end)
                {
                    continue;
                }
                const auto range = style == InlineStyle::Code ? SourceRange{start, end} : trim(source, {start, end});
                if (range.start == range.end)
                {
                    continue;
                }
                const auto text = slice(source, range);
                const auto marker = markerFor(style, text);
                const auto padded = padInlineCode(style, text);
                edits.append({{range.start, range.start}, padded ? marker + u' ' : marker});
                edits.append({{range.end, range.end}, padded ? u' ' + marker : marker});
            }
            return change(std::move(edits), selection);
        }

        bool itemLine(const SyntaxMap &syntax, const Line &line)
        {
            if (line.list == Commands::NoList)
            {
                return false;
            }
            const auto *block = blockAt(syntax, line);
            return block && block->style.listDepth > 0 && block->style.kind != BlockKind::ThematicBreak && !literalBlock(block);
        }

        std::optional<Line> listOwner(QStringView source, const SyntaxMap &syntax, const Line &line)
        {
            if (itemLine(syntax, line))
            {
                return line;
            }
            const auto *block = blockAt(syntax, line);
            if (!block || block->style.listDepth == 0 || literalBlock(block))
            {
                return std::nullopt;
            }
            const auto first = lineAt(source, block->source->start);
            if (itemLine(syntax, first))
            {
                return first;
            }
            for (auto start = line.range.start; start > 0;)
            {
                const auto candidate = lineAt(source, start - 1);
                if (candidate.quoteDepth != line.quoteDepth)
                {
                    break;
                }
                if (candidate.contentIndent <= line.indent && itemLine(syntax, candidate))
                {
                    return candidate;
                }
                start = candidate.range.start;
            }
            return std::nullopt;
        }

        MarkdownChange setHeading(QStringView source, const SyntaxMap &syntax, const QList<Line> &lines, SourceRange selection, int level)
        {
            if (level < 0 || level > 6)
            {
                return {};
            }
            const auto      prefix = level == 0 ? QString() : QString(level, u'#') + u' ';
            const auto      selected = selectedLines(lines, selection);
            auto            affected = selected;
            QSet<qsizetype> underlines;
            for (const auto &block : syntax)
            {
                if (block.style.kind != BlockKind::Heading || !block.source)
                {
                    continue;
                }
                const auto first = lineIndex(lines, block.source->start);
                auto       last = lineIndex(lines, block.source->end);
                if (last > first && block.source->end == lines[last].range.start)
                {
                    --last;
                }
                if (first < selected.end && last >= selected.start && last > first && lines[first].headingLevel == 0)
                {
                    const auto underline = source.sliced(lines[last].body, lines[last].range.end - lines[last].body).trimmed();
                    if (!underline.isEmpty() && (underline.front() == u'-' || underline.front() == u'=') && underline.count(underline.front()) == underline.size())
                    {
                        underlines.insert(last);
                        affected.start = qMin(affected.start, first);
                        affected.end = qMax(affected.end, last + 1);
                    }
                }
            }

            QList<MarkdownEdit> edits;
            for (auto i = affected.start; i < affected.end; ++i)
            {
                const auto &line = lines[i];
                if (underlines.contains(i))
                {
                    const auto range = line.range.end < source.size() ? SourceRange{line.range.start, line.range.end + 1} : SourceRange{line.range.start - 1, line.range.end};
                    edits.append({range, {}});
                }
                else if (!literalBlock(blockAt(syntax, line)) && (line.headingLevel != level) && (line.body < line.range.end || affected.end - affected.start == 1))
                {
                    edits.append({line.headingLevel > 0 ? line.heading : SourceRange{line.body, line.body}, prefix});
                    if (level == 0 && line.headingLevel > 0)
                    {
                        auto tail = line.range.end;
                        while (tail > line.heading.end && space(source[tail - 1]))
                        {
                            --tail;
                        }
                        const auto closingEnd = tail;
                        while (tail > line.heading.end && source[tail - 1] == u'#')
                        {
                            --tail;
                        }
                        if (tail < closingEnd && tail > line.heading.end && space(source[tail - 1]))
                        {
                            while (tail > line.heading.end && space(source[tail - 1]))
                            {
                                --tail;
                            }
                            edits.append(MarkdownEdit{{tail, line.range.end}, {}});
                        }
                    }
                }
            }
            return change(std::move(edits), selection);
        }

        MarkdownChange toggleQuote(QStringView source, const QList<Line> &lines, SourceRange selection)
        {
            const auto          affected = selectedLines(lines, selection);
            const bool          remove = std::all_of(lines.cbegin() + affected.start, lines.cbegin() + affected.end, [source](const Line &line) {
                return line.quoteDepth > 0 || slice(source, line.range).trimmed().isEmpty();
            });
            QList<MarkdownEdit> edits;
            for (auto i = affected.start; i < affected.end; ++i)
            {
                const auto &line = lines[i];
                if (remove && line.quoteDepth > 0)
                {
                    edits.append({line.quote, {}});
                }
                else if (!remove || affected.end - affected.start == 1)
                {
                    edits.append({{line.range.start, line.range.start}, QStringLiteral("> ")});
                }
            }
            return change(std::move(edits), selection);
        }

        struct IndentScope
        {
            int quoteDepth;
            int contentIndent;
            int change;
        };

        MarkdownChange toggleList(QStringView source, const SyntaxMap &syntax, const QList<Line> &lines, SourceRange selection, ListType type)
        {
            auto affected = selectedLines(lines, selection);
            if (selection.start == selection.end)
            {
                if (const auto owner = listOwner(source, syntax, lines[affected.start]))
                {
                    const auto index = lineIndex(lines, owner->range.start);
                    affected = {index, index + 1};
                }
            }
            const auto eligible = [&syntax, &affected](const Line &line) {
                return !literalBlock(blockAt(syntax, line)) && (line.marker < line.range.end || affected.end - affected.start == 1);
            };
            bool any = false;
            bool remove = true;
            for (auto i = affected.start; i < affected.end; ++i)
            {
                if (eligible(lines[i]))
                {
                    any = true;
                    remove &= itemLine(syntax, lines[i]) && lines[i].list == type;
                }
            }
            if (!any)
            {
                return {};
            }

            QHash<QPair<int, int>, uint> numbers;
            QList<IndentScope>           parents;
            QList<MarkdownEdit>          edits;
            for (auto i = affected.start; i < lines.size(); ++i)
            {
                const auto &line = lines[i];
                const bool  blank = slice(source, line.range).trimmed().isEmpty();
                if (!blank)
                {
                    while (!parents.isEmpty() && (parents.last().quoteDepth != line.quoteDepth || parents.last().contentIndent > line.indent))
                    {
                        parents.removeLast();
                    }
                }
                if (i >= affected.end && parents.isEmpty())
                {
                    break;
                }
                const auto parentChange = parents.isEmpty() ? 0 : parents.last().change;
                if (!blank && parentChange != 0)
                {
                    edits.append({{line.indentStart, line.marker}, QString(qMax(0, line.indent + parentChange), u' ')});
                }
                const bool existing = itemLine(syntax, line);
                auto       markerChange = 0;
                if (i < affected.end && eligible(line))
                {
                    QString prefix;
                    if (!remove && type == Commands::OrderedList)
                    {
                        numbers.removeIf([&line](const auto &entry) {
                            return entry.key().first != line.quoteDepth || entry.key().second > line.indent;
                        });
                        prefix = QString::number(++numbers[{line.quoteDepth, line.indent}]) + QStringLiteral(". ");
                    }
                    else if (!remove)
                    {
                        prefix = QStringLiteral("- ");
                    }
                    const auto width = static_cast<int>(prefix.size());
                    if (!remove && type == Commands::TaskList)
                    {
                        prefix += existing && line.list == Commands::TaskList ? slice(source, {line.task, line.body}).toString() : QStringLiteral("[ ] ");
                    }
                    edits.append({{line.marker, existing ? line.body : line.marker}, std::move(prefix)});
                    if (existing)
                    {
                        markerChange = width - (line.contentIndent - line.indent);
                    }
                }
                if (existing)
                {
                    parents.append({line.quoteDepth, line.contentIndent, parentChange + markerChange});
                }
            }
            return change(std::move(edits), selection);
        }

        qsizetype subtreeEnd(QStringView source, const QList<Line> &lines, qsizetype root)
        {
            const auto &first = lines[root];
            auto        end = root + 1;
            while (end < lines.size())
            {
                const auto &line = lines[end];
                if (!slice(source, line.range).trimmed().isEmpty() && (line.quoteDepth != first.quoteDepth || line.indent < first.contentIndent))
                {
                    break;
                }
                ++end;
            }
            return end;
        }

        std::optional<int> newIndent(QStringView source, const SyntaxMap &syntax, const QList<Line> &lines, qsizetype before, const Line &line, bool outdent)
        {
            for (auto i = before; i > 0;)
            {
                const auto &previous = lines[--i];
                if (slice(source, previous.range).trimmed().isEmpty())
                {
                    continue;
                }
                if (previous.quoteDepth != line.quoteDepth)
                {
                    break;
                }
                if (itemLine(syntax, previous))
                {
                    if (outdent && previous.indent < line.indent && previous.contentIndent <= line.indent)
                    {
                        return previous.indent;
                    }
                    if (!outdent && previous.indent == line.indent)
                    {
                        return previous.contentIndent;
                    }
                }
                if (previous.indent < line.indent || (!itemLine(syntax, previous) && previous.indent <= line.indent))
                {
                    break;
                }
            }
            return outdent ? std::optional(0) : std::nullopt;
        }

        MarkdownChange indentList(QStringView source, const SyntaxMap &syntax, const QList<Line> &lines, SourceRange selection, SourceRange affected, bool outdent)
        {
            QList<MarkdownEdit>          edits;
            QHash<QPair<int, int>, uint> nestedNumbers;
            for (auto i = affected.start; i < affected.end;)
            {
                const auto &line = lines[i];
                if (!itemLine(syntax, line))
                {
                    ++i;
                    continue;
                }
                const auto end = subtreeEnd(source, lines, i);
                const auto indent = newIndent(source, syntax, lines, affected.start, line, outdent);
                if (indent && *indent != line.indent)
                {
                    const auto delta = *indent - line.indent;
                    int        markerDelta = 0;
                    qsizetype  digitsEnd = line.marker;
                    QString    number;
                    if (!outdent && line.ordered)
                    {
                        // A new ordered list inside the preceding paragraph must start at one.
                        while (source[digitsEnd].isDigit())
                        {
                            ++digitsEnd;
                        }
                        number = QString::number(++nestedNumbers[{line.quoteDepth, *indent}]);
                        markerDelta = static_cast<int>(number.size() - (digitsEnd - line.marker));
                    }
                    for (auto j = i; j < end; ++j)
                    {
                        const auto &child = lines[j];
                        if (!slice(source, child.range).trimmed().isEmpty())
                        {
                            const auto childDelta = delta + (j == i ? 0 : markerDelta);
                            edits.append({{child.indentStart, child.marker}, QString(qMax(0, child.indent + childDelta), u' ')});
                        }
                    }
                    if (!number.isEmpty() && source.sliced(line.marker, digitsEnd - line.marker) != number)
                    {
                        edits.append({{line.marker, digitsEnd}, number});
                    }
                }
                i = end;
            }
            return change(std::move(edits), selection);
        }

        MarkdownChange toggleCodeBlock(QStringView source, const SyntaxMap &syntax, const QList<Line> &lines, SourceRange selection)
        {
            const auto  affected = selectedLines(lines, selection);
            const auto &first = lines[affected.start];
            if (const auto *block = blockAt(syntax, first); block && block->style.kind == BlockKind::Code)
            {
                const auto headIndex = lineIndex(lines, block->source->start);
                auto       tailIndex = lineIndex(lines, block->source->end);
                if (tailIndex > headIndex && lines[tailIndex].range.start == block->source->end)
                {
                    --tailIndex;
                }
                const auto         &head = lines[headIndex];
                const auto          headText = slice(source, {head.body, head.range.end});
                QList<MarkdownEdit> edits;
                if (headText.startsWith(u"```") || headText.startsWith(u"~~~"))
                {
                    qsizetype count = 0;
                    while (count < headText.size() && headText[count] == headText.front())
                    {
                        ++count;
                    }
                    edits.append(MarkdownEdit{{head.range.start, qMin(source.size(), head.range.end + 1)}, {}});
                    const auto &tail = lines[tailIndex];
                    const auto  close = slice(source, {tail.body, tail.range.end}).trimmed();
                    if (tailIndex > headIndex && close.size() >= count && close.count(headText.front()) == close.size())
                    {
                        const auto start = tail.range.end == source.size() && tailIndex > headIndex + 1 ? tail.range.start - 1 : tail.range.start;
                        edits.append(MarkdownEdit{{start, qMin(source.size(), tail.range.end + 1)}, {}});
                    }
                    if (head.list != Commands::NoList && headIndex + 1 <= tailIndex && (edits.size() == 1 || tailIndex > headIndex + 1))
                    {
                        const auto &body = lines[headIndex + 1];
                        edits.first().range.end = body.marker;
                        edits.first().text = slice(source, {head.range.start, head.body}).toString();
                    }
                }
                else
                {
                    for (auto i = headIndex; i <= tailIndex; ++i)
                    {
                        const auto &line = lines[i];
                        if (line.indent >= 4)
                        {
                            edits.append({{line.indentStart, line.marker}, QString(line.indent - 4, u' ')});
                        }
                    }
                }
                return change(std::move(edits), selection);
            }

            const auto       &last = lines[affected.end - 1];
            const SourceRange body{first.range.start, last.range.end};
            const auto        raw = slice(source, body);
            const auto        fence = QString(qMax<qsizetype>(3, longestRun(raw, u'`') + 1), u'`');
            const auto        prefix = slice(source, {first.range.start, first.body}).toString();
            const auto        continuation = first.list == Commands::NoList ? prefix : slice(source, {first.range.start, first.indentStart}).toString() + QString(first.contentIndent, u' ');
            auto              content = raw.toString();
            qsizetype         offset = prefix.size() + fence.size() + 1;
            if (first.list != Commands::NoList)
            {
                content.replace(0, prefix.size(), continuation);
                offset += continuation.size() - prefix.size();
            }
            const auto start = body.start + offset + selection.start - body.start;
            return replacement(body, prefix + fence + u'\n' + content + u'\n' + continuation + fence, {start, start + selection.end - selection.start});
        }

        MarkdownChange toggleRule(QStringView source, const SyntaxMap &syntax, const QList<Line> &lines, SourceRange selection)
        {
            const auto affected = selectedLines(lines, selection);
            auto       index = affected.end - 1;
            if (const auto *block = blockAt(syntax, lines[index]))
            {
                if (block->style.kind == BlockKind::ThematicBreak)
                {
                    return change({{{lines[index].marker, lines[index].range.end}, {}}}, selection);
                }
                if (literalBlock(block))
                {
                    index = lineIndex(lines, qMax(block->source->start, block->source->end - 1));
                }
            }
            const auto &last = lines[index];
            const auto  position = last.range.end;
            const bool  blank = slice(source, last.range).trimmed().isEmpty();
            const auto  text = blank ? QStringLiteral("---\n\n") : QStringLiteral("\n\n---\n\n");
            const auto  caret = position + text.size();
            return replacement({position, position}, text, {caret, caret});
        }

    } // namespace

    Commands::State Commands::state(QStringView source, const SyntaxMap &syntax, SourceRange selection)
    {
        State result;
        if (selection.start == selection.end)
        {
            for (auto style : {InlineStyle::Bold, InlineStyle::Italic, InlineStyle::Strike, InlineStyle::Code, InlineStyle::Link, InlineStyle::Image})
            {
                if (pendingMarkers(source, selection.start, style))
                {
                    result.inlineStyles |= style;
                }
            }
        }
        const auto line = lineAt(source, selection.start);
        if (const auto *block = blockAt(syntax, line))
        {
            for (const auto &element : block->elements)
            {
                if (contains(element.range, selection))
                {
                    result.inlineStyles |= element.styles;
                }
            }
            result.headingLevel = block->style.headingLevel;
            result.quoted = block->style.quoteDepth > 0;
            result.codeBlock = block->style.kind == BlockKind::Code;
        }
        else
        {
            result.quoted = line.quoteDepth > 0;
        }
        if (const auto owner = listOwner(source, syntax, line))
        {
            result.listType = owner->list;
        }
        return result;
    }

    MarkdownChange Commands::format(QStringView source, const SyntaxMap &syntax, SourceRange selection, Action action, int headingLevel)
    {
        switch (action)
        {
            case Bold:
                return toggleInline(source, syntax, selection, InlineStyle::Bold);
            case Italic:
                return toggleInline(source, syntax, selection, InlineStyle::Italic);
            case Strike:
                return toggleInline(source, syntax, selection, InlineStyle::Strike);
            case InlineCode:
                return toggleInline(source, syntax, selection, InlineStyle::Code);
            default:
                break;
        }
        const auto lines = linesOf(source);
        switch (action)
        {
            case Heading:
                return setHeading(source, syntax, lines, selection, headingLevel);
            case Bullets:
                return toggleList(source, syntax, lines, selection, BulletList);
            case Numbered:
                return toggleList(source, syntax, lines, selection, OrderedList);
            case Tasks:
                return toggleList(source, syntax, lines, selection, TaskList);
            case Quote:
                return toggleQuote(source, lines, selection);
            case CodeBlock:
                return toggleCodeBlock(source, syntax, lines, selection);
            case Rule:
                return toggleRule(source, syntax, lines, selection);
            default:
                return {};
        }
    }

    MarkdownChange Commands::link(QStringView source, const SyntaxMap &syntax, SourceRange selection, bool image, QStringView label, QStringView destination)
    {
        const auto *element = elementAt(syntax, image ? InlineStyle::Image : InlineStyle::Link, selection);
        if (destination.trimmed().isEmpty())
        {
            return element ? change({{element->markers.first(), {}}, {element->markers.last(), {}}}, selection) : MarkdownChange{};
        }
        auto caption = (label.isNull() ? slice(source, selection) : label).trimmed().toString();
        if (caption.isEmpty() && !image)
        {
            caption = destination.trimmed().toString();
        }
        caption.replace(u'\n', u' ');
        caption.replace(u'\r', u' ');
        caption.replace(QLatin1StringView("\\"), QLatin1StringView("\\\\"));
        caption.replace(QLatin1StringView("["), QLatin1StringView("\\["));
        caption.replace(QLatin1StringView("]"), QLatin1StringView("\\]"));
        const auto url = QString::fromLatin1(QUrl::toPercentEncoding(destination.trimmed().toString(), ":/?#@!$&'*+,;=%[]"));
        const auto prefix = image ? QStringLiteral("![") : QStringLiteral("[");
        const auto range = element ? element->range : selection;
        const auto caret = range.start + prefix.size() + caption.size() + url.size() + 3;
        return replacement(range, prefix + caption + QStringLiteral("](") + url + u')', {caret, caret});
    }

    std::optional<MarkdownChange> Commands::smartList(QStringView source, const SyntaxMap &syntax, SourceRange selection, ListInput input)
    {
        const auto line = lineAt(source, selection.start);
        const auto ownerLine = listOwner(source, syntax, line);
        if (!ownerLine && selection.start == selection.end)
        {
            return std::nullopt;
        }
        if (input == ListInput::Backspace)
        {
            if (!ownerLine || selection.start != selection.end || ownerLine->range.start != line.range.start || selection.start < line.marker || selection.start > line.body)
            {
                return std::nullopt;
            }
            return change({{{line.marker, line.body}, {}}}, selection);
        }
        const auto lines = linesOf(source);
        auto       affected = selectedLines(lines, selection);
        const auto current = affected.start;
        const auto owner = ownerLine ? std::optional(lineIndex(lines, ownerLine->range.start)) : std::nullopt;
        if (input == ListInput::Indent || input == ListInput::Outdent)
        {
            if (owner)
            {
                affected.start = *owner;
            }
            else if (selection.start == selection.end || std::none_of(lines.cbegin() + affected.start, lines.cbegin() + affected.end, [&syntax](const Line &line) {
                         return itemLine(syntax, line);
                     }))
            {
                return std::nullopt;
            }
            return indentList(source, syntax, lines, selection, affected, input == ListInput::Outdent);
        }
        if (!owner || selection.start != selection.end)
        {
            return std::nullopt;
        }
        const auto &item = lines[*owner];
        const auto  position = selection.start;
        if (position < lines[current].body)
        {
            return std::nullopt;
        }
        const auto subtree = subtreeEnd(source, lines, *owner);
        const bool hasBody = std::any_of(lines.cbegin() + *owner + 1, lines.cbegin() + subtree, [source](const Line &line) {
            return !slice(source, line.range).trimmed().isEmpty();
        });
        if (trim(source, {item.body, item.range.end}).start == item.range.end && !hasBody)
        {
            // Enter on an empty nested item moves it out one level, as in a word processor.
            if (item.indent > 0)
            {
                return indentList(source, syntax, lines, selection, {*owner, *owner + 1}, true);
            }
            // Markdown ends a list only at an empty line. Without one, the text typed next would
            // continue the last item, so put an empty line before the new one.
            const auto previous = *owner > 0 ? trim(source, {lines[*owner - 1].indentStart, lines[*owner - 1].range.end}) : SourceRange{};
            if (previous.start == previous.end)
            {
                return change({{{item.indentStart, item.range.end}, {}}}, selection);
            }
            const auto quote = slice(source, {item.range.start, item.indentStart}).toString();
            auto       text = quote.trimmed() + u'\n' + quote;
            const auto caret = item.range.start + text.size();
            return replacement({item.range.start, item.range.end}, std::move(text), {caret, caret});
        }
        QString next = item.ordered ? QString::number(item.number < 999999999 ? item.number + 1 : 1) + item.delimiter : QString(item.delimiter);
        next += item.list == TaskList ? QStringLiteral(" [ ] ") : QStringLiteral(" ");
        next.prepend(slice(source, {item.range.start, item.marker}));
        next.prepend(u'\n');
        const auto caret = position + next.size();
        return replacement(selection, std::move(next), {caret, caret});
    }

} // namespace mdedit
