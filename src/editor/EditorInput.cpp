#include "MarkdownEditor.h"

#include "MarkdownParser.h"

#include <QClipboard>
#include <QCursor>
#include <QGuiApplication>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineF>
#include <QMimeData>
#include <QMouseEvent>
#include <QStyleHints>

#include <algorithm>
#include <utility>

namespace {

constexpr int typingPauseMs = 750;

int documentPosition(qsizetype position, const QTextDocument& document)
{
    auto bounded
        = static_cast<int>(std::clamp<qsizetype>(position, 0, document.characterCount() - 1));
    if (bounded > 0 && document.characterAt(bounded).isLowSurrogate()
        && document.characterAt(bounded - 1).isHighSurrogate()) {
        --bounded;
    }
    return bounded;
}

} // namespace

void MarkdownEditor::moveCaret(qsizetype position, bool extend)
{
    m_typingTimer.invalidate();
    m_caretEngaged = true;
    m_cursor.setPosition(documentPosition(position, m_document),
        extend ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor);
    refreshPosition();
}

void MarkdownEditor::insertText(QString text, bool typing)
{
    if (text.isEmpty()) {
        return;
    }
    text = mdedit::normalizeLineEndings(tableInput(std::move(text)));
    const bool join = typing && !m_cursor.hasSelection() && m_typingTimer.isValid()
        && m_typingTimer.elapsed() < typingPauseMs && m_typingEnd == m_cursor.position();

    if (!m_sourceMode && !m_cursor.hasSelection() && (text.contains(u'`') || text.contains(u'~'))) {
        syncPendingParse();
        if ((typing && text == u"`" && typeBacktick()) || insertIntoCode(text, join)) {
            if (typing) {
                m_typingEnd = m_cursor.position();
                m_typingTimer.start();
            } else {
                m_typingTimer.invalidate();
            }
            m_caretEngaged = true;
            m_verticalX.reset();
            refreshAfterTyping();
            return;
        }
    }

    // Emphasis cannot end in whitespace, so typing a space at the end of a styled run would
    // reveal its markers until the next word. Type the space after the closing markers and
    // carry the styles over to the next word instead.
    const bool blank = text.trimmed().isEmpty() && !text.contains(u'\n');
    const bool pending
        = m_pendingStyles && !m_cursor.hasSelection() && m_cursor.position() == m_pendingAt;
    auto carried = mdedit::InlineStyles();
    auto position = qsizetype(m_cursor.position());
    if (typing && blank && !pending && !m_sourceMode && !m_cursor.hasSelection()) {
        syncPendingParse();
        carried = stylesEndingAt(position);
    }
    QString closing;
    std::optional<mdedit::SourceRange> merge;
    if (pending && !blank && !text.contains(u'\n') && m_carriedMarkers
        && m_pendingStyles == m_carriedStyles) {
        // Text typed after a carried space extends the run: "**ab** " + "c" gives "**ab c**".
        auto probe = m_cursor;
        probe.setPosition(static_cast<int>(m_carriedMarkers->start));
        probe.setPosition(static_cast<int>(m_carriedMarkers->end), QTextCursor::KeepAnchor);
        const auto markers = probe.selectedText();
        if (!markers.isEmpty() && std::all_of(markers.cbegin(), markers.cend(), [](QChar ch) {
                return ch == u'*' || ch == u'_' || ch == u'~';
            })) {
            merge = m_carriedMarkers;
            closing = markers;
            clearPendingStyles();
        }
    }
    if (pending && !merge && !blank && !text.contains(u'\n')) {
        // Wrap the first typed text in the markers turned on with an empty selection.
        QString opening;
        const auto wrap = [&](mdedit::InlineStyle style, QStringView marker) {
            if (m_pendingStyles.testFlag(style)) {
                opening.append(marker);
                closing.prepend(marker);
            }
        };
        wrap(mdedit::InlineStyle::Bold, u"**");
        wrap(mdedit::InlineStyle::Italic, u"*");
        wrap(mdedit::InlineStyle::Strike, u"~~");
        if (m_pendingStyles.testFlag(mdedit::InlineStyle::Code)) {
            const bool tick = text.contains(u'`');
            const bool pad = text.startsWith(u'`') || text.endsWith(u'`');
            const QString marker = tick ? QStringLiteral("``") : QStringLiteral("`");
            if (pad) {
                text = u' ' + text + u' ';
            }
            opening.append(marker);
            closing.prepend(marker);
        }
        text.prepend(opening);
        clearPendingStyles();
    }

    if (join) {
        m_cursor.joinPreviousEditBlock();
    } else {
        m_cursor.beginEditBlock();
    }
    const auto runEnd = qsizetype(m_cursor.position());
    if (carried) {
        m_cursor.setPosition(static_cast<int>(position));
    }
    if (merge) {
        const auto caret = m_cursor.position();
        m_cursor.setPosition(static_cast<int>(merge->start));
        m_cursor.setPosition(static_cast<int>(merge->end), QTextCursor::KeepAnchor);
        m_cursor.removeSelectedText();
        m_cursor.setPosition(static_cast<int>(caret - (merge->end - merge->start)));
    }
    m_cursor.insertText(text);
    if (!closing.isEmpty()) {
        const auto caret = m_cursor.position();
        m_cursor.insertText(closing);
        m_cursor.setPosition(caret);
    }
    m_cursor.endEditBlock();
    if (carried) {
        m_pendingStyles = carried;
        m_carriedStyles = carried;
        m_carriedMarkers = mdedit::SourceRange { runEnd, position };
    }
    if (carried || (pending && blank)) {
        m_pendingAt = m_cursor.position();
    }
    if (typing) {
        m_typingEnd = m_cursor.position();
        m_typingTimer.start();
    } else {
        m_typingTimer.invalidate();
    }
    m_caretEngaged = true;
    m_verticalX.reset();
    refreshAfterTyping();
}

