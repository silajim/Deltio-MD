#include "MarkdownEditor.h"

bool MarkdownEditor::findText(const QString& needle, bool matchCase, bool backwards)
{
    if (needle.isEmpty()) {
        return false;
    }
    finishComposition();
    syncPendingParse();
    const auto sensitivity = matchCase ? Qt::CaseSensitive : Qt::CaseInsensitive;
    qsizetype match = -1;
    if (backwards) {
        const auto from = m_cursor.selectionStart() - needle.size();
        if (from >= 0) {
            match = m_source.lastIndexOf(needle, from, sensitivity);
        }
        if (match < 0) {
            match = m_source.lastIndexOf(needle, -1, sensitivity);
        }
    } else {
        match = m_source.indexOf(needle, m_cursor.selectionEnd(), sensitivity);
        if (match < 0) {
            match = m_source.indexOf(needle, 0, sensitivity);
        }
    }
    if (match < 0) {
        return false;
    }
    selectRange(static_cast<int>(match), static_cast<int>(match + needle.size()));
    return true;
}

bool MarkdownEditor::replaceText(const QString& needle, const QString& replacement, bool matchCase)
{
    finishComposition();
    const auto sensitivity = matchCase ? Qt::CaseSensitive : Qt::CaseInsensitive;
    if (needle.isEmpty() || selectionText().compare(needle, sensitivity) != 0) {
        return false;
    }
    const auto text = mdedit::normalizeLineEndings(replacement);
    const mdedit::SourceRange range { m_cursor.selectionStart(), m_cursor.selectionEnd() };
    const auto end = range.start + text.size();
    if (selectionText() != text) {
        applyChange({ { { range, text } }, { end, end } });
    } else {
        selectRange(static_cast<int>(end), static_cast<int>(end));
    }
    return true;
}

int MarkdownEditor::replaceAll(const QString& needle, const QString& replacement, bool matchCase)
{
    if (needle.isEmpty()) {
        return 0;
    }
    finishComposition();
    syncPendingParse();
    const auto sensitivity = matchCase ? Qt::CaseSensitive : Qt::CaseInsensitive;
    const auto text = mdedit::normalizeLineEndings(replacement);
    mdedit::MarkdownChange change;
    int count = 0;
    for (auto match = m_source.indexOf(needle, 0, sensitivity); match >= 0;
        match = m_source.indexOf(needle, match + needle.size(), sensitivity)) {
        ++count;
        if (QStringView(m_source).sliced(match, needle.size()) != text) {
            change.edits.append({ { match, match + needle.size() }, text });
        }
    }
    if (!change.edits.isEmpty()) {
        const auto start = change.edits.constFirst().range.start;
        change.selection = { start, start + text.size() };
        applyChange(change);
    }
    return count;
}
