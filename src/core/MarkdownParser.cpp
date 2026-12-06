#include "MarkdownParser.h"

#include <QByteArrayView>
#include <cmark-gfm-core-extensions.h>
#include <cmark-gfm.h>
#include <houdini.h>

#include <algorithm>
#include <memory>
#include <utility>

namespace mdedit {
namespace {

    using Parser = std::unique_ptr<cmark_parser, decltype(&cmark_parser_free)>;
    using Node = std::unique_ptr<cmark_node, decltype(&cmark_node_free)>;
    using Iterator = std::unique_ptr<cmark_iter, decltype(&cmark_iter_free)>;

    std::optional<SourceRange> nodeRange(const SourcePositionMap& positions, cmark_node* node)
    {
        return positions.range(cmark_node_get_start_line(node), cmark_node_get_start_column(node),
            cmark_node_get_end_line(node), cmark_node_get_end_column(node));
    }

    QString literal(cmark_node* node) { return QString::fromUtf8(cmark_node_get_literal(node)); }

    std::optional<SourceRange> blockRange(
        const SourcePositionMap& positions, cmark_node* node, qsizetype documentSize)
    {
        if (const auto range = nodeRange(positions, node)) {
            return range;
        }
        const auto start = positions.offsetAtByteBoundary(cmark_node_get_start_line(node), 0);
        if (!start) {
            return std::nullopt;
        }
        const auto end = positions.offsetAtByteBoundary(cmark_node_get_end_line(node) + 1, 0);
        return SourceRange { *start, qMax(*start, end.value_or(documentSize)) };
    }

    QString decodeEntity(QStringView rest, qsizetype& consumed)
    {
        const auto candidate = rest.first(qMin<qsizetype>(rest.size(), 36)).toUtf8();
        cmark_strbuf decoded;
        cmark_strbuf_init(cmark_get_default_mem_allocator(), &decoded, 0);
        consumed = houdini_unescape_ent(&decoded,
            reinterpret_cast<const uint8_t*>(candidate.constData()),
            static_cast<bufsize_t>(candidate.size()));
        const auto text
            = QString::fromUtf8(reinterpret_cast<const char*>(decoded.ptr), decoded.size);
        cmark_strbuf_free(&decoded);
        return text;
    }

    bool appendDecodedText(SyntaxBlock& block, QStringView source, SourceRange range,
        QStringView text, InlineStyles styles)
    {
        const auto raw = source.sliced(range.start, range.end - range.start);
        if (text == raw || (!raw.contains(u'&') && !raw.contains(u'\\'))) {
            return false;
        }
        QList<SyntaxSpan> decodedSpans;
        qsizetype runStart = 0;
        qsizetype out = 0;
        for (qsizetype in = 0; in < raw.size();) {
            qsizetype consumed = 0;
            QString replacement;
            if (raw[in] == u'&' && in + 1 < raw.size()) {
                replacement = decodeEntity(raw.sliced(in + 1), consumed);
                if (consumed > 0) {
                    ++consumed;
                }
            } else if (raw[in] == u'\\' && in + 1 < raw.size()) {
                const auto next = raw[in + 1];
                if ((next >= u'!' && next <= u'/') || (next >= u':' && next <= u'@')
                    || (next >= u'[' && next <= u'`') || (next >= u'{' && next <= u'~')) {
                    consumed = 2;
                    replacement = QString(next);
                }
            }
            if (consumed == 0) {
                if (out >= text.size() || raw[in++] != text[out++]) {
                    return false;
                }
                continue;
            }
            if (!text.sliced(out).startsWith(replacement)) {
                return false;
            }
            if (in > runStart) {
                decodedSpans.append(
                    { SourceRange { range.start + runStart, range.start + in }, styles, { } });
            }
            decodedSpans.append({ SourceRange { range.start + in, range.start + in + consumed },
                styles, replacement });
            in += consumed;
            out += replacement.size();
            runStart = in;
        }
        if (out != text.size() || decodedSpans.isEmpty()) {
            return false;
        }
        if (runStart < raw.size()) {
            decodedSpans.append({ SourceRange { range.start + runStart, range.end }, styles, { } });
        }
        block.spans.append(decodedSpans);
        return true;
    }

