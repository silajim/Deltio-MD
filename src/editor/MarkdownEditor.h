#pragma once

#include "BlockLayoutCache.h"
#include "Commands.h"
#include "DocumentIO.h"
#include "ImagePreviewLoader.h"

#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QQuickPaintedItem>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class AccessibleEditor;

class MarkdownEditor : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool hasDocument READ hasDocument NOTIFY documentChanged)
    Q_PROPERTY(bool hasChanges READ hasChanges NOTIFY hasChangesChanged)
    Q_PROPERTY(QString fileName READ fileName NOTIFY documentChanged)
    Q_PROPERTY(QUrl fileUrl READ fileUrl NOTIFY documentChanged)
    Q_PROPERTY(bool changedOnDisk READ changedOnDisk NOTIFY changedOnDiskChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(
        QVariantMap editorColors READ editorColors WRITE setEditorColors NOTIFY editorColorsChanged)
    Q_PROPERTY(bool sourceMode READ sourceMode WRITE setSourceMode NOTIFY sourceModeChanged)
    Q_PROPERTY(int maximumPageWidth READ maximumPageWidth WRITE setMaximumPageWidth NOTIFY
            maximumPageWidthChanged)
    Q_PROPERTY(qreal contentY READ contentY WRITE setContentY NOTIFY contentYChanged)
    Q_PROPERTY(qreal contentHeight READ contentHeight NOTIFY contentHeightChanged)
    Q_PROPERTY(bool bold READ bold NOTIFY formatStateChanged)
    Q_PROPERTY(bool italic READ italic NOTIFY formatStateChanged)
    Q_PROPERTY(bool strike READ strike NOTIFY formatStateChanged)
    Q_PROPERTY(bool inlineCode READ inlineCode NOTIFY formatStateChanged)
    Q_PROPERTY(bool linked READ linked NOTIFY formatStateChanged)
    Q_PROPERTY(bool image READ image NOTIFY formatStateChanged)
    Q_PROPERTY(bool quoted READ quoted NOTIFY formatStateChanged)
    Q_PROPERTY(bool codeBlock READ codeBlock NOTIFY formatStateChanged)
    Q_PROPERTY(int headingLevel READ headingLevel NOTIFY formatStateChanged)
    Q_PROPERTY(int listType READ listType NOTIFY formatStateChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoAvailable)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY redoAvailable)