void MarkdownEditor::refreshAfterTyping()
{
    // Small documents re-parse at once so the edit and the caret appear in the same frame.
    // Larger ones wait for the parse timer and keep showing the previous frame until then.
    constexpr qsizetype immediateLimit = 64 * 1024;
    if (!m_parseTimer.isActive()) {
        refreshPosition();
    } else if (m_document.characterCount() <= immediateLimit) {
        syncPendingParse();
    }
}

QList<MarkdownEditor::FencedCode> MarkdownEditor::fencedCodeBlocks() const
{
    // Only top-level blocks: inside lists and quotes each line also carries a prefix.
    QList<FencedCode> result;
    const QStringView source(m_source);
    for (const auto& block : m_syntax) {
        if (block.style.kind != mdedit::BlockKind::Code || !block.source
            || block.style.quoteDepth > 0 || block.style.listDepth > 0) {
            continue;
        }
        const auto openingStart = source.first(block.source->start).lastIndexOf(u'\n') + 1;
        const auto openingEnd = source.indexOf(u'\n', openingStart);
        const auto opening = source.sliced(openingStart).trimmed();
        if (openingEnd < 0 || !(opening.startsWith(u"```") || opening.startsWith(u"~~~"))) {
            continue;
        }
        qsizetype fenceSize = 0;
        while (fenceSize < opening.size() && opening[fenceSize] == opening.front()) {
            ++fenceSize;
        }
        FencedCode code { openingStart, openingEnd + 1, -1, -1,
            opening.first(fenceSize).toString() };
        auto end = qMin(block.source->end, source.size());
        while (end > code.contentStart && source[end - 1] == u'\n') {
            --end;
        }
        const auto lastLine = source.first(end).lastIndexOf(u'\n') + 1;
        const auto last = source.sliced(lastLine, end - lastLine).trimmed();
        if (lastLine >= code.contentStart && last.startsWith(code.fence)
            && last.trimmed().count(code.fence.front()) == last.size()) {
            if (lastLine == code.contentStart) {
                continue; // No line to type into.
            }
            code.contentEnd = lastLine - 1;
            code.closingEnd = end;
        } else {
            // A block without a closing fence runs to the end of the document.
            code.contentEnd = source.size();
        }
        result.append(code);
    }
    return result;
}

bool MarkdownEditor::editAtCodeBlockEdge(bool backward)
{
    if (m_sourceMode || m_cursor.hasSelection()) {
        return false;
    }
    const auto position = qsizetype(m_cursor.position());
    for (const auto& code : fencedCodeBlocks()) {
        if (position >= code.contentStart && position <= code.contentEnd) {
            if (backward && position == code.contentStart) {
                // Like Backspace at the start of a heading: drop the block style, keep the text.
                applyChange(mdedit::Commands::format(
                    m_source, m_syntax, m_selection, mdedit::Commands::CodeBlock));
                return true;
            }
            // Deleting the newline before the closing fence would join the fence to the code.
            return !backward && position == code.contentEnd && code.closingEnd >= 0;
        }
        if (backward && code.closingEnd >= 0 && position == code.closingEnd + 1) {
            // At the start of the line after the block: go back into the code, and remove the
            // line if it is empty, rather than joining the line to the closing fence.
            const auto lineEnd = m_source.indexOf(u'\n', position);
            if (lineEnd == position || (lineEnd < 0 && position == m_source.size())) {
                applyChange({ { { { position - 1, position }, { } } },
                    { code.contentEnd, code.contentEnd } });
            } else {
                m_verticalX.reset();
                moveCaret(code.contentEnd, false);
            }
            return true;
        }
        if (!backward && position + 1 == code.openingStart && m_source[position] == u'\n') {
            return true; // Joining this line to the opening fence would break the block.
        }
    }
    return false;
}