    QString blockText(QString text)
    {
        text.replace(QLatin1StringView("\r\n"), QLatin1StringView("\n"));
        text.replace(u'\r', u'\n');
        if (text.endsWith(u'\n')) {
            text.chop(1);
        }
        text.replace(u'\n', QChar::LineSeparator);
        return text;
    }

    InlineStyles styleOf(cmark_node* node)
    {
        switch (cmark_node_get_type(node)) {
        case CMARK_NODE_STRONG:
            return InlineStyle::Bold;
        case CMARK_NODE_EMPH:
            return InlineStyle::Italic;
        case CMARK_NODE_LINK:
            return InlineStyle::Link;
        default:
            if (QByteArrayView(cmark_node_get_type_string(node)) == "strikethrough") {
                return InlineStyle::Strike;
            }
            return { };
        }
    }

    void recordInlineMarkers(SyntaxBlock& block, cmark_node* node, QStringView source,
        const SourcePositionMap& positions)
    {
        auto range = nodeRange(positions, node);
        if (!range || !block.source || range->start < block.source->start
            || range->end > block.source->end || range->start == range->end) {
            return;
        }

        const auto type = cmark_node_get_type(node);
        auto start = range->start;
        auto end = range->end;
        qsizetype opening = 0;
        qsizetype closing = 0;
        if (type == CMARK_NODE_CODE) {
            while (start > block.source->start && source[start - 1] == u'`') {
                --start;
                ++opening;
            }
            while (end < block.source->end && source[end] == u'`') {
                ++end;
                ++closing;
            }
            if (opening != closing) {
                return;
            }
        } else if (type == CMARK_NODE_LINK || type == CMARK_NODE_IMAGE) {
            if (source[start] == u'<' && source[end - 1] == u'>') {
                opening = closing = 1;
            } else {
                opening = type == CMARK_NODE_IMAGE ? 2 : 1;
                const auto prefix
                    = type == CMARK_NODE_IMAGE ? QStringView(u"![") : QStringView(u"[");
                if (!source.sliced(start, end - start).startsWith(prefix)) {
                    return;
                }
                int depth = 1;
                for (auto i = start + opening; i < end; ++i) {
                    if (source[i] == u'\\' && i + 1 < end) {
                        ++i;
                    } else if (source[i] == u'[') {
                        ++depth;
                    } else if (source[i] == u']' && --depth == 0) {
                        closing = end - i;
                        break;
                    }
                }
            }
        } else {
            const auto marker = source[start];
            if (type == CMARK_NODE_EMPH || type == CMARK_NODE_STRONG) {
                if (marker != u'*' && marker != u'_') {
                    return;
                }
                opening = type == CMARK_NODE_STRONG ? 2 : 1;
            } else if (marker == u'~') {
                opening = start + 1 < end && source[start + 1] == u'~' ? 2 : 1;
            }
            closing = opening;
            if (end - start < opening + closing) {
                return;
            }
            for (qsizetype i = 0; i < opening; ++i) {
                if (source[start + i] != marker || source[end - i - 1] != marker) {
                    return;
                }
            }
        }
        const auto image = type == CMARK_NODE_IMAGE;
        if (opening > 0 && closing > 0
            && (start + opening < end - closing || (image && start + opening == end - closing))) {
            auto styles = styleOf(node);
            if (type == CMARK_NODE_CODE) {
                styles = InlineStyle::Code;
                const auto content
                    = source.sliced(start + opening, end - start - opening - closing);
                if (content.size() > 2 && content.front() == u' ' && content.back() == u' '
                    && !content.trimmed().isEmpty()) {
                    ++opening;
                    ++closing;
                }
            } else if (image) {
                styles = InlineStyle::Image;
            }
            block.elements.append({ { start, end },
                { SourceRange { start, start + opening }, SourceRange { end - closing, end } },
                styles, image ? QString::fromUtf8(cmark_node_get_url(node)) : QString() });
        }
    }

