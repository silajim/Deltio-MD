#include "MarkdownEditor.h"

#include "MarkdownParser.h"

#include <QGuiApplication>
#include <QInputMethod>
#include <QPainter>
#include <QPalette>
#include <QStyleHints>
#include <QWheelEvent>
#include <QtNumeric>

#include <utility>

MarkdownEditor::MarkdownEditor(QQuickItem* parent)
    : QQuickPaintedItem(parent)
    , m_cursor(&m_document)
    , m_palette(QGuiApplication::palette())
{
    installAccessibility();
    setOpaquePainting(true);
    setActiveFocusOnTab(true);
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    setFlag(ItemAcceptsInputMethod, true);

    m_parseTimer.setSingleShot(true);
    m_parseTimer.setInterval(24);
    m_fileChangeTimer.setSingleShot(true);
    m_fileChangeTimer.setInterval(100);
    connect(&m_fileWatcher, &QFileSystemWatcher::fileChanged, this,
        [this] { m_fileChangeTimer.start(); });
    connect(&m_fileWatcher, &QFileSystemWatcher::directoryChanged, this,
        [this] { m_fileChangeTimer.start(); });
    connect(&m_fileChangeTimer, &QTimer::timeout, this, &MarkdownEditor::checkDisk);
    // Throttle rather than debounce so a fast burst of edits still updates the display.
    connect(&m_document, &QTextDocument::contentsChanged, this, [this] {
        if (!m_parseTimer.isActive()) {
            m_parseTimer.start();
        }
    });
    connect(&m_document, &QTextDocument::undoAvailable, this, &MarkdownEditor::undoAvailable);
    connect(&m_document, &QTextDocument::redoAvailable, this, &MarkdownEditor::redoAvailable);
    connect(
        &m_document, &QTextDocument::modificationChanged, this, &MarkdownEditor::hasChangesChanged);
    connect(&m_parseTimer, &QTimer::timeout, this, &MarkdownEditor::refreshAfterEdit);
    connect(&m_blinkTimer, &QTimer::timeout, this, [this] {
        if (m_parseTimer.isActive()) {
            // The layout still shows the text before the last edit.
            return;
        }
        m_caretVisible = !m_caretVisible;
        update();
    });
    connect(&m_imageLoader, &mdedit::ImagePreviewLoader::ready, this,
        [this](const QString& source, const QImage& image) {
            if (!image.isNull()) {
                m_layout.setImage(source, image);
                setContentY(m_contentY);
            }
        });
    rebuildDisplay();
}

void MarkdownEditor::paint(QPainter* painter)
{
    painter->fillRect(boundingRect(), m_palette.base());
    painter->setRenderHint(QPainter::TextAntialiasing);
    painter->setClipRect(boundingRect());
    m_layout.paint(*painter, m_contentY, m_selection);
    if (!m_file && m_source.isEmpty() && !m_caretEngaged) {
        painter->setPen(m_palette.placeholderText().color());
        painter->drawText(
            boundingRect(), Qt::AlignCenter, tr("Open a Markdown file or start typing"));
    }
    if (hasActiveFocus() && m_caretEngaged && m_pendingStyles.testFlag(mdedit::InlineStyle::Code)
        && m_pendingAt == m_cursor.position() && !m_cursorRect.isEmpty()) {
        // Inline code that is on but still empty: show where the code will go.
        auto shade = m_palette.text().color();
        shade.setAlpha(24);
        painter->fillRect(
            QRectF(m_cursorRect.left() - 4, m_cursorRect.top(), 9, m_cursorRect.height()), shade);
    }
    if (hasActiveFocus() && m_caretEngaged && m_caretVisible && m_preedit.cursorVisible) {
        painter->fillRect(m_cursorRect, m_palette.text());
    }
}

