#include "MarkdownEditor.h"

#include <QAccessible>
#include <QAccessibleObject>
#include <QQuickWindow>

class AccessibleEditor : public QAccessibleObject,
                         public QAccessibleTextInterface,
                         public QAccessibleEditableTextInterface,
                         public QAccessibleActionInterface {
public:
    explicit AccessibleEditor(MarkdownEditor* item)
        : QAccessibleObject(item)
    {
    }

    QAccessible::Role role() const override { return QAccessible::EditableText; }
    QWindow* window() const override { return editor()->window(); }
    int childCount() const override { return 0; }
    int indexOfChild(const QAccessibleInterface*) const override { return -1; }
    QAccessibleInterface* child(int) const override { return nullptr; }

    QAccessibleInterface* parent() const override
    {
        const auto* host = editor()->window();
        for (auto* item = editor()->parentItem(); item && (!host || item != host->contentItem());
            item = item->parentItem()) {
            if (auto* interface = QAccessible::queryAccessibleInterface(item)) {
                return interface;
            }
        }
        return QAccessible::queryAccessibleInterface(window());
    }

    QRect rect() const override { return screenRect(editor()->boundingRect()); }

    QAccessible::State state() const override
    {
        QAccessible::State state;
        state.focusable = true;
        state.focused = editor()->hasActiveFocus();
        state.disabled = !editor()->isEnabled();
        state.invisible = !editor()->isVisible() || !window() || !window()->isVisible();
        state.editable = true;
        state.multiLine = true;
        state.selectableText = true;
        return state;
    }

    QString text(QAccessible::Text type) const override
    {
        switch (type) {
        case QAccessible::Name:
            return MarkdownEditor::tr("Markdown editor");
        case QAccessible::Description:
            return MarkdownEditor::tr("Editable Markdown source");
        case QAccessible::Value:
            return editor()->documentText();
        default:
            return { };
        }
    }

    void setText(QAccessible::Text type, const QString& value) override
    {
        if (type == QAccessible::Value) {
            replaceText(0, characterCount(), value);
        }
    }

    void* interface_cast(QAccessible::InterfaceType type) override
    {
        switch (type) {
        case QAccessible::TextInterface:
            return static_cast<QAccessibleTextInterface*>(this);
        case QAccessible::EditableTextInterface:
            return static_cast<QAccessibleEditableTextInterface*>(this);
        case QAccessible::ActionInterface:
            return static_cast<QAccessibleActionInterface*>(this);
        default:
            return nullptr;
        }
    }

    int characterCount() const override { return editor()->m_document.characterCount() - 1; }
    int cursorPosition() const override { return editor()->m_cursor.position(); }
    int selectionCount() const override { return editor()->m_cursor.hasSelection() ? 1 : 0; }

    void selection(int index, int* start, int* end) const override
    {
        const auto& cursor = editor()->m_cursor;
        const bool selected = index == 0 && cursor.hasSelection();
        *start = selected ? cursor.selectionStart() : -1;
        *end = selected ? cursor.selectionEnd() : -1;
    }

    void setCursorPosition(int position) override { setSelection(0, position, position); }
    void addSelection(int start, int end) override { setSelection(0, start, end); }
    void removeSelection(int index) override
    {
        if (index == 0) {
            setCursorPosition(cursorPosition());
        }
    }

    void setSelection(int index, int start, int end) override
    {
        if (index == 0) {
            editor()->finishComposition();
            editor()->syncPendingParse();
            editor()->selectRange(adjustOffset(start), adjustOffset(end));
        }
    }

    QString text(int start, int end) const override
    {
        QTextCursor cursor(&editor()->m_document);
        start = adjustOffset(start);
        end = adjustOffset(end);
        if (start >= end) {
            return { };
        }
        cursor.setPosition(start);
        cursor.setPosition(end, QTextCursor::KeepAnchor);
        return cursor.selectedText().replace(QChar::ParagraphSeparator, u'\n');
    }

    QString textAtOffset(
        int offset, QAccessible::TextBoundaryType boundary, int* start, int* end) const override
    {
        return QAccessibleTextInterface::textAtOffset(adjustOffset(offset), boundary, start, end);
    }

    QString textBeforeOffset(
        int offset, QAccessible::TextBoundaryType boundary, int* start, int* end) const override
    {
        return QAccessibleTextInterface::textBeforeOffset(
            adjustOffset(offset), boundary, start, end);
    }

    QString textAfterOffset(
        int offset, QAccessible::TextBoundaryType boundary, int* start, int* end) const override
    {
        return QAccessibleTextInterface::textAfterOffset(
            adjustOffset(offset), boundary, start, end);
    }

    QRect characterRect(int offset) const override
    {
        editor()->syncPendingParse();
        offset = adjustOffset(offset);
        auto cursor = editor()->m_layout.caretRect(offset, false);
        if (cursor.isEmpty()) {
            return { };
        }
        auto nextOffset = offset + 1;
        if (editor()->m_document.characterAt(nextOffset).isLowSurrogate()) {
            ++nextOffset;
        }
        if (nextOffset <= characterCount()) {
            const auto next = editor()->m_layout.caretRect(nextOffset, false);
            if (!next.isEmpty() && qFuzzyCompare(next.y(), cursor.y())) {
                const auto width = qAbs(next.x() - cursor.x());
                cursor.setLeft(qMin(cursor.x(), next.x()));
                cursor.setWidth(qMax<qreal>(1, width));
            }
        }
        const auto visible
            = cursor.translated(0, -editor()->contentY()).intersected(editor()->boundingRect());
        return screenRect(visible);
    }

    int offsetAtPoint(const QPoint& point) const override
    {
        if (!rect().contains(point)) {
            return -1;
        }
        editor()->syncPendingParse();
        return static_cast<int>(editor()->positionAt(editor()->mapFromGlobal(point)));
    }

    void scrollToSubstring(int start, int end) override
    {
        editor()->syncPendingParse();
        const auto offset = qMin(adjustOffset(start), adjustOffset(end));
        const auto caret = editor()->m_layout.caretRect(offset, false);
        if (caret.isEmpty() || caret.top() < editor()->contentY()
            || caret.bottom() > editor()->contentY() + editor()->height()) {
            editor()->setContentY(
                caret.isEmpty() ? editor()->m_layout.caretBlockTop(offset) : caret.top());
        }
    }

    QString attributes(int offset, int* start, int* end) const override
    {
        const bool valid = offset >= -2 && offset <= characterCount();
        *start = valid ? 0 : -1;
        *end = valid ? characterCount() : -1;
        return { };
    }

    void deleteText(int start, int end) override { replaceText(start, end, { }); }
    void insertText(int offset, const QString& value) override
    {
        replaceText(offset, offset, value);
    }

    void replaceText(int start, int end, const QString& value) override
    {
        if (!editor()->isEnabled()) {
            return;
        }
        editor()->finishComposition();
        start = adjustOffset(start);
        end = adjustOffset(end);
        if (start > 0 && editor()->m_document.characterAt(start).isLowSurrogate()) {
            --start;
        }
        if (end > 0 && editor()->m_document.characterAt(end).isLowSurrogate()) {
            --end;
        }
        if (start > end || (start == end && value.isEmpty())) {
            return;
        }
        const auto replacement = mdedit::normalizeLineEndings(value);
        const auto caret = start + replacement.size();
        editor()->applyChange({ { { { start, end }, replacement } }, { caret, caret } });
    }

    QStringList actionNames() const override { return { setFocusAction() }; }
    QStringList keyBindingsForAction(const QString&) const override { return { }; }
    void doAction(const QString& name) override
    {
        if (name == setFocusAction()) {
            editor()->forceActiveFocus();
        }
    }

private:
    MarkdownEditor* editor() const { return static_cast<MarkdownEditor*>(object()); }

    int adjustOffset(int offset) const
    {
        if (offset == -2) {
            return cursorPosition();
        }
        return offset == -1 ? characterCount() : qBound(0, offset, characterCount());
    }

    QRect screenRect(const QRectF& rect) const
    {
        if (!window() || rect.isEmpty()) {
            return { };
        }
        return editor()->mapRectToScene(rect).toAlignedRect().translated(
            window()->mapToGlobal(QPoint()));
    }
};