    std::optional<SourceRange> matchingSource(QStringView source, std::optional<SourceRange> hint,
        SourceRange remaining, QStringView text)
    {
        if (hint && hint->start >= remaining.start && hint->end <= remaining.end
            && source.sliced(hint->start, hint->end - hint->start) == text) {
            return hint;
        }

        // Container prefixes can shift inline columns. Recover a unique literal within the block.
        const auto rest = source.sliced(remaining.start, remaining.end - remaining.start);
        const auto match = rest.indexOf(text);
        if (match < 0 || rest.indexOf(text, match + 1) >= 0) {
            return std::nullopt;
        }
        const auto start = remaining.start + match;
        return SourceRange { start, start + text.size() };
    }

    struct InlineScope {
        InlineStyles previous;
        qsizetype firstSpan;
        qsizetype firstElement;
        bool needsMarkers;
    };

    void recoverPairedMarkers(
        SyntaxBlock& block, QStringView source, InlineStyles style, const InlineScope& scope)
    {
        if (!block.source || style == InlineStyle::Link) {
            return;
        }
        auto first = block.source->end;
        auto last = block.source->start;
        for (auto i = scope.firstSpan; i < block.spans.size(); ++i) {
            if (const auto range = block.spans[i].source) {
                first = qMin(first, range->start);
                last = qMax(last, range->end);
            }
        }
        for (auto i = scope.firstElement; i < block.elements.size(); ++i) {
            first = qMin(first, block.elements[i].range.start);
            last = qMax(last, block.elements[i].range.end);
        }
        if (first >= last) {
            return;
        }

        const auto tryMarkers = [&](QStringView markers) {
            const auto start = first - markers.size();
            const auto end = last + markers.size();
            if (start < block.source->start || end > block.source->end
                || source.sliced(start, markers.size()) != markers
                || source.sliced(last, markers.size()) != markers) {
                return false;
            }
            block.elements.append({ { start, end },
                { SourceRange { start, first }, SourceRange { last, end } }, style });
            return true;
        };
        if (style == InlineStyle::Bold) {
            (void)(tryMarkers(u"**") || tryMarkers(u"__"));
        } else if (style == InlineStyle::Italic) {
            (void)(tryMarkers(u"*") || tryMarkers(u"_"));
        } else if (style == InlineStyle::Strike) {
            (void)(tryMarkers(u"~~") || tryMarkers(u"~"));
        }
    }

    void appendInlines(SyntaxBlock& block, cmark_node* parent, QStringView source,
        const SourcePositionMap& positions, const QList<qsizetype>& footnotes)
    {
        const Iterator iter(cmark_iter_new(parent), cmark_iter_free);
        QList<InlineScope> ancestors;
        InlineStyles styles;
        auto remaining = block.source;
        for (auto event = cmark_iter_next(iter.get()); event != CMARK_EVENT_DONE;
            event = cmark_iter_next(iter.get())) {
            auto* node = cmark_iter_get_node(iter.get());
            const auto scope = styleOf(node);
            if (event == CMARK_EVENT_EXIT) {
                if (scope) {
                    const auto ancestor = ancestors.takeLast();
                    if (ancestor.needsMarkers) {
                        recoverPairedMarkers(block, source, scope, ancestor);
                    }
                    styles = ancestor.previous;
                }
                continue;
            }
            const auto type = cmark_node_get_type(node);
            if (scope || type == CMARK_NODE_CODE || type == CMARK_NODE_IMAGE) {
                const auto before = block.elements.size();
                recordInlineMarkers(block, node, source, positions);
                if (scope) {
                    ancestors.append(
                        { styles, block.spans.size(), before, before == block.elements.size() });
                    styles |= scope;
                }
            }
            switch (type) {
            case CMARK_NODE_SOFTBREAK:
                block.spans.append({ std::nullopt, styles, QStringLiteral(" ") });
                break;
            case CMARK_NODE_LINEBREAK:
                block.spans.append({ std::nullopt, styles, QString(QChar::LineSeparator) });
                break;
            case CMARK_NODE_TEXT:
            case CMARK_NODE_HTML_INLINE:
            case CMARK_NODE_CODE: {
                auto text = literal(node);
                if (text.isEmpty()) {
                    break;
                }
                const auto chars = type == CMARK_NODE_TEXT ? styles : styles | InlineStyle::Code;
                const auto hint = nodeRange(positions, node);
                if (type == CMARK_NODE_TEXT && remaining && hint && hint->start >= remaining->start
                    && hint->end <= remaining->end
                    && appendDecodedText(block, source, *hint, text, chars)) {
                    remaining->start = hint->end;
                    break;
                }
                const auto match
                    = remaining ? matchingSource(source, hint, *remaining, text) : std::nullopt;
                if (match) {
                    block.spans.append({ match, chars, { } });
                    remaining->start = match->end;
                } else {
                    if (remaining && hint && hint->start >= remaining->start
                        && hint->end <= remaining->end) {
                        block.spans.append({ hint, chars, std::move(text) });
                        remaining->start = hint->end;
                    } else {
                        block.spans.append({ std::nullopt, chars, std::move(text) });
                    }
                }
                break;
            }
            case CMARK_NODE_FOOTNOTE_REFERENCE: {
                const auto span = nodeRange(positions, node);
                auto number = literal(node);
                const auto index = number.toInt() - 1;
                const auto target = footnotes.value(index, -1);
                if (remaining && span && span->start >= remaining->start
                    && span->end <= remaining->end) {
                    block.spans.append(
                        { span, styles | InlineStyle::Footnote, std::move(number), target });
                    remaining->start = span->end;
                } else {
                    block.spans.append({ std::nullopt, styles | InlineStyle::Footnote,
                        std::move(number), target });
                }
                break;
            }
            default:
                break;
            }
        }
    }