void MarkdownEditor::setEditorColors(const QVariantMap& colors)
{
    if (m_editorColors != colors) {
        m_editorColors = colors;
        m_palette = QGuiApplication::palette();
        const auto setColor = [&](QPalette::ColorRole role, const QString& name) {
            const auto color = colors.value(name).value<QColor>();
            if (color.isValid()) {
                m_palette.setColor(role, color);
            }
        };
        setColor(QPalette::Base, QStringLiteral("base"));
        setColor(QPalette::Text, QStringLiteral("text"));
        setColor(QPalette::Link, QStringLiteral("link"));
        setColor(QPalette::Highlight, QStringLiteral("highlight"));
        setColor(QPalette::HighlightedText, QStringLiteral("highlightedText"));
        setColor(QPalette::PlaceholderText, QStringLiteral("placeholderText"));
        m_layout.setPalette(m_palette);
        setContentY(m_contentY);
        emit editorColorsChanged();
    }
}

void MarkdownEditor::setSourceMode(bool sourceMode)
{
    if (sourceMode == m_sourceMode) {
        return;
    }
    finishComposition();
    syncPendingParse();
    clearPendingStyles();
    refreshFormatState();
    m_typingTimer.invalidate();
    const auto progress = scrollProgress();
    m_sourceMode = sourceMode;
    m_displayDirty = true;
    rebuildDisplay();
    setContentY(progress * qMax<qreal>(0, m_layout.contentHeight() - height()));
    updateInputMethod();
    emit sourceModeChanged();
}

void MarkdownEditor::setMaximumPageWidth(int maximumWidth)
{
    if (maximumWidth < 0 || maximumWidth == maximumPageWidth()) {
        return;
    }
    const auto progress = scrollProgress();
    m_layout.setMaximumPageWidth(maximumWidth);
    setContentY(progress * qMax<qreal>(0, m_layout.contentHeight() - height()));
    emit maximumPageWidthChanged();
}

qreal MarkdownEditor::scrollProgress() const
{
    const auto travel = m_contentHeight - height();
    return travel > 0 ? m_contentY / travel : 0;
}

void MarkdownEditor::rebuildDisplay()
{
    using mdedit::DisplayMapper;
    if (m_displayDirty) {
        m_layout.setBlocks(m_sourceMode ? DisplayMapper::raw(m_source)
                                        : DisplayMapper::editable(m_source, m_syntax),
            m_sourceMode);
        m_displayDirty = false;
    }
    m_layout.setPreedit(m_preedit);
}

QString MarkdownEditor::documentText() const
{
    return m_document.toRawText().replace(QChar::ParagraphSeparator, u'\n');
}

void MarkdownEditor::syncPendingParse()
{
    if (m_parseTimer.isActive()) {
        m_parseTimer.stop();
        refreshAfterEdit();
    }
}

void MarkdownEditor::refreshAfterEdit()
{
    const auto before = m_source;
    m_source = documentText();
    constexpr qsizetype largeDocument = 256 * 1024;
    const auto edit = !m_displayDirty && m_source.size() >= largeDocument
        ? mdedit::MarkdownParser::updatePlainText(m_syntax, before, m_source)
        : std::nullopt;
    if (edit) {
        m_layout.shiftSource(*edit);
        if (m_sourceMode) {
            m_layout.setRegion(mdedit::DisplayMapper::rawLine(m_source, edit->removed.start));
        } else {
            m_layout.setRegion(
                mdedit::DisplayMapper::region(m_source, m_syntax, edit->removed.start));
        }
    } else {
        m_syntax = mdedit::MarkdownParser::parse(m_source);
        m_displayDirty = true;
    }
    notifyAccessibleTextChange(before);
    refreshPosition();
}

void MarkdownEditor::refreshPosition(bool followCaret)
{
    const auto previousSelection = m_selection;
    m_selection = { m_cursor.selectionStart(), m_cursor.selectionEnd() };
    if (m_pendingStyles && (m_cursor.hasSelection() || m_cursor.position() != m_pendingAt)) {
        clearPendingStyles();
    }
    rebuildDisplay();
    setContentY(m_contentY);
    if (followCaret && m_caretEngaged) {
        ensureCaretVisible();
    }
    restartBlink();
    refreshFormatState();
    updateInputMethod();
    if (previousSelection != m_selection) {
        emit selectionChanged();
    }
    notifyAccessibleSelection(previousSelection);
}