namespace {

QAccessibleInterface* createAccessibleEditor(const QString& type, QObject* object)
{
    if (type == QLatin1StringView("MarkdownEditor")) {
        return new AccessibleEditor(static_cast<MarkdownEditor*>(object));
    }
    return nullptr;
}

} // namespace

void MarkdownEditor::installAccessibility()
{
    static const bool installed = [] {
        QAccessible::installFactory(createAccessibleEditor);
        return true;
    }();
    Q_UNUSED(installed);
}

void MarkdownEditor::notifyAccessibleTextChange(QStringView before)
{
    if (!QAccessible::isActive() || before == m_source) {
        return;
    }
    qsizetype start = 0;
    const auto size = qMin(before.size(), m_source.size());
    while (start < size && before[start] == m_source[start]) {
        ++start;
    }
    if (start > 0 && start < size
        && (before[start].isLowSurrogate() || m_source[start].isLowSurrogate())) {
        --start;
    }
    qsizetype beforeEnd = before.size();
    qsizetype afterEnd = m_source.size();
    while (
        beforeEnd > start && afterEnd > start && before[beforeEnd - 1] == m_source[afterEnd - 1]) {
        --beforeEnd;
        --afterEnd;
    }
    if (afterEnd < m_source.size() && m_source[afterEnd].isLowSurrogate()) {
        ++beforeEnd;
        ++afterEnd;
    }
    QAccessibleTextUpdateEvent event(this, static_cast<int>(start),
        before.sliced(start, beforeEnd - start).toString(),
        m_source.sliced(start, afterEnd - start));
    event.setCursorPosition(m_cursor.position());
    QAccessible::updateAccessibility(&event);
}

void MarkdownEditor::notifyAccessibleSelection(mdedit::SourceRange previousSelection)
{
    if (!QAccessible::isActive()) {
        m_accessibleCursor = -1;
        return;
    }
    const auto position = m_cursor.position();
    if (previousSelection != m_selection
        && (previousSelection.start != previousSelection.end || hasSelection())) {
        QAccessibleTextSelectionEvent event(this, hasSelection() ? m_cursor.selectionStart() : -1,
            hasSelection() ? m_cursor.selectionEnd() : -1);
        event.setCursorPosition(position);
        QAccessible::updateAccessibility(&event);
    } else if (position != m_accessibleCursor) {
        QAccessibleTextCursorEvent event(this, position);
        QAccessible::updateAccessibility(&event);
    }
    m_accessibleCursor = position;
}