    struct ListContext {
        QString pendingLabel;
        int number;
        bool ordered;
        bool tight;
        QChar delimiter;
        std::optional<TaskCheckbox> pendingTask { };

        bool hasPending() const { return pendingTask.has_value() || !pendingLabel.isEmpty(); }
    };

    SyntaxBlock makeBlock(std::optional<SourceRange> source, int quotes, QList<ListContext>& lists)
    {
        SyntaxBlock block;
        block.source = source;
        block.style.quoteDepth = quotes;
        block.style.listDepth = static_cast<int>(lists.size());
        if (!lists.isEmpty()) {
            auto& list = lists.last();
            block.style.listLabel = std::exchange(list.pendingLabel, QString());
            block.style.task = std::exchange(list.pendingTask, std::nullopt);
            block.style.compact = list.tight;
        }
        return block;
    }

    std::optional<TaskCheckbox> taskCheckbox(
        cmark_node* node, QStringView source, const SourcePositionMap& positions)
    {
        const auto range = nodeRange(positions, node);
        if (!range) {
            return std::nullopt;
        }
        auto cursor = range->start;
        while (cursor < range->end && source[cursor] >= u'0' && source[cursor] <= u'9') {
            ++cursor;
        }
        if (cursor >= range->end || !QStringView(u"-+*.)").contains(source[cursor])) {
            return std::nullopt;
        }
        ++cursor;
        while (cursor < range->end && (source[cursor] == u' ' || source[cursor] == u'\t')) {
            ++cursor;
        }
        if (cursor + 3 <= range->end && source[cursor] == u'[' && source[cursor + 2] == u']'
            && QStringView(u" xX").contains(source[cursor + 1])) {
            return TaskCheckbox { cursor + 1,
                cmark_gfm_extensions_get_tasklist_item_checked(node) };
        }
        return std::nullopt;
    }