bool MarkdownEditor::leaveCodeBlock(bool enter)
{
    if (m_sourceMode || m_cursor.hasSelection()) {
        return false;
    }
    const auto position = qsizetype(m_cursor.position());
    for (const auto& code : fencedCodeBlocks()) {
        if (position < code.contentStart || position > code.contentEnd) {
            continue;
        }
        const bool lastLine = m_source.indexOf(u'\n', position) < 0
            || m_source.indexOf(u'\n', position) >= code.contentEnd;
        if (!lastLine) {
            return false;
        }
        const auto closing = code.fence + u'\n';
        if (enter) {
            // Enter on an empty last line leaves the block, like Enter on an empty list item.
            const auto lineStart = m_source.first(position).lastIndexOf(u'\n') + 1;
            if (position != code.contentEnd || lineStart != position) {
                return false;
            }
            if (code.closingEnd < 0) {
                applyChange({ { { { position, position }, closing } },
                    { position + closing.size(), position + closing.size() } });
            } else {
                applyChange({ { { { position - 1, position }, { } },
                                  { { code.closingEnd, code.closingEnd }, QStringLiteral("\n") } },
                    { code.closingEnd, code.closingEnd } });
            }
            return true;
        }
        // Down on the last line of a block that ends the document adds a line below it.
        if (code.closingEnd >= 0 && code.closingEnd == m_source.size()) {
            const auto end = m_source.size();
            applyChange({ { { { end, end }, QStringLiteral("\n") } }, { end + 1, end + 1 } });
            return true;
        }
        if (code.closingEnd < 0 && code.contentEnd == m_source.size()) {
            const auto text = u'\n' + closing;
            const auto end = m_source.size();
            applyChange({ { { { end, end }, text } }, { end + text.size(), end + text.size() } });
            return true;
        }
        return false;
    }
    return false;
}

bool MarkdownEditor::typeBacktick()
{
    // Typing a backtick works like typing Markdown out by hand, without showing markers. One
    // or two put the caret inside empty inline code, three on an empty line make a code
    // block, and one after some code ends it.
    const QStringView source(m_source);
    const auto position = qsizetype(m_cursor.position());
    if (position > 0 && source[position - 1] == u'\\') {
        return false; // An escaped backtick is text.
    }
    if (mdedit::Commands::state(m_source, m_syntax, m_selection).codeBlock) {
        return false;
    }
    const auto lineStart = source.first(position).lastIndexOf(u'\n') + 1;
    auto lineEnd = source.indexOf(u'\n', position);
    lineEnd = lineEnd < 0 ? source.size() : lineEnd;
    const auto before = source.sliced(lineStart, position - lineStart);
    const auto after = source.sliced(position, lineEnd - position);
    const auto codeBlock = [this](const QString& opening) {
        m_cursor.beginEditBlock();
        m_cursor.insertText(opening + u'\n');
        const auto caret = m_cursor.position();
        m_cursor.insertText(QStringLiteral("\n```"));
        m_cursor.endEditBlock();
        m_cursor.setPosition(caret);
        clearPendingStyles();
        return true;
    };
    if (m_pendingStyles.testFlag(mdedit::InlineStyle::Code) && m_pendingAt == position
        && m_backticks > 0) {
        ++m_backticks;
        if (m_backticks >= 3 && before.isEmpty() && after.isEmpty()) {
            return codeBlock(QStringLiteral("```"));
        }
        return true; // Still inside the empty code.
    }
    if (after.isEmpty() && before == u"``") {
        return codeBlock(QStringLiteral("`"));
    }
    if (before.count(u'`') % 2 == 1 && !m_pendingStyles.testFlag(mdedit::InlineStyle::Code)) {
        // Closes a backtick typed by hand earlier on the line.
        const auto state = mdedit::Commands::state(m_source, m_syntax, m_selection);
        if (!state.inlineStyles.testFlag(mdedit::InlineStyle::Code)) {
            return false;
        }
    }
    const bool handled
        = togglePendingStyle(mdedit::Commands::InlineCode, mdedit::InlineStyle::Code);
    if (handled && m_pendingStyles.testFlag(mdedit::InlineStyle::Code)) {
        m_backticks = 1;
    }
    return handled;
}