public:
    enum FormattingCommand {
        Bold = mdedit::Commands::Bold,
        Italic = mdedit::Commands::Italic,
        Strike = mdedit::Commands::Strike,
        InlineCode = mdedit::Commands::InlineCode,
        Heading = mdedit::Commands::Heading,
        Bullets = mdedit::Commands::Bullets,
        Numbered = mdedit::Commands::Numbered,
        Tasks = mdedit::Commands::Tasks,
        Quote = mdedit::Commands::Quote,
        CodeBlock = mdedit::Commands::CodeBlock,
        Rule = mdedit::Commands::Rule,
    };
    Q_ENUM(FormattingCommand)

    enum ListStyle {
        NoList = mdedit::Commands::NoList,
        BulletList = mdedit::Commands::BulletList,
        OrderedList = mdedit::Commands::OrderedList,
        TaskList = mdedit::Commands::TaskList,
    };
    Q_ENUM(ListStyle)

    explicit MarkdownEditor(QQuickItem* parent = nullptr);
    void paint(QPainter* painter) override;

    [[nodiscard]] bool hasDocument() const { return m_file.has_value(); }
    [[nodiscard]] bool hasChanges() const { return m_document.isModified(); }
    [[nodiscard]] QString fileName() const { return m_file ? m_file->name() : tr("Untitled"); }
    [[nodiscard]] QUrl fileUrl() const { return m_fileUrl; }
    [[nodiscard]] bool changedOnDisk() const { return m_changedOnDisk; }
    [[nodiscard]] bool hasSelection() const { return m_selection.start != m_selection.end; }
    [[nodiscard]] QVariantMap editorColors() const { return m_editorColors; }
    [[nodiscard]] bool sourceMode() const { return m_sourceMode; }
    [[nodiscard]] int maximumPageWidth() const { return m_layout.maximumPageWidth(); }
    [[nodiscard]] qreal contentY() const { return m_contentY; }
    [[nodiscard]] qreal contentHeight() const { return m_contentHeight; }
    [[nodiscard]] bool bold() const
    {
        return m_format.inlineStyles.testFlag(mdedit::InlineStyle::Bold);
    }
    [[nodiscard]] bool italic() const
    {
        return m_format.inlineStyles.testFlag(mdedit::InlineStyle::Italic);
    }
    [[nodiscard]] bool strike() const
    {
        return m_format.inlineStyles.testFlag(mdedit::InlineStyle::Strike);
    }
    [[nodiscard]] bool inlineCode() const
    {
        return m_format.inlineStyles.testFlag(mdedit::InlineStyle::Code);
    }
    [[nodiscard]] bool linked() const
    {
        return m_format.inlineStyles.testFlag(mdedit::InlineStyle::Link);
    }
    [[nodiscard]] bool image() const
    {
        return m_format.inlineStyles.testFlag(mdedit::InlineStyle::Image);
    }
    [[nodiscard]] bool quoted() const { return m_format.quoted; }
    [[nodiscard]] bool codeBlock() const { return m_format.codeBlock; }
    [[nodiscard]] int headingLevel() const { return m_format.headingLevel; }
    [[nodiscard]] int listType() const { return m_format.listType; }
    [[nodiscard]] bool canUndo() const { return m_document.isUndoAvailable(); }
    [[nodiscard]] bool canRedo() const { return m_document.isRedoAvailable(); }
    void setSourceMode(bool sourceMode);
    void setMaximumPageWidth(int maximumWidth);
    void setContentY(qreal contentY);
    void setEditorColors(const QVariantMap& colors);

    Q_INVOKABLE void newFile();
    Q_INVOKABLE QString openFile(const QUrl& url);
    Q_INVOKABLE QString saveFile();
    Q_INVOKABLE QString saveFileAs(const QUrl& url);
    Q_INVOKABLE QString localFilePath(const QUrl& url) const;
    Q_INVOKABLE QString printFile();
    Q_INVOKABLE QString exportPdf(const QUrl& url);
    Q_INVOKABLE void paste(bool plainText = false);
    Q_INVOKABLE void copyAsHtml();
    Q_INVOKABLE bool findText(const QString& needle, bool matchCase, bool backwards);
    Q_INVOKABLE bool replaceText(const QString& needle, const QString& replacement, bool matchCase);
    Q_INVOKABLE int replaceAll(const QString& needle, const QString& replacement, bool matchCase);
    Q_INVOKABLE void applyFormat(int action, int headingLevel = 0);
    Q_INVOKABLE void editLink(bool image, const QString& label, const QString& destination);
    Q_INVOKABLE QString selectionText() const;
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    [[nodiscard]] QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

signals:
    void documentChanged();
    void changedOnDiskChanged();
    void hasChangesChanged();
    void selectionChanged();
    void editorColorsChanged();
    void sourceModeChanged();
    void maximumPageWidthChanged();
    void contentYChanged();
    void contentHeightChanged();
    void formatStateChanged();
    void undoAvailable(bool available);
    void redoAvailable(bool available);