    SyntaxTable readTable(cmark_node* node, QStringView source, const SourcePositionMap& positions,
        const QList<qsizetype>& footnotes)
    {
        SyntaxTable table;
        const auto count = cmark_gfm_extensions_get_table_columns(node);
        const auto* alignment = cmark_gfm_extensions_get_table_alignments(node);
        for (int i = 0; i < count; ++i) {
            const auto code = alignment ? alignment[i] : 0;
            table.columns.append(code == 'r' ? ColumnAlignment::Right
                    : code == 'c'            ? ColumnAlignment::Center
                                             : ColumnAlignment::Left);
        }
        for (auto* row = cmark_node_first_child(node); row; row = cmark_node_next(row)) {
            const auto start = positions.offsetAtByteBoundary(cmark_node_get_start_line(row), 0);
            if (!start) {
                continue;
            }
            const auto newline = source.indexOf(u'\n', *start);
            table.rowSources.append({ *start, newline < 0 ? source.size() : newline });
            QList<TableCell> cells;
            for (auto* cell = cmark_node_first_child(row); cell; cell = cmark_node_next(cell)) {
                SyntaxBlock block;
                block.source = nodeRange(positions, cell);
                appendInlines(block, cell, source, positions, footnotes);
                if (block.source) {
                    auto [first, end] = *block.source;
                    while (first < end && source[first].isSpace()) {
                        ++first;
                    }
                    while (end > first && source[end - 1].isSpace()) {
                        --end;
                    }
                    if (first == end && first - block.source->start > 1) {
                        first = end = block.source->start + 1;
                    }
                    block.source = SourceRange { first, end };
                }
                cells.append({ block.source, std::move(block.spans) });
            }
            table.rows.append(std::move(cells));
        }
        return table;
    }

    SyntaxMap readBlocks(cmark_node* root, QStringView source)
    {
        SyntaxMap blocks;
        const SourcePositionMap positions(source);
        QList<qsizetype> footnotes;
        for (auto* child = cmark_node_first_child(root); child; child = cmark_node_next(child)) {
            if (cmark_node_get_type(child) == CMARK_NODE_FOOTNOTE_DEFINITION) {
                const auto definition = blockRange(positions, child, source.size());
                footnotes.append(definition ? definition->start : -1);
            }
        }
        const Iterator iter(cmark_iter_new(root), cmark_iter_free);
        QList<ListContext> lists;
        int quotes = 0;
        int footnoteNumber = 0;
        int activeFootnote = 0;
        bool pendingFootnote = false;
        const auto appendBlock = [&](SyntaxBlock block) {
            block.style.footnote = activeFootnote;
            block.style.footnoteLabel = std::exchange(pendingFootnote, false);
            blocks.append(std::move(block));
        };
        for (auto event = cmark_iter_next(iter.get()); event != CMARK_EVENT_DONE;
            event = cmark_iter_next(iter.get())) {
            auto* node = cmark_iter_get_node(iter.get());
            const auto type = cmark_node_get_type(node);
            const QByteArrayView name(cmark_node_get_type_string(node));
            const bool task = name == "tasklist";
            const bool item = type == CMARK_NODE_ITEM || task;
            if (event == CMARK_EVENT_EXIT) {
                if (type == CMARK_NODE_BLOCK_QUOTE) {
                    --quotes;
                } else if (type == CMARK_NODE_LIST) {
                    lists.removeLast();
                } else if (type == CMARK_NODE_FOOTNOTE_DEFINITION) {
                    activeFootnote = 0;
                    pendingFootnote = false;
                } else if (item && lists.last().hasPending()) {
                    appendBlock(makeBlock(nodeRange(positions, node), quotes, lists));
                }
                continue;
            }
            if (type == CMARK_NODE_FOOTNOTE_DEFINITION) {
                activeFootnote = ++footnoteNumber;
                pendingFootnote = true;
                continue;
            }
            if (type == CMARK_NODE_BLOCK_QUOTE) {
                ++quotes;
                continue;
            }
            if (type == CMARK_NODE_LIST) {
                if (!lists.isEmpty() && lists.last().hasPending()) {
                    auto parent = blockRange(positions, cmark_node_parent(node), source.size());
                    if (parent) {
                        parent->end = parent->start;
                    }
                    appendBlock(makeBlock(parent, quotes, lists));
                }
                lists.append({ { }, cmark_node_get_list_start(node),
                    cmark_node_get_list_type(node) == CMARK_ORDERED_LIST,
                    cmark_node_get_list_tight(node) != 0,
                    cmark_node_get_list_delim(node) == CMARK_PAREN_DELIM ? u')' : u'.' });
                continue;
            }
            if (item) {
                auto& list = lists.last();
                list.pendingTask = task ? taskCheckbox(node, source, positions) : std::nullopt;
                if (list.ordered) {
                    list.pendingLabel = QString::number(list.number++) + list.delimiter;
                } else if (task && !list.pendingTask) {
                    list.pendingLabel = cmark_gfm_extensions_get_tasklist_item_checked(node)
                        ? QStringLiteral("☑")
                        : QStringLiteral("☐");
                } else if (!task) {
                    list.pendingLabel = QStringLiteral("•");
                }
                continue;
            }

            const auto range = blockRange(positions, node, source.size());
            if (type == CMARK_NODE_PARAGRAPH || type == CMARK_NODE_HEADING) {
                auto block = makeBlock(range, quotes, lists);
                if (type == CMARK_NODE_HEADING) {
                    block.style.kind = BlockKind::Heading;
                    block.style.headingLevel = cmark_node_get_heading_level(node);
                }
                appendInlines(block, node, source, positions, footnotes);
                appendBlock(std::move(block));
                cmark_iter_reset(iter.get(), node, CMARK_EVENT_EXIT);
            } else if (type == CMARK_NODE_CODE_BLOCK || type == CMARK_NODE_HTML_BLOCK) {
                auto block = makeBlock(range, quotes, lists);
                block.style.kind = type == CMARK_NODE_CODE_BLOCK ? BlockKind::Code : BlockKind::Raw;
                if (type == CMARK_NODE_CODE_BLOCK) {
                    block.language = QString::fromUtf8(cmark_node_get_fence_info(node))
                                         .simplified()
                                         .section(u' ', 0, 0);
                }
                block.spans.append({ std::nullopt, { }, blockText(literal(node)) });
                appendBlock(std::move(block));
            } else if (type == CMARK_NODE_THEMATIC_BREAK) {
                auto block = makeBlock(range, quotes, lists);
                block.style.kind = BlockKind::ThematicBreak;
                appendBlock(std::move(block));
            } else if (name == "table") {
                if (range) {
                    auto block = makeBlock(range, quotes, lists);
                    block.style.kind = BlockKind::Table;
                    block.table = readTable(node, source, positions, footnotes);
                    block.spans.append({ std::nullopt, { },
                        blockText(
                            source.sliced(range->start, range->end - range->start).toString()) });
                    appendBlock(std::move(block));
                }
                cmark_iter_reset(iter.get(), node, CMARK_EVENT_EXIT);
            }
        }
        return blocks;
    }

} // namespace

namespace {