bool MarkdownEditor::insertIntoCode(const QString& text, bool join)
{
    // Backslash escapes do not work inside code. Markdown code may contain backticks only
    // when its markers are longer than any run of backticks inside it, so widen the markers
    // when the typed text would otherwise end the code early.
    const QStringView source(m_source);
    const auto position = qsizetype(m_cursor.position());
    const auto longestRun = [](QStringView value, QChar character) {
        qsizetype longest = 0;
        qsizetype run = 0;
        for (const auto ch : value) {
            run = ch == character ? run + 1 : 0;
            longest = qMax(longest, run);
        }
        return longest;
    };
    const auto begin = [this, join] {
        if (join) {
            m_cursor.joinPreviousEditBlock();
        } else {
            m_cursor.beginEditBlock();
        }
    };

    if (text.contains(u'`')) {
        for (const auto& block : m_syntax) {
            for (const auto& element : block.elements) {
                if (!element.styles.testFlag(mdedit::InlineStyle::Code)
                    || element.markers.size() < 2) {
                    continue;
                }
                const auto bodyStart = element.markers.constFirst().end;
                const auto bodyEnd = element.markers.constLast().start;
                if (position < bodyStart || position > bodyEnd) {
                    continue;
                }
                auto content = source.sliced(bodyStart, bodyEnd - bodyStart).toString();
                content.insert(position - bodyStart, text);
                const auto opening = source.sliced(
                    element.range.start, element.markers.constFirst().end - element.range.start);
                const auto needed = longestRun(content, u'`') + 1;
                if (opening.count(u'`') >= needed) {
                    return false;
                }
                const QString marker(needed, u'`');
                const auto pad = content.startsWith(u'`') || content.endsWith(u'`')
                    ? QStringLiteral(" ")
                    : QString();
                begin();
                m_cursor.setPosition(static_cast<int>(element.range.start));
                m_cursor.setPosition(static_cast<int>(element.range.end), QTextCursor::KeepAnchor);
                m_cursor.insertText(marker + pad + content + pad + marker);
                m_cursor.endEditBlock();
                m_cursor.setPosition(static_cast<int>(element.range.start + marker.size()
                    + pad.size() + position - bodyStart + text.size()));
                return true;
            }
        }
    }

    for (const auto& code : fencedCodeBlocks()) {
        if (code.closingEnd < 0 || position < code.contentStart || position > code.contentEnd
            || !text.contains(code.fence.front())) {
            continue;
        }
        const auto fence = code.fence.front();
        const auto lineStart = source.first(position).lastIndexOf(u'\n') + 1;
        auto lineEnd = source.indexOf(u'\n', position);
        lineEnd = lineEnd < 0 ? source.size() : lineEnd;
        const auto line = (source.sliced(lineStart, position - lineStart).toString() + text
            + source.sliced(position, lineEnd - position).toString())
                              .trimmed();
        if (line.size() < code.fence.size() || line.count(fence) != line.size()) {
            return false;
        }
        // The line would close the block early: lengthen both fences past it.
        const QString extra(line.size() + 1 - code.fence.size(), fence);
        const auto runEnd = [source, fence](qsizetype from) {
            auto at = source.indexOf(fence, from);
            while (at < source.size() && source[at] == fence) {
                ++at;
            }
            return at;
        };
        const auto openingEnd = runEnd(code.openingStart);
        const auto closingEnd = runEnd(code.contentEnd + 1);
        begin();
        m_cursor.setPosition(static_cast<int>(closingEnd));
        m_cursor.insertText(extra);
        m_cursor.setPosition(static_cast<int>(position));
        m_cursor.insertText(text);
        const auto caret = m_cursor.position() + extra.size();
        m_cursor.setPosition(static_cast<int>(openingEnd));
        m_cursor.insertText(extra);
        m_cursor.endEditBlock();
        m_cursor.setPosition(static_cast<int>(caret));
        return true;
    }
    return false;
}

bool MarkdownEditor::breakStyledRun()
{
    if (m_sourceMode || m_cursor.hasSelection()) {
        return false;
    }
    const auto position = qsizetype(m_cursor.position());
    const bool emptyLine = (position == 0 || m_source[position - 1] == u'\n')
        && (position == m_source.size() || m_source[position] == u'\n');
    if (m_pendingStyles.testFlag(mdedit::InlineStyle::Code) && m_pendingAt == position
        && emptyLine) {
        // A second Enter on the new empty line leaves inline code, as with lists and code blocks.
        clearPendingStyles();
        refreshFormatState();
        restartBlink();
        return true;
    }
    // A newline just before the closing markers would break the run and show them, as in
    // "**bold\n**". Put the line break after the markers. Inline code carries on to the new
    // line until a second Enter.
    auto end = position;
    const auto styles = stylesEndingAt(end, true);
    if (!styles) {
        return false;
    }
    m_cursor.setPosition(static_cast<int>(end));
    insertText(QStringLiteral("\n"));
    clearPendingStyles();
    m_pendingStyles = styles & mdedit::InlineStyle::Code;
    m_pendingAt = m_pendingStyles ? m_cursor.position() : -1;
    refreshFormatState();
    return true;
}

void MarkdownEditor::clearPendingStyles()
{
    m_pendingStyles = { };
    m_pendingAt = -1;
    m_carriedStyles = { };
    m_carriedMarkers.reset();
    m_backticks = 0;
}

mdedit::InlineStyles MarkdownEditor::stylesEndingAt(qsizetype& position, bool withCode) const
{
    auto emphasis = mdedit::InlineStyles(mdedit::InlineStyle::Bold) | mdedit::InlineStyle::Italic
        | mdedit::InlineStyle::Strike;
    emphasis.setFlag(mdedit::InlineStyle::Code, withCode);
    mdedit::InlineStyles styles;
    for (bool moved = true; moved;) {
        moved = false;
        for (const auto& block : m_syntax) {
            if (!block.source || position < block.source->start || position > block.source->end) {
                continue;
            }
            for (const auto& element : block.elements) {
                const auto style = element.styles & emphasis;
                if (style && element.markers.size() >= 2
                    && element.markers.constLast().start == position
                    && element.markers.constFirst().end < position) {
                    styles |= style;
                    position = element.markers.constLast().end;
                    moved = true;
                }
            }
        }
    }
    return styles;
}

void MarkdownEditor::selectRange(int start, int end)
{
    m_verticalX.reset();
    m_cursor.setPosition(documentPosition(start, m_document));
    moveCaret(end, true);
}