protected:
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseUngrabEvent() override;
    void hoverMoveEvent(QHoverEvent* event) override;
    void hoverLeaveEvent(QHoverEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void inputMethodEvent(QInputMethodEvent* event) override;

private:
    friend class AccessibleEditor;
    enum class SelectionUnit { Character, Word, Line };
    struct TablePosition {
        const mdedit::SyntaxTable* table = nullptr;
        qsizetype row = -1;
        qsizetype column = -1;
    };

    [[nodiscard]] QString documentText() const;
    void resetFile(std::optional<mdedit::MarkdownFile> file, const QUrl& url);
    void watchFile();
    void checkDisk();
    void setChangedOnDisk(bool changed);
    static void installAccessibility();
    void notifyAccessibleTextChange(QStringView before);
    void notifyAccessibleSelection(mdedit::SourceRange previousSelection);
    void refreshAfterEdit();
    void refreshPosition(bool followCaret = true);
    void rebuildDisplay();
    void syncPendingParse();
    void ensureCaretVisible();
    void restartBlink();
    void updateInputMethod();
    void refreshFormatState();
    void applyChange(const mdedit::MarkdownChange& change);
    [[nodiscard]] bool handleListInput(mdedit::Commands::ListInput input);
    [[nodiscard]] TablePosition tableRowAt(qsizetype position) const;
    [[nodiscard]] TablePosition selectedTableCell() const;
    [[nodiscard]] bool focusTableCell(TablePosition location);
    [[nodiscard]] bool moveTableCell(bool backwards);
    [[nodiscard]] QString tableInput(QString text);
    [[nodiscard]] qreal scrollProgress() const;

    void moveCaret(qsizetype position, bool extend);
    void selectRange(int start, int end);
    void insertText(QString text, bool typing = false);
    void refreshAfterTyping();
    struct FencedCode {
        qsizetype openingStart;
        qsizetype contentStart;
        // The newline before the closing fence, or the end of an unclosed block.
        qsizetype contentEnd;
        // -1 when the block has no closing fence.
        qsizetype closingEnd;
        QString fence;
    };
    [[nodiscard]] QList<FencedCode> fencedCodeBlocks() const;
    [[nodiscard]] bool editAtCodeBlockEdge(bool backward);
    [[nodiscard]] bool leaveCodeBlock(bool enter);
    void clearPendingStyles();
    [[nodiscard]] bool togglePendingStyle(
        mdedit::Commands::Action command, mdedit::InlineStyle style);
    [[nodiscard]] mdedit::InlineStyles stylesEndingAt(
        qsizetype& position, bool withCode = false) const;
    [[nodiscard]] bool breakStyledRun();
    [[nodiscard]] bool insertIntoCode(const QString& text, bool join);
    [[nodiscard]] bool typeBacktick();
    void deleteCharacter(bool backward);
    void undoRedo(bool redo);
    void copy(bool cut);
    void finishComposition();
    [[nodiscard]] bool handleMovement(const QKeyEvent& event);
    [[nodiscard]] qsizetype positionAt(QPointF point) const;
    [[nodiscard]] mdedit::SourceRange selectionAt(qsizetype position, SelectionUnit unit) const;
    void beginMouseSelection(QMouseEvent* event, SelectionUnit unit);

    QTextDocument m_document;
    QTextCursor m_cursor;
    std::optional<mdedit::MarkdownFile> m_file;
    QUrl m_fileUrl;
    QFileSystemWatcher m_fileWatcher;
    QTimer m_fileChangeTimer;
    QString m_originalText;
    QString m_source;
    mdedit::SyntaxMap m_syntax;
    mdedit::Commands::State m_format;
    // Inline styles turned on with an empty selection. They wrap the next text typed at
    // m_pendingAt, so no empty marker pair is ever shown.
    mdedit::InlineStyles m_pendingStyles;
    qsizetype m_pendingAt = -1;
    // Closing markers a typed space skipped past, which the next typed word moves after itself.
    mdedit::InlineStyles m_carriedStyles;
    std::optional<mdedit::SourceRange> m_carriedMarkers;
    // Backticks typed in a row into the pending inline code; three on an empty line make a
    // code block.
    int m_backticks = 0;
    mdedit::BlockLayoutCache m_layout;
    QPalette m_palette;
    QVariantMap m_editorColors;
    mdedit::ImagePreviewLoader m_imageLoader;
    mdedit::Preedit m_preedit;
    mdedit::SourceRange m_dragOrigin { };
    mdedit::SourceRange m_selection { };
    QRectF m_cursorRect;
    QPointF m_doubleClickPoint;
    QTimer m_parseTimer;
    QTimer m_blinkTimer;
    QElapsedTimer m_typingTimer;
    QElapsedTimer m_doubleClickTimer;
    std::optional<qreal> m_verticalX;
    SelectionUnit m_dragUnit = SelectionUnit::Character;
    int m_typingEnd = -1;
    int m_accessibleCursor = -1;
    qreal m_contentY = 0;
    qreal m_contentHeight = 0;
    bool m_sourceMode = false;
    bool m_displayDirty = true;
    bool m_caretEngaged = false;
    bool m_caretVisible = false;
    bool m_dragging = false;
    bool m_changedOnDisk = false;
};