    Parser parserFor(QStringView source)
    {
        static const bool registered = [] {
            cmark_gfm_core_extensions_ensure_registered();
            return true;
        }();
        Q_UNUSED(registered);

        Parser parser(
            cmark_parser_new(CMARK_OPT_SOURCEPOS | CMARK_OPT_FOOTNOTES), cmark_parser_free);
        for (const char* name : { "table", "strikethrough", "autolink", "tagfilter", "tasklist" }) {
            cmark_parser_attach_syntax_extension(parser.get(), cmark_find_syntax_extension(name));
        }
        const auto utf8 = source.toUtf8();
        cmark_parser_feed(parser.get(), utf8.constData(), static_cast<size_t>(utf8.size()));
        return parser;
    }

    void shiftSyntax(SyntaxMap& syntax, const SourceEdit& edit)
    {
        const auto shiftSpan = [&](SyntaxSpan& span) {
            edit.shift(span.source);
            span.footnoteTarget = edit.shifted(span.footnoteTarget);
        };
        for (auto& block : syntax) {
            edit.shift(block.source);
            if (block.style.task) {
                block.style.task->position = edit.shifted(block.style.task->position);
            }
            for (auto& span : block.spans) {
                shiftSpan(span);
            }
            for (auto& element : block.elements) {
                edit.shift(element.range);
                for (auto& marker : element.markers) {
                    edit.shift(marker);
                }
            }
            if (block.table) {
                for (auto& row : block.table->rowSources) {
                    edit.shift(row);
                }
                for (auto& row : block.table->rows) {
                    for (auto& cell : row) {
                        edit.shift(cell.source);
                        for (auto& span : cell.spans) {
                            shiftSpan(span);
                        }
                    }
                }
            }
        }
    }

    struct Placeholder {
        int line;
        qsizetype at;
        QString text;
    };