void MarkdownEditor::deleteCharacter(bool backward)
{
    syncPendingParse();
    if (backward && m_backticks > 0 && !m_cursor.hasSelection()
        && m_pendingAt == m_cursor.position()) {
        // The typed backticks only turned code on, so Backspace turns it off again.
        clearPendingStyles();
        refreshFormatState();
        restartBlink();
        return;
    }
    if (!m_cursor.hasSelection()) {
        const auto cell = selectedTableCell();
        if (cell.table) {
            const auto& range = *cell.table->rows[cell.row][cell.column].source;
            if (m_cursor.position() == (backward ? range.start : range.end)) {
                return;
            }
        }
    }
    if (editAtCodeBlockEdge(backward)) {
        return;
    }
    m_typingTimer.invalidate();
    m_verticalX.reset();
    m_caretEngaged = true;
    m_cursor.beginEditBlock();
    if (!m_cursor.hasSelection()) {
        if (const auto range = m_layout.characterRange(m_cursor.position(), backward)) {
            m_cursor.setPosition(documentPosition(range->start, m_document));
            m_cursor.setPosition(documentPosition(range->end, m_document), QTextCursor::KeepAnchor);
        } else if (!m_sourceMode) {
            const auto block = m_layout.sourceBlockRange(m_cursor.position());
            if (block) {
                const auto edge = backward ? block->start : block->end;
                const auto adjacent = backward ? edge - 1 : edge;
                if (adjacent >= 0 && adjacent < m_source.size() && m_source[adjacent] == u'\n') {
                    m_cursor.setPosition(documentPosition(edge, m_document));
                } else {
                    m_cursor.endEditBlock();
                    return;
                }
            }
        }
    }
    // Deleting all the text of a styled run would leave its markers behind as text, such as
    // "``" or "****". Remove them with it, which also turns the style off.
    mdedit::InlineStyles emptied;
    if (m_cursor.hasSelection() && !m_sourceMode) {
        mdedit::SourceRange removed { m_cursor.selectionStart(), m_cursor.selectionEnd() };
        constexpr auto runs = mdedit::InlineStyles(mdedit::InlineStyle::Bold)
            | mdedit::InlineStyle::Italic | mdedit::InlineStyle::Strike | mdedit::InlineStyle::Code
            | mdedit::InlineStyle::Link;
        for (bool grown = true; grown;) {
            grown = false;
            for (const auto& block : m_syntax) {
                for (const auto& element : block.elements) {
                    if ((element.styles & runs) && element.markers.size() >= 2
                        && element.markers.constFirst().end == removed.start
                        && element.markers.constLast().start == removed.end) {
                        removed = element.range;
                        emptied |= element.styles;
                        grown = true;
                    }
                }
            }
        }
        if (emptied) {
            m_cursor.setPosition(documentPosition(removed.start, m_document));
            m_cursor.setPosition(
                documentPosition(removed.end, m_document), QTextCursor::KeepAnchor);
        }
    }
    if (m_cursor.hasSelection()) {
        m_cursor.removeSelectedText();
    } else if (backward) {
        m_cursor.deletePreviousChar();
    } else {
        m_cursor.deleteChar();
    }
    m_cursor.endEditBlock();
    refreshAfterTyping();
}

void MarkdownEditor::undoRedo(bool redo)
{
    m_typingTimer.invalidate();
    m_verticalX.reset();
    m_caretEngaged = true;
    if (redo) {
        m_document.redo(&m_cursor);
    } else {
        m_document.undo(&m_cursor);
    }
    syncPendingParse();
}

void MarkdownEditor::copy(bool cut)
{
    if (!m_cursor.hasSelection()) {
        return;
    }
    const auto text = documentText();
    QGuiApplication::clipboard()->setText(text.sliced(
        m_cursor.selectionStart(), m_cursor.selectionEnd() - m_cursor.selectionStart()));
    if (cut) {
        deleteCharacter(false);
    }
}

void MarkdownEditor::copyAsHtml()
{
    finishComposition();
    const auto selection = selectionText();
    if (!selection.isEmpty()) {
        auto* mime = new QMimeData;
        mime->setText(selection);
        mime->setHtml(mdedit::MarkdownParser::renderHtml(selection));
        QGuiApplication::clipboard()->setMimeData(mime);
    }
}

void MarkdownEditor::paste(bool plainText)
{
    finishComposition();
    const auto* mime = QGuiApplication::clipboard()->mimeData();
    if (!mime) {
        return;
    }
    if (!plainText && !m_sourceMode && mime->hasHtml()) {
        QTextDocument fragment;
        fragment.setHtml(mime->html());
        auto text = fragment.toMarkdown();
        while (text.endsWith(u'\n')) {
            text.chop(1);
        }
        if (!text.isEmpty()) {
            insertText(std::move(text));
            return;
        }
    }
    insertText(mime->text());
}

