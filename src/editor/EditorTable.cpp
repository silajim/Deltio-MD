#include "MarkdownEditor.h"

#include <algorithm>
#include <utility>

namespace {

bool escapedPipe(QStringView text, qsizetype position)
{
    qsizetype slashes = 0;
    while (position > 0 && text[position - 1] == u'\\') {
        --position;
        ++slashes;
    }
    return slashes % 2 != 0;
}

} // namespace

MarkdownEditor::TablePosition MarkdownEditor::tableRowAt(qsizetype position) const
{
    if (m_sourceMode) {
        return { };
    }
    for (const auto& block : m_syntax) {
        if (!block.source || block.source->start > position) {
            break;
        }
        if (!block.table || block.source->end < position) {
            continue;
        }
        const auto& rows = block.table->rowSources;
        const auto row = std::lower_bound(rows.cbegin(), rows.cend(), position,
            [](mdedit::SourceRange range, qsizetype offset) { return range.end < offset; });
        if (row != rows.cend() && row->start <= position) {
            return { &*block.table, row - rows.cbegin(), -1 };
        }
    }
    return { };
}

MarkdownEditor::TablePosition MarkdownEditor::selectedTableCell() const
{
    auto location = tableRowAt(m_cursor.selectionEnd());
    if (!location.table) {
        return { };
    }
    const auto& cells = location.table->rows[location.row];
    for (qsizetype col = 0; col < cells.size(); ++col) {
        const auto& range = cells[col].source;
        if (range && m_cursor.selectionStart() >= range->start
            && m_cursor.selectionEnd() <= range->end) {
            location.column = col;
            return location;
        }
    }
    return { };
}

bool MarkdownEditor::focusTableCell(TablePosition location)
{
    if (!location.table || location.column < 0
        || location.column >= location.table->columns.size()) {
        return false;
    }
    const auto& cells = location.table->rows[location.row];
    if (const auto& cell = cells[location.column]; cell.source) {
        selectRange(static_cast<int>(cell.source->start), static_cast<int>(cell.source->end));
        return true;
    }

    auto [first, end] = location.table->rowSources[location.row];
    while (end > first && m_source[end - 1].isSpace()) {
        --end;
    }
    const bool trailingPipe
        = end > first && m_source[end - 1] == u'|' && !escapedPipe(m_source, end - 1);
    auto firstMissing = location.column;
    while (firstMissing > 0 && !cells[firstMissing - 1].source) {
        --firstMissing;
    }
    auto insert = trailingPipe ? QString() : QStringLiteral(" |");
    insert += QStringLiteral("  |").repeated(location.column - firstMissing + 1);
    const auto caret = end + insert.size() - 2;
    applyChange({ { { { end, end }, insert } }, { caret, caret } });
    return true;
}

bool MarkdownEditor::moveTableCell(bool backwards)
{
    syncPendingParse();
    const auto cell = selectedTableCell();
    if (!cell.table) {
        return false;
    }
    const auto columns = cell.table->columns.size();
    const auto count = cell.table->rows.size() * columns;
    const auto next = (cell.row * columns + cell.column + (backwards ? -1 : 1) + count) % count;
    return focusTableCell({ cell.table, next / columns, next % columns });
}

QString MarkdownEditor::tableInput(QString text)
{
    if (m_sourceMode || (!text.contains(u'|') && !text.contains(u'\n') && !text.contains(u'\r'))) {
        return text;
    }
    syncPendingParse();
    if (!selectedTableCell().table) {
        return text;
    }
    text = mdedit::normalizeLineEndings(std::move(text));
    text.replace(u'\n', u' ');
    QString escaped;
    escaped.reserve(text.size());
    for (qsizetype i = 0; i < text.size(); ++i) {
        const auto ch = text[i];
        if (ch == u'|' && !escapedPipe(text, i)
            && (i > 0 || !escapedPipe(m_source, m_cursor.selectionStart()))) {
            escaped += u'\\';
        }
        escaped += ch;
    }
    return escaped;
}