    // An empty list item cannot interrupt a paragraph, so CommonMark reads a lone "-" under a line
    // of text as a setext heading underline. While editing, that line is a bullet the writer just
    // started or emptied, so it gets placeholder content that makes it a list item.
    QList<Placeholder> loneBullets(cmark_node* root, QStringView source)
    {
        QList<Placeholder> found;
        const SourcePositionMap positions(source);
        const Iterator iter(cmark_iter_new(root), cmark_iter_free);
        for (auto event = cmark_iter_next(iter.get()); event != CMARK_EVENT_DONE;
            event = cmark_iter_next(iter.get())) {
            auto* node = cmark_iter_get_node(iter.get());
            if (event != CMARK_EVENT_ENTER || cmark_node_get_type(node) != CMARK_NODE_HEADING) {
                continue;
            }
            // The reported end line can be the line after the underline. The underline is the
            // first later line holding only "-" or "=" after its container prefix.
            for (auto line = cmark_node_get_start_line(node) + 1;
                line <= cmark_node_get_end_line(node); ++line) {
                const auto start = positions.offsetAtByteBoundary(line, 0);
                if (!start) {
                    break;
                }
                auto end = source.indexOf(u'\n', *start);
                end = end < 0 ? source.size() : end;
                while (end > *start && source[end - 1] == u'\r') {
                    --end;
                }
                auto first = *start;
                while (first < end && QStringView(u" \t>").contains(source[first])) {
                    ++first;
                }
                auto last = end;
                while (last > first && (source[last - 1] == u' ' || source[last - 1] == u'\t')) {
                    --last;
                }
                const auto content = source.sliced(first, last - first);
                if (content.isEmpty()
                    || !std::all_of(content.cbegin(), content.cend(),
                        [&content](QChar ch) { return ch == content.front(); })
                    || (content.front() != u'-' && content.front() != u'=')) {
                    continue;
                }
                if (content == u"-") {
                    found.append(
                        { line, end, last < end ? QStringLiteral("x") : QStringLiteral(" x") });
                }
                break;
            }
        }
        return found;
    }