void MarkdownEditor::refreshFormatState()
{
    auto state = mdedit::Commands::state(m_source, m_syntax, m_selection);
    state.inlineStyles |= m_pendingStyles;
    if (m_format != state) {
        m_format = state;
        emit formatStateChanged();
    }
}

QString MarkdownEditor::selectionText() const
{
    return documentText().sliced(
        m_cursor.selectionStart(), m_cursor.selectionEnd() - m_cursor.selectionStart());
}

void MarkdownEditor::applyFormat(int action, int headingLevel)
{
    if (action < mdedit::Commands::Bold || action > mdedit::Commands::Rule) {
        return;
    }
    finishComposition();
    syncPendingParse();
    const auto command = static_cast<mdedit::Commands::Action>(action);
    const auto inlineStyle = [command]() -> std::optional<mdedit::InlineStyle> {
        switch (command) {
        case mdedit::Commands::Bold:
            return mdedit::InlineStyle::Bold;
        case mdedit::Commands::Italic:
            return mdedit::InlineStyle::Italic;
        case mdedit::Commands::Strike:
            return mdedit::InlineStyle::Strike;
        case mdedit::Commands::InlineCode:
            return mdedit::InlineStyle::Code;
        default:
            return std::nullopt;
        }
    }();
    if (inlineStyle && togglePendingStyle(command, *inlineStyle)) {
        return;
    }
    applyChange(mdedit::Commands::format(m_source, m_syntax, m_selection, command, headingLevel));
}

bool MarkdownEditor::togglePendingStyle(mdedit::Commands::Action command, mdedit::InlineStyle style)
{
    if (m_cursor.hasSelection() || m_sourceMode) {
        return false;
    }
    auto runEnd = qsizetype(m_cursor.position());
    const auto ending = stylesEndingAt(runEnd, true);
    if (m_pendingStyles.testFlag(style)) {
        m_pendingStyles.setFlag(style, false);
    } else if (ending.testFlag(style)) {
        // At the end of a run the command turns the style off for what is typed next, as in a
        // word processor, instead of removing it from the whole run.
        m_cursor.setPosition(static_cast<int>(runEnd));
        refreshPosition();
        m_pendingStyles = ending & ~mdedit::InlineStyles(style);
    } else {
        // Inside existing formatting the command removes it, and in code blocks it does nothing.
        const auto current = mdedit::Commands::state(m_source, m_syntax, m_selection);
        if (current.inlineStyles.testFlag(style)) {
            return false;
        }
        if (mdedit::Commands::format(m_source, m_syntax, m_selection, command).edits.isEmpty()) {
            emit formatStateChanged();
            return true;
        }
        m_pendingStyles.setFlag(style);
    }
    m_pendingAt = m_pendingStyles ? m_cursor.position() : -1;
    m_caretEngaged = true;
    refreshFormatState();
    // Checkable toolbar actions toggle themselves, so resync them even when nothing changed.
    emit formatStateChanged();
    restartBlink();
    return true;
}

void MarkdownEditor::editLink(bool image, const QString& label, const QString& destination)
{
    finishComposition();
    syncPendingParse();
    applyChange(mdedit::Commands::link(m_source, m_syntax, m_selection, image, label, destination));
}