bool MarkdownEditor::handleMovement(const QKeyEvent& event)
{
    const bool extend = event.modifiers().testFlag(Qt::ShiftModifier);
    const auto position = m_cursor.position();
    const auto key = event.key();
    if (event.matches(QKeySequence::MoveToStartOfDocument)
        || event.matches(QKeySequence::SelectStartOfDocument)) {
        m_verticalX.reset();
        moveCaret(0, extend);
    } else if (event.matches(QKeySequence::MoveToEndOfDocument)
        || event.matches(QKeySequence::SelectEndOfDocument)) {
        m_verticalX.reset();
        moveCaret(m_document.characterCount() - 1, extend);
    } else if (key == Qt::Key_Left || key == Qt::Key_Right) {
        const auto direction = key == Qt::Key_Left ? -1 : 1;
        const bool word = event.matches(QKeySequence::MoveToPreviousWord)
            || event.matches(QKeySequence::MoveToNextWord)
            || event.matches(QKeySequence::SelectPreviousWord)
            || event.matches(QKeySequence::SelectNextWord);
        m_verticalX.reset();
        auto runEnd = qsizetype(position);
        if (direction > 0 && !extend && !word && !m_cursor.hasSelection() && !m_sourceMode
            && stylesEndingAt(runEnd, true)
            && (runEnd == m_source.size() || m_source[runEnd] == u'\n')) {
            // Nothing visible follows on this line, so Right steps out of the styled run.
            moveCaret(runEnd, false);
        } else if (m_cursor.hasSelection() && !extend && !word) {
            moveCaret(direction < 0 ? m_cursor.selectionStart() : m_cursor.selectionEnd(), false);
        } else {
            moveCaret(m_layout.step(position, direction, word), extend);
        }
    } else if (key == Qt::Key_Up || key == Qt::Key_Down) {
        ensureCaretVisible();
        if (!m_verticalX) {
            m_verticalX = m_cursorRect.x();
        }
        const auto target = m_layout.vertical(position, *m_verticalX, key == Qt::Key_Up ? -1 : 1);
        if (target != position || key == Qt::Key_Up || extend || !leaveCodeBlock(false)) {
            moveCaret(target, extend);
        }
    } else if (key == Qt::Key_Home || key == Qt::Key_End
        || event.matches(QKeySequence::MoveToStartOfLine)
        || event.matches(QKeySequence::SelectStartOfLine)
        || event.matches(QKeySequence::MoveToEndOfLine)
        || event.matches(QKeySequence::SelectEndOfLine)) {
        const bool end = key == Qt::Key_End || event.matches(QKeySequence::MoveToEndOfLine)
            || event.matches(QKeySequence::SelectEndOfLine);
        m_verticalX.reset();
        moveCaret(m_layout.lineEdge(position, end), extend);
    } else if (key == Qt::Key_PageUp || key == Qt::Key_PageDown) {
        ensureCaretVisible();
        const auto anchor = m_cursorRect.center();
        m_verticalX.reset();
        setContentY(m_contentY + (key == Qt::Key_PageUp ? -height() : height()));
        moveCaret(positionAt(anchor), extend);
    } else {
        return false;
    }
    return true;
}

void MarkdownEditor::keyPressEvent(QKeyEvent* event)
{
    const auto key = event->key();
    if (key == Qt::Key_Escape && !m_preedit.text.isEmpty()) {
        QGuiApplication::inputMethod()->reset();
        m_preedit = { };
        refreshPosition();
    } else if (event->matches(QKeySequence::Undo) || event->matches(QKeySequence::Redo)) {
        finishComposition();
        undoRedo(event->matches(QKeySequence::Redo));
    } else if (event->matches(QKeySequence::Copy) || event->matches(QKeySequence::Cut)) {
        finishComposition();
        copy(event->matches(QKeySequence::Cut));
    } else if (event->matches(QKeySequence::Paste)) {
        paste();
    } else if (event->matches(QKeySequence::SelectAll)) {
        finishComposition();
        syncPendingParse();
        m_cursor.setPosition(0);
        moveCaret(m_document.characterCount() - 1, true);
    } else if (key == Qt::Key_Backspace || key == Qt::Key_Delete) {
        finishComposition();
        if (key == Qt::Key_Delete || !handleListInput(mdedit::Commands::ListInput::Backspace)) {
            deleteCharacter(key == Qt::Key_Backspace);
        }
    } else if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        finishComposition();
        syncPendingParse();
        if (!selectedTableCell().table && !handleListInput(mdedit::Commands::ListInput::Enter)
            && !leaveCodeBlock(true) && !breakStyledRun()) {
            insertText(QStringLiteral("\n"));
        }
    } else if ((key == Qt::Key_Tab || key == Qt::Key_Backtab)
        && (event->modifiers() & ~Qt::ShiftModifier) == Qt::NoModifier) {
        finishComposition();
        const auto outdent
            = key == Qt::Key_Backtab || event->modifiers().testFlag(Qt::ShiftModifier);
        if (!moveTableCell(outdent)
            && !handleListInput(outdent ? mdedit::Commands::ListInput::Outdent
                                        : mdedit::Commands::ListInput::Indent)) {
            if (outdent) {
                QQuickPaintedItem::keyPressEvent(event);
                return;
            }
            insertText(QStringLiteral("\t"));
        }
    } else {
        const auto modifiers = event->modifiers();
        const auto text = event->text();
        const bool modified = modifiers.testFlag(Qt::MetaModifier)
            || (modifiers.testFlag(Qt::ControlModifier) && !modifiers.testFlag(Qt::AltModifier));
        if (!modified && !text.isEmpty() && text.front().unicode() >= 0x20
            && text.front() != u'\x7f') {
            finishComposition();
            insertText(text, true);
        } else {
            if (key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Up
                || key == Qt::Key_Down || key == Qt::Key_Home || key == Qt::Key_End
                || key == Qt::Key_PageUp || key == Qt::Key_PageDown) {
                finishComposition();
                syncPendingParse();
            }
            if (!handleMovement(*event)) {
                QQuickPaintedItem::keyPressEvent(event);
                return;
            }
        }
    }
    event->accept();
}