    // Empties the list items that start on the placeholder lines. Returns false if one is missing.
    bool dropPlaceholders(cmark_node* root, const QList<Placeholder>& placeholders)
    {
        QList<cmark_node*> items;
        const Iterator iter(cmark_iter_new(root), cmark_iter_free);
        for (auto event = cmark_iter_next(iter.get()); event != CMARK_EVENT_DONE;
            event = cmark_iter_next(iter.get())) {
            auto* node = cmark_iter_get_node(iter.get());
            if (event == CMARK_EVENT_ENTER && cmark_node_get_type(node) == CMARK_NODE_ITEM
                && std::any_of(placeholders.cbegin(), placeholders.cend(), [node](const auto& p) {
                       return p.line == cmark_node_get_start_line(node);
                   })) {
                items.append(node);
            }
        }
        if (items.size() != placeholders.size()) {
            return false;
        }
        for (auto* item : std::as_const(items)) {
            while (auto* child = cmark_node_first_child(item)) {
                cmark_node_free(child);
            }
        }
        return true;
    }

} // namespace

SyntaxMap MarkdownParser::parse(QStringView source)
{
    const auto parser = parserFor(source);
    const Node root(cmark_parser_finish(parser.get()), cmark_node_free);
    const auto placeholders = loneBullets(root.get(), source);
    SyntaxMap blocks;
    if (!placeholders.isEmpty()) {
        auto patched = source.toString();
        for (auto it = placeholders.crbegin(); it != placeholders.crend(); ++it) {
            patched.insert(it->at, it->text);
        }
        const auto again = parserFor(patched);
        const Node patchedRoot(cmark_parser_finish(again.get()), cmark_node_free);
        if (dropPlaceholders(patchedRoot.get(), placeholders)) {
            blocks = readBlocks(patchedRoot.get(), patched);
            qsizetype added = 0;
            for (const auto& placeholder : placeholders) {
                added += placeholder.text.size();
            }
            for (auto it = placeholders.crbegin(); it != placeholders.crend(); ++it) {
                added -= it->text.size();
                const auto at = it->at + added;
                shiftSyntax(blocks, { { at, at + it->text.size() }, 0 });
            }
        }
    }
    if (blocks.isEmpty()) {
        blocks = readBlocks(root.get(), source);
    }
    const auto sourceOrder = [](const SyntaxBlock& a, const SyntaxBlock& b) {
        return a.source
            && (!b.source || a.source->start < b.source->start
                || (a.source->start == b.source->start && a.source->end < b.source->end));
    };
    if (!std::is_sorted(blocks.cbegin(), blocks.cend(), sourceOrder)) {
        std::stable_sort(blocks.begin(), blocks.end(), sourceOrder);
    }
    return blocks;
}

QString MarkdownParser::renderHtml(QStringView source)
{
    const auto parser = parserFor(source);
    const Node root(cmark_parser_finish(parser.get()), cmark_node_free);
    const std::unique_ptr<char, decltype(cmark_get_default_mem_allocator()->free)> html(
        cmark_render_html(
            root.get(), CMARK_OPT_DEFAULT, cmark_parser_get_syntax_extensions(parser.get())),
        cmark_get_default_mem_allocator()->free);
    return QString::fromUtf8(html.get());
}

std::optional<SourceEdit> MarkdownParser::updatePlainText(
    SyntaxMap& syntax, QStringView before, QStringView after)
{
    const auto shorter = qMin(before.size(), after.size());
    qsizetype first = 0;
    while (first < shorter && before[first] == after[first]) {
        ++first;
    }
    auto oldEnd = before.size();
    auto newEnd = after.size();
    while (oldEnd > first && newEnd > first && before[oldEnd - 1] == after[newEnd - 1]) {
        --oldEnd;
        --newEnd;
    }
    const auto simple = [](QStringView text) {
        return text.size() <= 256 && std::all_of(text.cbegin(), text.cend(), [](QChar ch) {
            return ch.isLetterOrNumber() || ch == u' ';
        });
    };
    if (!simple(before.sliced(first, oldEnd - first))
        || !simple(after.sliced(first, newEnd - first)) || first == 0) {
        return std::nullopt;
    }
    const auto plainBlock = std::find_if(syntax.cbegin(), syntax.cend(), [&](const auto& block) {
        return block.source && block.source->start <= first && block.source->end >= oldEnd
            && (block.style.kind == BlockKind::Paragraph || block.style.kind == BlockKind::Heading)
            && block.style.listDepth == 0 && block.style.quoteDepth == 0
            && block.style.footnote == 0;
    });
    if (plainBlock == syntax.cend()) {
        return std::nullopt;
    }
    const auto editedSpan
        = std::find_if(plainBlock->spans.cbegin(), plainBlock->spans.cend(), [&](const auto& part) {
              return !part.styles && part.replacement.isNull() && part.source
                  && first > part.source->start && oldEnd <= part.source->end
                  && (oldEnd < part.source->end || oldEnd == plainBlock->source->end);
          });
    if (editedSpan == plainBlock->spans.cend()) {
        return std::nullopt;
    }
    // Keep the edit away from syntax delimiters, links, indentation, and reference labels.
    auto wordStart = first;
    while (wordStart > editedSpan->source->start && !before[wordStart - 1].isSpace()) {
        --wordStart;
    }
    auto wordEnd = oldEnd;
    while (wordEnd < editedSpan->source->end && !before[wordEnd].isSpace()) {
        ++wordEnd;
    }
    if (!simple(before.sliced(wordStart, wordEnd - wordStart))
        || !before[first - 1].isLetterOrNumber()
        || (oldEnd == editedSpan->source->end && !after[newEnd - 1].isLetterOrNumber())
        || (newEnd == first && newEnd < after.size() && !after[newEnd].isLetterOrNumber()
            && oldEnd < editedSpan->source->end)
        || (before
                .sliced(
                    plainBlock->source->start, plainBlock->source->end - plainBlock->source->start)
                .contains(u'[')
            && before.contains(u"]:"))) {
        return std::nullopt;
    }

    const SourceEdit edit { { first, oldEnd }, newEnd - first };
    shiftSyntax(syntax, edit);
    return edit;
}

} // namespace mdedit