void MarkdownEditor::applyChange(const mdedit::MarkdownChange& change)
{
    if (change.edits.isEmpty()) {
        emit formatStateChanged();
        return;
    }
    const bool backwards = m_cursor.position() < m_cursor.anchor();
    m_typingTimer.invalidate();
    m_verticalX.reset();
    m_caretEngaged = true;
    m_cursor.beginEditBlock();
    for (auto edit = change.edits.crbegin(); edit != change.edits.crend(); ++edit) {
        m_cursor.setPosition(static_cast<int>(edit->range.start));
        m_cursor.setPosition(static_cast<int>(edit->range.end), QTextCursor::KeepAnchor);
        if (edit->text.isEmpty()) {
            m_cursor.removeSelectedText();
        } else {
            m_cursor.insertText(edit->text);
        }
    }
    m_cursor.endEditBlock();
    const auto [start, end] = change.selection;
    m_cursor.setPosition(static_cast<int>(backwards ? end : start));
    m_cursor.setPosition(static_cast<int>(backwards ? start : end), QTextCursor::KeepAnchor);
    if (m_parseTimer.isActive()) {
        syncPendingParse();
    } else {
        refreshPosition();
    }
}

bool MarkdownEditor::handleListInput(mdedit::Commands::ListInput input)
{
    syncPendingParse();
    const auto change = mdedit::Commands::smartList(m_source, m_syntax, m_selection, input);
    if (!change) {
        return false;
    }
    applyChange(*change);
    return true;
}

void MarkdownEditor::undo()
{
    finishComposition();
    undoRedo(false);
}

void MarkdownEditor::redo()
{
    finishComposition();
    undoRedo(true);
}

void MarkdownEditor::ensureCaretVisible()
{
    if (height() <= 0) {
        return;
    }
    if (m_cursorRect.isEmpty()) {
        const auto caret = m_preedit.text.isEmpty() ? m_cursor.position() : m_preedit.position;
        setContentY(m_layout.caretBlockTop(caret));
    }
    if (m_cursorRect.top() < 0) {
        setContentY(m_contentY + m_cursorRect.top());
    } else if (m_cursorRect.bottom() > height()) {
        setContentY(m_contentY + m_cursorRect.bottom() - height());
    }
}

void MarkdownEditor::restartBlink()
{
    m_caretVisible = hasActiveFocus();
    const auto flash = QGuiApplication::styleHints()->cursorFlashTime();
    if (m_caretVisible && m_caretEngaged && flash > 0) {
        m_blinkTimer.start(qMax(1, flash / 2));
    } else {
        m_blinkTimer.stop();
    }
    update();
}

void MarkdownEditor::updateInputMethod()
{
    if (hasActiveFocus()) {
        QGuiApplication::inputMethod()->update(Qt::ImQueryInput | Qt::ImAbsolutePosition);
    }
}

void MarkdownEditor::setContentY(qreal contentY)
{
    if (!qIsFinite(contentY)) {
        return;
    }
    const auto y = m_layout.updateViewport(contentY, height());
    const auto contentHeight = m_layout.contentHeight();
    const bool yChanged = m_contentY != y;
    const bool heightChanged = m_contentHeight != contentHeight;
    m_contentY = y;
    m_contentHeight = contentHeight;
    for (const auto& source : m_layout.visibleImages()) {
        m_imageLoader.request(source);
    }
    const auto caret = m_preedit.text.isEmpty() ? m_cursor.position() : m_preedit.position;
    m_cursorRect = m_layout.caretRect(caret).translated(0, -m_contentY);
    if (heightChanged) {
        emit contentHeightChanged();
    }
    if (yChanged) {
        emit contentYChanged();
        updateInputMethod();
    }
    update();
}

void MarkdownEditor::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry)
{
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size()) {
        m_layout.setWidth(newGeometry.width());
        setContentY(m_contentY);
        updateInputMethod();
    }
}

void MarkdownEditor::wheelEvent(QWheelEvent* event)
{
    const auto pixels = event->pixelDelta().y();
    const qreal angle = event->angleDelta().y();
    const auto lines = QGuiApplication::styleHints()->wheelScrollLines();
    const auto distance = pixels != 0 ? pixels : angle / 120 * lines * 20;
    setContentY(m_contentY - distance);
    event->accept();
}