qsizetype MarkdownEditor::positionAt(QPointF point) const
{
    return m_layout.hitTest(point + QPointF(0, m_contentY));
}

mdedit::SourceRange MarkdownEditor::selectionAt(qsizetype position, SelectionUnit unit) const
{
    if (unit == SelectionUnit::Line) {
        return { m_layout.lineEdge(position, false), m_layout.lineEdge(position, true) };
    }
    if (unit == SelectionUnit::Word) {
        auto cursor = m_cursor;
        cursor.setPosition(documentPosition(position, m_document));
        cursor.select(QTextCursor::WordUnderCursor);
        if (cursor.hasSelection()) {
            return { cursor.selectionStart(), cursor.selectionEnd() };
        }
        if (const auto character = m_layout.characterRange(position, false)) {
            return *character;
        }
    }
    return { position, position };
}

void MarkdownEditor::beginMouseSelection(QMouseEvent* event, SelectionUnit unit)
{
    finishComposition();
    syncPendingParse();
    forceActiveFocus(Qt::MouseFocusReason);
    m_verticalX.reset();
    m_dragUnit = unit;
    m_dragging = true;
    setKeepMouseGrab(true);
    const auto position = positionAt(event->position());
    if (unit == SelectionUnit::Character && event->modifiers().testFlag(Qt::ShiftModifier)) {
        m_dragOrigin = { m_cursor.anchor(), m_cursor.anchor() };
        moveCaret(position, true);
    } else {
        m_dragOrigin = selectionAt(position, unit);
        m_cursor.setPosition(documentPosition(m_dragOrigin.start, m_document));
        moveCaret(m_dragOrigin.end, true);
    }
    event->accept();
}

void MarkdownEditor::mousePressEvent(QMouseEvent* event)
{
    if (!m_sourceMode && event->modifiers() == Qt::NoModifier) {
        finishComposition();
        syncPendingParse();
        const auto point = event->position() + QPointF(0, m_contentY);
        if (const auto cell = m_layout.tableAt(point); cell && cell->missing) {
            auto location = tableRowAt(cell->rowStart);
            if (!location.table) {
                location = tableRowAt(cell->rowStart + 1);
            }
            location.column = cell->column;
            if (focusTableCell(location)) {
                forceActiveFocus(Qt::MouseFocusReason);
                event->accept();
                return;
            }
        }
        if (const auto task = m_layout.taskAt(point)) {
            forceActiveFocus(Qt::MouseFocusReason);
            const auto position = task->position;
            if (position > 0 && position + 1 < m_source.size() && m_source[position - 1] == u'['
                && m_source[position + 1] == u']'
                && QStringView(u" xX").contains(m_source[position])) {
                applyChange(
                    { { { { position, position + 1 }, QString(task->checked ? u' ' : u'x') } },
                        m_selection });
            }
            event->accept();
            return;
        }
        if (const auto note = m_layout.footnoteAt(point); note >= 0) {
            forceActiveFocus(Qt::MouseFocusReason);
            m_verticalX.reset();
            moveCaret(note, false);
            event->accept();
            return;
        }
    }
    const auto style = QGuiApplication::styleHints();
    const bool triple = m_doubleClickTimer.isValid()
        && m_doubleClickTimer.elapsed() <= style->mouseDoubleClickInterval()
        && QLineF(m_doubleClickPoint, event->position()).length() <= style->startDragDistance();
    m_doubleClickTimer.invalidate();
    beginMouseSelection(event, triple ? SelectionUnit::Line : SelectionUnit::Character);
}

void MarkdownEditor::hoverMoveEvent(QHoverEvent* event)
{
    const auto point = event->position() + QPointF(0, m_contentY);
    const auto interactive
        = !m_sourceMode && (m_layout.taskAt(point) || m_layout.footnoteAt(point) >= 0);
    setCursor(QCursor(interactive ? Qt::PointingHandCursor : Qt::IBeamCursor));
    QQuickPaintedItem::hoverMoveEvent(event);
}

void MarkdownEditor::hoverLeaveEvent(QHoverEvent* event)
{
    unsetCursor();
    QQuickPaintedItem::hoverLeaveEvent(event);
}

void MarkdownEditor::mouseDoubleClickEvent(QMouseEvent* event)
{
    m_doubleClickPoint = event->position();
    m_doubleClickTimer.start();
    beginMouseSelection(event, SelectionUnit::Word);
}

void MarkdownEditor::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_dragging) {
        return;
    }
    auto point = event->position();
    const auto y = qBound<qreal>(0, point.y(), height());
    if (point.y() != y) {
        setContentY(m_contentY + point.y() - y);
        point.setY(y);
    }
    const auto position = positionAt(point);
    const auto target = selectionAt(position, m_dragUnit);
    const bool backwards = position < m_dragOrigin.start;
    m_cursor.setPosition(
        documentPosition(backwards ? m_dragOrigin.end : m_dragOrigin.start, m_document));
    moveCaret(backwards ? target.start : target.end, true);
    event->accept();
}

void MarkdownEditor::mouseReleaseEvent(QMouseEvent* event)
{
    mouseUngrabEvent();
    event->accept();
}

void MarkdownEditor::mouseUngrabEvent()
{
    m_dragging = false;
    setKeepMouseGrab(false);
    QQuickPaintedItem::mouseUngrabEvent();
}

void MarkdownEditor::focusInEvent(QFocusEvent* event)
{
    QQuickPaintedItem::focusInEvent(event);
    restartBlink();
    updateInputMethod();
}

void MarkdownEditor::focusOutEvent(QFocusEvent* event)
{
    finishComposition();
    m_typingTimer.invalidate();
    m_blinkTimer.stop();
    m_caretVisible = false;
    update();
    QQuickPaintedItem::focusOutEvent(event);
}

void MarkdownEditor::finishComposition()
{
    if (m_preedit.text.isEmpty()) {
        return;
    }
    QGuiApplication::inputMethod()->commit();
    if (!m_preedit.text.isEmpty()) {
        m_preedit = { };
        refreshPosition();
    }
}

QVariant MarkdownEditor::inputMethodQuery(Qt::InputMethodQuery query) const
{
    switch (query) {
    case Qt::ImEnabled:
        return true;
    case Qt::ImCursorRectangle:
        return m_cursorRect;
    case Qt::ImAnchorRectangle:
        return m_layout.caretRect(m_cursor.anchor(), false).translated(0, -m_contentY);
    case Qt::ImCursorPosition:
    case Qt::ImAbsolutePosition:
        return m_cursor.position();
    case Qt::ImAnchorPosition:
        return m_cursor.anchor();
    case Qt::ImSurroundingText:
        return documentText();
    case Qt::ImCurrentSelection:
        return documentText().sliced(
            m_cursor.selectionStart(), m_cursor.selectionEnd() - m_cursor.selectionStart());
    case Qt::ImTextBeforeCursor:
        return documentText().first(m_cursor.position());
    case Qt::ImTextAfterCursor:
        return documentText().sliced(m_cursor.position());
    default:
        return QQuickPaintedItem::inputMethodQuery(query);
    }
}

void MarkdownEditor::inputMethodEvent(QInputMethodEvent* event)
{
    m_caretEngaged = true;
    m_typingTimer.invalidate();
    m_verticalX.reset();
    if (!event->commitString().isEmpty() || event->replacementLength() > 0) {
        const auto commit = tableInput(event->commitString());
        m_cursor.beginEditBlock();
        m_cursor.removeSelectedText();
        const auto from = qsizetype(m_cursor.position()) + event->replacementStart();
        m_cursor.setPosition(documentPosition(from, m_document));
        m_cursor.setPosition(documentPosition(from + event->replacementLength(), m_document),
            QTextCursor::KeepAnchor);
        if (event->commitString().isEmpty()) {
            m_cursor.removeSelectedText();
        } else {
            m_cursor.insertText(mdedit::normalizeLineEndings(commit));
        }
        m_cursor.endEditBlock();
    }

    m_preedit = { };
    m_preedit.text = event->preeditString();
    const auto size = static_cast<int>(m_preedit.text.size());
    m_preedit.cursor = size;
    for (const auto& attribute : event->attributes()) {
        if (attribute.type == QInputMethodEvent::Cursor) {
            m_preedit.cursor = qBound(0, attribute.start, size);
            m_preedit.cursorVisible = attribute.length != 0;
        } else if (attribute.type == QInputMethodEvent::TextFormat) {
            const auto start = qBound(0, attribute.start, size);
            const auto length = qBound(0, attribute.length, size - start);
            if (length > 0) {
                m_preedit.formats.append(
                    { start, length, attribute.value.value<QTextFormat>().toCharFormat() });
            }
        } else if (attribute.type == QInputMethodEvent::Selection) {
            m_cursor.setPosition(documentPosition(attribute.start, m_document));
            m_cursor.setPosition(
                documentPosition(qsizetype(attribute.start) + attribute.length, m_document),
                QTextCursor::KeepAnchor);
        }
    }
    m_preedit.position = m_cursor.selectionStart();
    if (m_parseTimer.isActive()) {
        syncPendingParse();
    } else {
        refreshPosition();
    }
    event->accept();
}
