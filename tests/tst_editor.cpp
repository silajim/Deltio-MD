#include "MarkdownEditor.h"
#include "MarkdownParser.h"

#include <QAccessible>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMimeData>
#include <QPainter>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSaveFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace mdedit;

namespace {

class TestSurface : public MarkdownEditor {
public:
    TestSurface() { setSize(QSizeF(600, 300)); }

    using MarkdownEditor::inputMethodEvent;
    using MarkdownEditor::keyPressEvent;
    using MarkdownEditor::mouseDoubleClickEvent;
    using MarkdownEditor::mouseMoveEvent;
    using MarkdownEditor::mousePressEvent;
    using MarkdownEditor::mouseReleaseEvent;

    [[nodiscard]] QString text() const
    {
        return inputMethodQuery(Qt::ImSurroundingText).toString();
    }
    [[nodiscard]] QString selection() const
    {
        return inputMethodQuery(Qt::ImCurrentSelection).toString();
    }
    [[nodiscard]] int position() const { return inputMethodQuery(Qt::ImCursorPosition).toInt(); }
};

void key(TestSurface& editor, Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier,
    const QString& text = { })
{
    QKeyEvent event(QEvent::KeyPress, key, modifiers, text);
    editor.keyPressEvent(&event);
}

void shortcut(TestSurface& editor, QKeySequence::StandardKey command)
{
    const auto combination = QKeySequence(command)[0];
    key(editor, combination.key(), combination.keyboardModifiers());
}

void mouse(TestSurface& editor, QPointF point, QEvent::Type type)
{
    const bool release = type == QEvent::MouseButtonRelease;
    QMouseEvent event(type, point, point, point, Qt::LeftButton,
        release ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
    if (type == QEvent::MouseButtonPress) {
        editor.mousePressEvent(&event);
    } else if (type == QEvent::MouseButtonDblClick) {
        editor.mouseDoubleClickEvent(&event);
    } else if (type == QEvent::MouseMove) {
        editor.mouseMoveEvent(&event);
    } else {
        editor.mouseReleaseEvent(&event);
    }
}

QUrl fixture(const QTemporaryDir& directory, const QByteArray& bytes)
{
    QFile file(directory.filePath(QStringLiteral("test.md")));
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) {
        return { };
    }
    return QUrl::fromLocalFile(file.fileName());
}

} // namespace

class TestEditor : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void hiddenMarkers();
    void clickingFormattedTextKeepsMarkersHidden();
    void markersInContinuedQuote();
    void escapedText();
    void inlineEditing();
    void mouseSelection();
    void keyboardClipboard();
    void undoTypingBurst();
    void pendingInlineStyles();
    void enterInsertsLine();
    void trailingSpaceMovesCaret();
    void inputMethod();
    void typedBackticks();
    void backticksInCode();
    void inlineRunEdges();
    void codeBlockEdges();
    void windowInputRouting();
    void formattingAndListKeys();
    void toolbarShortcuts();
    void taskCheckboxClicks();
    void footnoteClick();
    void relativeImagePreview();
    void fileLifecycle();
    void externalChanges();
    void findAndReplace();
    void richClipboard();
    void pdfExport();
    void accessibility();
    void appFilesAndSettings();
    void tableGridEditing();
    void largeDocument();

private:
    QTemporaryDir m_settings;
};

void TestEditor::tableGridEditing()
{
    const auto source = QStringLiteral("| Name | Qty | Note |\n| --- | ---: | --- |\n"
                                       "| **bolt** | 2 | |\n| nut |");
    QTemporaryDir directory;
    const auto url = fixture(directory, source.toUtf8());
    QVERIFY(url.isValid());
    TestSurface editor;
    QVERIFY(editor.openFile(url).isEmpty());
    QVERIFY(editor.findText(QStringLiteral("**bolt**"), true, false));
    key(editor, Qt::Key_Tab);
    QCOMPARE(editor.selectionText(), QStringLiteral("2"));
    QGuiApplication::clipboard()->setText(QStringLiteral("3|4\n5"));
    editor.paste(true);
    QVERIFY(editor.text().contains(QStringLiteral("| **bolt** | 3\\|4 5 | |")));
    key(editor, Qt::Key_Tab);
    QVERIFY(editor.selectionText().isEmpty());
    key(editor, Qt::Key_A, Qt::NoModifier, QStringLiteral("ok"));
    key(editor, Qt::Key_Tab);
    QCOMPARE(editor.selectionText(), QStringLiteral("nut"));
    key(editor, Qt::Key_Tab);
    QVERIFY(editor.selectionText().isEmpty());
    key(editor, Qt::Key_A, Qt::NoModifier, QStringLiteral("9"));
    key(editor, Qt::Key_Backtab, Qt::ShiftModifier);
    QCOMPARE(editor.selectionText(), QStringLiteral("nut"));
    key(editor, Qt::Key_Backtab, Qt::ShiftModifier);
    QCOMPARE(editor.selectionText(), QStringLiteral("ok"));
    editor.undo();
    editor.undo();
    editor.undo();
    editor.undo();
    QCOMPARE(editor.text(), source);
}

void TestEditor::largeDocument()
{
    if (!qEnvironmentVariableIsSet("MDEDIT_BENCHMARK")) {
        QSKIP("Set MDEDIT_BENCHMARK to run the 5 MB editing benchmark.");
    }

    const QByteArray section
        = "# Weekly notes\n\n"
          "This paragraph contains **bold text**, *emphasis*, and a [link](https://example.com). "
          "It wraps over multiple lines and provides a place to edit a realistic amount of "
          "text.\n\n"
          "- [x] Review the previous notes\n- [ ] Follow up on open questions\n\n"
          "> Keep the Markdown source readable while the formatted view is active.\n\n"
          "```cpp\nreturn 42;\n```\n\n"
          "| Item | Status |\n| --- | --- |\n| Example | Complete |\n\n";
    const auto source = section.repeated(5'000'000 / section.size() + 1);
    QTemporaryDir directory;
    const auto url = fixture(directory, source);
    QVERIFY(url.isValid());
    TestSurface editor;
    QElapsedTimer timer;
    timer.start();
    QVERIFY(editor.openFile(url).isEmpty());
    const auto openMs = timer.elapsed();
    timer.restart();
    for (int step = 0; step < 20; ++step) {
        key(editor, Qt::Key_Right);
    }
    const auto movingMs = timer.elapsed();
    timer.restart();
    key(editor, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
    key(editor, Qt::Key_Right);
    const auto editingMs = timer.elapsed();
    QCOMPARE(editor.text().size(), source.size() + 1);

    timer.restart();
    for (int step = 1; step <= 20; ++step) {
        editor.setContentY(editor.contentHeight() * step / 22);
    }
    qInfo().nospace() << source.size() << " bytes, open " << openMs << " ms, 20 caret moves "
                      << movingMs << " ms, edit and move " << editingMs << " ms, 20 scroll jumps "
                      << timer.elapsed() << " ms";
}

void TestEditor::initTestCase()
{
    QVERIFY(m_settings.isValid());
    QCoreApplication::setOrganizationName(QStringLiteral("mdedit tests"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settings.path());
    qmlRegisterType<MarkdownEditor>("MdEdit", 1, 0, "MarkdownEditor");
    qmlRegisterType(QUrl(QStringLiteral("qrc:/test/FormattingToolbar.qml")), "MdEdit", 1, 0,
        "FormattingToolbar");
    qmlRegisterType(QUrl(QStringLiteral("qrc:/test/FindBar.qml")), "MdEdit", 1, 0, "FindBar");
}

void TestEditor::hiddenMarkers()
{
    const auto source = QStringLiteral("a **bold** z");
    const auto syntax = MarkdownParser::parse(source);
    const auto hidden = DisplayMapper::editable(source, syntax).constFirst();
    QCOMPARE(hidden.text, QStringLiteral("a bold z"));
    QCOMPARE(DisplayMapper::toSource(hidden, 2, Boundary::Before), 2);
    QCOMPARE(DisplayMapper::toSource(hidden, 2, Boundary::After), 4);
    QCOMPARE(DisplayMapper::toSource(hidden, 6, Boundary::Before), 8);
    QCOMPARE(DisplayMapper::toSource(hidden, 6, Boundary::After), 10);
    QCOMPARE(DisplayMapper::toDisplay(hidden, 3), 2);

    BlockLayoutCache cache;
    cache.setWidth(600);
    cache.setBlocks({ hidden }, false);
    (void)cache.updateViewport(0, 300);
    QCOMPARE(cache.step(1, 1), 4);
    QCOMPARE(cache.step(11, -1), 8);
    const auto previous = cache.characterRange(10, true);
    QVERIFY(previous);
    QCOMPARE(previous->start, 7);
    QCOMPARE(previous->end, 8);

    const auto nested = QStringLiteral("a **bold *italic* suffix** [link](/url)");
    const auto nestedSyntax = MarkdownParser::parse(nested);
    QCOMPARE(DisplayMapper::editable(nested, nestedSyntax).constFirst().text,
        QStringLiteral("a bold italic suffix link"));
}

void TestEditor::clickingFormattedTextKeepsMarkersHidden()
{
    const auto source = QStringLiteral("## A **bold** [link](https://example.com)\n\n"
                                       "- *item*\n\n"
                                       "```cpp\nreturn 1;\n```\n\n"
                                       "| **cell** |\n| --- |");
    QTemporaryDir directory;
    TestSurface editor;
    QVERIFY(editor.openFile(fixture(directory, source.toUtf8())).isEmpty());

    BlockLayoutCache cache;
    cache.setWidth(editor.width());
    cache.setBlocks(DisplayMapper::editable(source, MarkdownParser::parse(source)), false);
    (void)cache.updateViewport(0, editor.height());

    const auto frame = [&editor] {
        QImage image(editor.size().toSize(), QImage::Format_RGB32);
        QPainter painter(&image);
        editor.paint(&painter);
        painter.end();
        return image;
    };
    const auto before = frame();
    for (const auto token : { u"bold", u"link", u"item", u"return", u"cell" }) {
        const auto offset = source.indexOf(token) + 1;
        const auto caret = cache.caretRect(offset);
        QVERIFY(!caret.isEmpty());
        mouse(editor, caret.center(), QEvent::MouseButtonPress);
        mouse(editor, caret.center(), QEvent::MouseButtonRelease);
        QCOMPARE(editor.position(), offset);
        QCOMPARE(frame(), before);
    }

    key(editor, Qt::Key_Backspace);
    QVERIFY(editor.text().contains(QStringLiteral("| **ell** |")));
    editor.undo();
    QCOMPARE(editor.text(), source);
    editor.setSourceMode(true);
    QVERIFY(frame() != before);
}

void TestEditor::markersInContinuedQuote()
{
    const auto quote = QStringLiteral("> *abc\né*");
    const auto syntax = MarkdownParser::parse(quote);
    // Each line of the file keeps its own row in the formatted view.
    QCOMPARE(DisplayMapper::editable(quote, syntax).constFirst().text,
        QStringLiteral("abc") + QChar::LineSeparator + QStringLiteral("é"));
}

void TestEditor::inlineEditing()
{
    QTemporaryDir directory;
    const auto url = fixture(directory, "a **bold** z");
    QVERIFY(url.isValid());
    TestSurface editor;
    QVERIFY(editor.openFile(url).isEmpty());
    key(editor, Qt::Key_Right);
    key(editor, Qt::Key_Right);
    QCOMPARE(editor.position(), 4);
    key(editor, Qt::Key_X, Qt::NoModifier, QStringLiteral("X"));
    QCOMPARE(editor.text(), QStringLiteral("a **Xbold** z"));
    editor.setSourceMode(true);
    QCOMPARE(editor.position(), 5);
    key(editor, Qt::Key_Backspace);
    QCOMPARE(editor.text(), QStringLiteral("a **bold** z"));
    editor.setSourceMode(false);
    key(editor, Qt::Key_Delete);
    QCOMPARE(editor.text(), QStringLiteral("a **old** z"));
}

void TestEditor::escapedText()
{
    const auto source = QStringLiteral("A &amp; B &lt; C \\*");
    const auto syntax = MarkdownParser::parse(source);
    const auto block = DisplayMapper::editable(source, syntax).constFirst();
    QCOMPARE(block.text, QStringLiteral("A & B < C *"));
    QCOMPARE(DisplayMapper::toSource(block, 3, Boundary::Before), 7);
    QCOMPARE(DisplayMapper::toSource(block, 7, Boundary::Before), 14);
    QCOMPARE(DisplayMapper::toSource(block, 11, Boundary::Before), source.size());

    QTemporaryDir directory;
    const auto url = fixture(directory, source.toUtf8());
    QVERIFY(url.isValid());
    TestSurface editor;
    QVERIFY(editor.openFile(url).isEmpty());
    key(editor, Qt::Key_Right);
    key(editor, Qt::Key_Right);
    key(editor, Qt::Key_Delete);
    QCOMPARE(editor.text(), QStringLiteral("A  B &lt; C \\*"));
}

void TestEditor::mouseSelection()
{
    QTemporaryDir directory;
    const auto url = fixture(directory, "alpha beta");
    QVERIFY(url.isValid());
    TestSurface editor;
    QVERIFY(editor.openFile(url).isEmpty());

    const auto source = editor.text();
    BlockLayoutCache cache;
    cache.setWidth(editor.width());
    cache.setBlocks(DisplayMapper::editable(source, MarkdownParser::parse(source)), false);
    (void)cache.updateViewport(0, editor.height());
    const auto first = cache.caretRect(1).center();
    const auto last = cache.caretRect(4).center();
    mouse(editor, first, QEvent::MouseButtonPress);
    mouse(editor, last, QEvent::MouseMove);
    mouse(editor, last, QEvent::MouseButtonRelease);
    QCOMPARE(editor.selection(), QStringLiteral("lph"));

    mouse(editor, first, QEvent::MouseButtonDblClick);
    mouse(editor, first, QEvent::MouseButtonRelease);
    QCOMPARE(editor.selection(), QStringLiteral("alpha"));
    mouse(editor, first, QEvent::MouseButtonPress);
    mouse(editor, first, QEvent::MouseButtonRelease);
    QCOMPARE(editor.selection(), QStringLiteral("alpha beta"));
}

void TestEditor::keyboardClipboard()
{
    QTemporaryDir directory;
    const auto url = fixture(directory, "alpha\n\nbeta");
    QVERIFY(url.isValid());
    TestSurface editor;
    QVERIFY(editor.openFile(url).isEmpty());
    key(editor, Qt::Key_Right, Qt::ShiftModifier);
    QCOMPARE(editor.selection(), QStringLiteral("a"));
    key(editor, Qt::Key_Down);
    QCOMPARE(editor.position(), 6);
    key(editor, Qt::Key_Down);
    QVERIFY(editor.position() >= 7);
    shortcut(editor, QKeySequence::SelectAll);
    QCOMPARE(editor.selection(), QStringLiteral("alpha\n\nbeta"));
    shortcut(editor, QKeySequence::Copy);
    QCOMPARE(QGuiApplication::clipboard()->text(), editor.text());
    shortcut(editor, QKeySequence::Cut);
    QVERIFY(editor.text().isEmpty());
    QGuiApplication::clipboard()->setText(QStringLiteral("**pasted**\r\nline"));
    shortcut(editor, QKeySequence::Paste);
    QCOMPARE(editor.text(), QStringLiteral("**pasted**\nline"));
    shortcut(editor, QKeySequence::Undo);
    QVERIFY(editor.text().isEmpty());
    shortcut(editor, QKeySequence::Undo);
    QCOMPARE(editor.text(), QStringLiteral("alpha\n\nbeta"));
}

void TestEditor::undoTypingBurst()
{
    TestSurface editor;
    key(editor, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
    key(editor, Qt::Key_B, Qt::NoModifier, QStringLiteral("b"));
    key(editor, Qt::Key_C, Qt::NoModifier, QStringLiteral("c"));
    QCOMPARE(editor.text(), QStringLiteral("abc"));
    key(editor, Qt::Key_Left);
    key(editor, Qt::Key_D, Qt::NoModifier, QStringLiteral("d"));
    key(editor, Qt::Key_E, Qt::NoModifier, QStringLiteral("e"));
    QCOMPARE(editor.text(), QStringLiteral("abdec"));
    shortcut(editor, QKeySequence::Undo);
    QCOMPARE(editor.text(), QStringLiteral("abc"));
    shortcut(editor, QKeySequence::Undo);
    QVERIFY(editor.text().isEmpty());
    shortcut(editor, QKeySequence::Redo);
    QCOMPARE(editor.text(), QStringLiteral("abc"));
    shortcut(editor, QKeySequence::Redo);
    QCOMPARE(editor.text(), QStringLiteral("abdec"));

    key(editor, Qt::Key_Return);
    QCOMPARE(editor.text(), QStringLiteral("abde\nc"));
    shortcut(editor, QKeySequence::Undo);
    QCOMPARE(editor.text(), QStringLiteral("abdec"));
}

void TestEditor::pendingInlineStyles()
{
    TestSurface editor;
    editor.applyFormat(Commands::Bold);
    QVERIFY(editor.text().isEmpty());
    QVERIFY(editor.bold());
    editor.applyFormat(Commands::Bold);
    QVERIFY(editor.text().isEmpty());
    QVERIFY(!editor.bold());

    editor.applyFormat(Commands::Bold);
    key(editor, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
    QCOMPARE(editor.text(), QStringLiteral("**a**"));
    key(editor, Qt::Key_B, Qt::NoModifier, QStringLiteral("b"));
    QCOMPARE(editor.text(), QStringLiteral("**ab**"));
    QVERIFY(editor.bold());
    // The space goes after the markers so they never show, and bold carries on.
    key(editor, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
    QCOMPARE(editor.text(), QStringLiteral("**ab** "));
    QVERIFY(editor.bold());
    key(editor, Qt::Key_C, Qt::NoModifier, QStringLiteral("c"));
    QCOMPARE(editor.text(), QStringLiteral("**ab c**"));
    QCOMPARE(editor.position(), 6);
    QVERIFY(editor.bold());
    key(editor, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
    key(editor, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
    key(editor, Qt::Key_D, Qt::NoModifier, QStringLiteral("d"));
    QCOMPARE(editor.text(), QStringLiteral("**ab c  d**"));
    // Turning bold off after the space ends the run there.
    key(editor, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
    editor.applyFormat(Commands::Bold);
    QVERIFY(!editor.bold());
    key(editor, Qt::Key_E, Qt::NoModifier, QStringLiteral("e"));
    QCOMPARE(editor.text(), QStringLiteral("**ab c  d** e"));

    // Moving the caret drops a pending style.
    editor.newFile();
    key(editor, Qt::Key_T, Qt::NoModifier, QStringLiteral("text "));
    editor.applyFormat(Commands::Italic);
    editor.applyFormat(Commands::InlineCode);
    QVERIFY(editor.italic() && editor.inlineCode());
    key(editor, Qt::Key_Left);
    QVERIFY(!editor.italic() && !editor.inlineCode());
    shortcut(editor, QKeySequence::MoveToEndOfDocument);
    editor.applyFormat(Commands::Italic);
    editor.applyFormat(Commands::InlineCode);
    key(editor, Qt::Key_X, Qt::NoModifier, QStringLiteral("x"));
    QCOMPARE(editor.text(), QStringLiteral("text *`x`*"));
    QVERIFY(editor.italic() && editor.inlineCode());

    // Nothing is pending inside a code block.
    editor.newFile();
    key(editor, Qt::Key_C, Qt::NoModifier, QStringLiteral("```\ncode\n```"));
    key(editor, Qt::Key_Up);
    editor.applyFormat(Commands::Bold);
    QVERIFY(!editor.bold());
    key(editor, Qt::Key_X, Qt::NoModifier, QStringLiteral("x"));
    QVERIFY(!editor.text().contains(QStringLiteral("**")));

    // Inside existing formatting the command still removes it.
    editor.newFile();
    key(editor, Qt::Key_A, Qt::NoModifier, QStringLiteral("**word**"));
    key(editor, Qt::Key_Left);
    key(editor, Qt::Key_Left);
    QVERIFY(editor.bold());
    editor.applyFormat(Commands::Bold);
    QCOMPARE(editor.text(), QStringLiteral("word"));
}

void TestEditor::trailingSpaceMovesCaret()
{
    for (const auto& start : { QStringLiteral("- item"), QStringLiteral("plain") }) {
        TestSurface editor;
        key(editor, Qt::Key_A, Qt::NoModifier, start);
        const auto before = editor.inputMethodQuery(Qt::ImCursorRectangle).toRectF().left();
        key(editor, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
        const auto after = editor.inputMethodQuery(Qt::ImCursorRectangle).toRectF().left();
        QVERIFY2(after > before, qPrintable(start));
    }

    // The same at the end of a line inside a paragraph that continues on the next line.
    TestSurface editor;
    key(editor, Qt::Key_A, Qt::NoModifier, QStringLiteral("abc\ndef"));
    shortcut(editor, QKeySequence::MoveToStartOfDocument);
    for (int i = 0; i < 3; ++i) {
        key(editor, Qt::Key_Right);
    }
    QCOMPARE(editor.position(), 3);
    const auto before = editor.inputMethodQuery(Qt::ImCursorRectangle).toRectF().left();
    key(editor, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "));
    QCOMPARE(editor.text(), QStringLiteral("abc \ndef"));
    const auto after = editor.inputMethodQuery(Qt::ImCursorRectangle).toRectF().left();
    QVERIFY(after > before);
    key(editor, Qt::Key_X, Qt::NoModifier, QStringLiteral("x"));
    QCOMPARE(editor.text(), QStringLiteral("abc x\ndef"));
}

void TestEditor::enterInsertsLine()
{
    TestSurface editor;
    const auto caret
        = [&editor] { return editor.inputMethodQuery(Qt::ImCursorRectangle).toRectF(); };
    key(editor, Qt::Key_P, Qt::NoModifier, QStringLiteral("para"));
    const auto first = caret();
    key(editor, Qt::Key_Return);
    QCOMPARE(editor.text(), QStringLiteral("para\n"));
    const auto second = caret();
    // One Enter moves down one line.
    QVERIFY(second.top() > first.top());
    QVERIFY2(second.top() - first.top() < 2 * first.height(),
        qPrintable(QStringLiteral("moved %1 for a line of %2")
                .arg(second.top() - first.top())
                .arg(first.height())));
    key(editor, Qt::Key_X, Qt::NoModifier, QStringLiteral("x"));
    QCOMPARE(editor.text(), QStringLiteral("para\nx"));
    // The typed text stays on its own line instead of joining the line above.
    QCOMPARE(caret().top(), second.top());
    QVERIFY(caret().left() < first.left());

    // Two Enters leave an empty line, which Markdown reads as a new paragraph.
    key(editor, Qt::Key_Return);
    key(editor, Qt::Key_Return);
    key(editor, Qt::Key_Y, Qt::NoModifier, QStringLiteral("y"));
    QCOMPARE(editor.text(), QStringLiteral("para\nx\n\ny"));
    QVERIFY(caret().top() > second.top() + first.height());
    key(editor, Qt::Key_Backspace);
    key(editor, Qt::Key_Backspace);
    QCOMPARE(editor.text(), QStringLiteral("para\nx\n"));
    key(editor, Qt::Key_Backspace);
    QCOMPARE(editor.text(), QStringLiteral("para\nx"));

    editor.newFile();
    key(editor, Qt::Key_A, Qt::NoModifier, QStringLiteral("abcd"));
    key(editor, Qt::Key_Left);
    key(editor, Qt::Key_Left);
    key(editor, Qt::Key_Return);
    QCOMPARE(editor.text(), QStringLiteral("ab\ncd"));
    key(editor, Qt::Key_Backspace);
    QCOMPARE(editor.text(), QStringLiteral("abcd"));
    QCOMPARE(editor.position(), 2);

    // Enter inside inline code moves to a new line and the text stays code.
    editor.newFile();
    key(editor, Qt::Key_C, Qt::NoModifier, QStringLiteral("`abcd`"));
    shortcut(editor, QKeySequence::MoveToStartOfDocument);
    key(editor, Qt::Key_Right);
    key(editor, Qt::Key_Right);
    const auto codeLine = caret();
    key(editor, Qt::Key_Return);
    QCOMPARE(editor.text(), QStringLiteral("`ab\ncd`"));
    const auto nextCodeLine = caret();
    QVERIFY(nextCodeLine.top() > codeLine.top());
    QVERIFY(nextCodeLine.left() < codeLine.left());
    key(editor, Qt::Key_X, Qt::NoModifier, QStringLiteral("x"));
    QCOMPARE(editor.text(), QStringLiteral("`ab\nxcd`"));
    QCOMPARE(caret().top(), nextCodeLine.top());
    QVERIFY(editor.inlineCode());

    // Ending a list with Enter on an empty item makes the next text a normal paragraph.
    editor.newFile();
    key(editor, Qt::Key_L, Qt::NoModifier, QStringLiteral("- item"));
    key(editor, Qt::Key_Return);
    key(editor, Qt::Key_Return);
    key(editor, Qt::Key_X, Qt::NoModifier, QStringLiteral("x"));
    QCOMPARE(editor.text(), QStringLiteral("- item\n\nx"));
    QCOMPARE(editor.listType(), Commands::NoList);

    editor.newFile();
    key(editor, Qt::Key_Q, Qt::NoModifier, QStringLiteral("> quote"));
    key(editor, Qt::Key_Return);
    QCOMPARE(editor.text(), QStringLiteral("> quote\n"));

    editor.newFile();
    editor.setSourceMode(true);
    key(editor, Qt::Key_S, Qt::NoModifier, QStringLiteral("source"));
    key(editor, Qt::Key_Return);
    QCOMPARE(editor.text(), QStringLiteral("source\n"));
    editor.setSourceMode(false);
}

void TestEditor::codeBlockEdges()
{
    struct Case {
        const char* name;
        QString source;
        int position;
        QList<Qt::Key> keys;
        QString expected;
        int caret;
    };
    const auto x = Qt::Key_X;
    const QList<Case> cases {
        { "backspace at code start removes the fences", QStringLiteral("para\n```\ncode\n```"), 9,
            { Qt::Key_Backspace }, QStringLiteral("para\ncode"), 5 },
        { "backspace in empty code removes the block", QStringLiteral("para\n```\n\n```"), 9,
            { Qt::Key_Backspace }, QStringLiteral("para\n"), 5 },
        { "backspace after code moves into it", QStringLiteral("```\ncode\n```\nafter"), 13,
            { Qt::Key_Backspace }, QStringLiteral("```\ncode\n```\nafter"), 8 },
        { "backspace on empty line after code removes it", QStringLiteral("```\ncode\n```\n"), 13,
            { Qt::Key_Backspace }, QStringLiteral("```\ncode\n```"), 8 },
        { "delete before code keeps the fence", QStringLiteral("para\n```\ncode\n```"), 4,
            { Qt::Key_Delete }, QStringLiteral("para\n```\ncode\n```"), 4 },
        { "delete at code end keeps the fence", QStringLiteral("```\ncode\n```\nafter"), 8,
            { Qt::Key_Delete }, QStringLiteral("```\ncode\n```\nafter"), 8 },
        { "enter twice leaves the block", QStringLiteral("```\ncode\n```"), 8,
            { Qt::Key_Return, Qt::Key_Return, x }, QStringLiteral("```\ncode\n```\nx"), 14 },
        { "enter twice closes an unclosed block", QStringLiteral("```\ncode"), 8,
            { Qt::Key_Return, Qt::Key_Return, x }, QStringLiteral("```\ncode\n```\nx"), 14 },
        { "down at the end leaves the block", QStringLiteral("```\ncode\n```"), 8,
            { Qt::Key_Down, x }, QStringLiteral("```\ncode\n```\nx"), 14 },
        { "right at the end stays in the code", QStringLiteral("```\ncode\n```"), 8,
            { Qt::Key_Right, x }, QStringLiteral("```\ncodex\n```"), 9 },
        { "right before code skips the fence", QStringLiteral("para\n```\ncode\n```"), 4,
            { Qt::Key_Right, x }, QStringLiteral("para\n```\nxcode\n```"), 10 },
    };
    for (const auto& test : cases) {
        TestSurface editor;
        key(editor, Qt::Key_A, Qt::NoModifier, test.source);
        shortcut(editor, QKeySequence::MoveToStartOfDocument);
        while (editor.position() < test.position) {
            const auto before = editor.position();
            key(editor, Qt::Key_Right);
            QVERIFY2(editor.position() != before, test.name);
        }
        QVERIFY2(editor.position() == test.position, test.name);
        for (const auto pressed : test.keys) {
            if (pressed == x) {
                key(editor, x, Qt::NoModifier, QStringLiteral("x"));
            } else {
                key(editor, pressed);
            }
        }
        QVERIFY2(editor.text() == test.expected,
            qPrintable(QStringLiteral("%1: %2").arg(QLatin1StringView(test.name), editor.text())));
        QVERIFY2(editor.position() == test.caret,
            qPrintable(QStringLiteral("%1: caret %2")
                    .arg(QLatin1StringView(test.name))
                    .arg(editor.position())));
    }
}

void TestEditor::inlineRunEdges()
{
    const auto type = [](TestSurface& editor, const QString& text) {
        key(editor, Qt::Key_A, Qt::NoModifier, text);
    };
    // Deleting all the text of a run removes its markers and turns the style off.
    for (const auto& [command, marker] : QList<QPair<int, QString>> {
             { Commands::InlineCode, QStringLiteral("`") },
             { Commands::Bold, QStringLiteral("**") },
         }) {
        TestSurface editor;
        editor.applyFormat(command);
        type(editor, QStringLiteral("abc"));
        QCOMPARE(editor.text(), marker + QStringLiteral("abc") + marker);
        for (int i = 0; i < 3; ++i) {
            key(editor, Qt::Key_Backspace);
        }
        QCOMPARE(editor.text(), QString());
        QVERIFY(!editor.bold() && !editor.inlineCode());
        type(editor, QStringLiteral("x"));
        QCOMPARE(editor.text(), QStringLiteral("x"));
    }

    // Inline code: Enter continues the code on a new line, a second Enter leaves it.
    {
        TestSurface editor;
        editor.applyFormat(Commands::InlineCode);
        type(editor, QStringLiteral("abc"));
        key(editor, Qt::Key_Return);
        QCOMPARE(editor.text(), QStringLiteral("`abc`\n"));
        QVERIFY(editor.inlineCode());
        type(editor, QStringLiteral("d"));
        QCOMPARE(editor.text(), QStringLiteral("`abc`\n`d`"));
        key(editor, Qt::Key_Return);
        key(editor, Qt::Key_Return);
        QCOMPARE(editor.text(), QStringLiteral("`abc`\n`d`\n"));
        QVERIFY(!editor.inlineCode());
        type(editor, QStringLiteral("e"));
        QCOMPARE(editor.text(), QStringLiteral("`abc`\n`d`\ne"));
    }

    // Bold: Enter at the end puts the break after the markers so they never show.
    {
        TestSurface editor;
        editor.applyFormat(Commands::Bold);
        type(editor, QStringLiteral("ab"));
        key(editor, Qt::Key_Return);
        QCOMPARE(editor.text(), QStringLiteral("**ab**\n"));
        QVERIFY(!editor.bold());
        key(editor, Qt::Key_Return);
        type(editor, QStringLiteral("x"));
        QCOMPARE(editor.text(), QStringLiteral("**ab**\n\nx"));
    }

    // Right at the end of a line, or the command again, steps out of the run.
    for (const bool useCommand : { false, true }) {
        TestSurface editor;
        editor.applyFormat(Commands::InlineCode);
        type(editor, QStringLiteral("abc"));
        if (useCommand) {
            editor.applyFormat(Commands::InlineCode);
        } else {
            key(editor, Qt::Key_Right);
        }
        QVERIFY(!editor.inlineCode());
        type(editor, QStringLiteral("x"));
        QCOMPARE(editor.text(), QStringLiteral("`abc`x"));
    }
}

void TestEditor::backticksInCode()
{
    struct Case {
        const char* name;
        QString source;
        int position;
        QStringList typed;
        QString expected;
    };
    const QList<Case> cases {
        { "inline middle", QStringLiteral("`abc`"), 2, { QStringLiteral("`") },
            QStringLiteral("``a`bc``") },
        { "inline run of two", QStringLiteral("`abc`"), 2,
            { QStringLiteral("`"), QStringLiteral("`") }, QStringLiteral("```a``bc```") },
        { "inline already wide", QStringLiteral("``a`b``"), 3, { QStringLiteral("x") },
            QStringLiteral("``ax`b``") },
        { "block single backtick", QStringLiteral("```\ncode\n```"), 6, { QStringLiteral("`") },
            QStringLiteral("```\nco`de\n```") },
        { "block line of fence", QStringLiteral("```\ncode\n\n```"), 9,
            { QStringLiteral("`"), QStringLiteral("`"), QStringLiteral("`") },
            QStringLiteral("````\ncode\n```\n````") },
    };
    for (const auto& test : cases) {
        TestSurface editor;
        key(editor, Qt::Key_A, Qt::NoModifier, test.source);
        shortcut(editor, QKeySequence::MoveToStartOfDocument);
        while (editor.position() < test.position) {
            const auto before = editor.position();
            key(editor, Qt::Key_Right);
            QVERIFY2(editor.position() != before, test.name);
        }
        for (const auto& typed : test.typed) {
            key(editor, Qt::Key_A, Qt::NoModifier, typed);
        }
        QVERIFY2(editor.text() == test.expected,
            qPrintable(QStringLiteral("%1: %2").arg(QLatin1StringView(test.name), editor.text())));
        // The text stays code, and the caret stays right after what was typed.
        const auto syntax = MarkdownParser::parse(editor.text());
        const auto blocks = DisplayMapper::editable(editor.text(), syntax);
        if (test.expected.startsWith(QStringLiteral("``")) && !test.expected.contains(u'\n')) {
            QVERIFY2(editor.inlineCode(), test.name);
            QCOMPARE(blocks.size(), 1);
            QVERIFY2(!blocks.constFirst().text.startsWith(u'`') || test.expected.contains(u' '),
                test.name);
        } else {
            QVERIFY2(editor.codeBlock(), test.name);
        }
        key(editor, Qt::Key_X, Qt::NoModifier, QStringLiteral("x"));
        const auto caret = editor.position();
        QCOMPARE(editor.text()[caret - 1], u'x');
        QCOMPARE(editor.text()[caret - 2], test.typed.constLast().back());
    }
}

void TestEditor::typedBackticks()
{
    const auto type = [](TestSurface& editor, const QString& text) {
        for (const auto ch : text) {
            key(editor, Qt::Key_A, Qt::NoModifier, QString(ch));
        }
    };
    // Three backticks on an empty line make a code block with the caret inside.
    {
        TestSurface editor;
        // One and two backticks put the caret inside empty inline code; no marker shows.
        type(editor, QStringLiteral("`"));
        QCOMPARE(editor.text(), QString());
        QVERIFY(editor.inlineCode());
        type(editor, QStringLiteral("`"));
        QCOMPARE(editor.text(), QString());
        QVERIFY(editor.inlineCode());
        type(editor, QStringLiteral("`"));
        QCOMPARE(editor.text(), QStringLiteral("```\n\n```"));
        QCOMPARE(editor.position(), 4);
        QVERIFY(editor.codeBlock());
        type(editor, QStringLiteral("x"));
        QCOMPARE(editor.text(), QStringLiteral("```\nx\n```"));
        editor.undo();
        QCOMPARE(editor.text(), QString());
    }
    // Text after one or two backticks is inline code.
    for (const auto& ticks : { QStringLiteral("`"), QStringLiteral("``") }) {
        TestSurface editor;
        type(editor, ticks + QStringLiteral("abc"));
        QCOMPARE(editor.text(), QStringLiteral("`abc`"));
        QVERIFY(editor.inlineCode());
    }
    // Backspace right after typing backticks turns code off again.
    {
        TestSurface editor;
        type(editor, QStringLiteral("hi ``"));
        key(editor, Qt::Key_Backspace);
        QCOMPARE(editor.text(), QStringLiteral("hi "));
        QVERIFY(!editor.inlineCode());
        key(editor, Qt::Key_Backspace);
        QCOMPARE(editor.text(), QStringLiteral("hi"));
    }
    // Below a paragraph too, and the block keeps the text after it.
    {
        TestSurface editor;
        key(editor, Qt::Key_A, Qt::NoModifier, QStringLiteral("para\n\nafter"));
        key(editor, Qt::Key_Up);
        type(editor, QStringLiteral("```"));
        QCOMPARE(editor.text(), QStringLiteral("para\n```\n\n```\nafter"));
        QVERIFY(editor.codeBlock());
    }
    // Elsewhere a backtick starts inline code and the next one ends it.
    {
        TestSurface editor;
        type(editor, QStringLiteral("hello `"));
        QCOMPARE(editor.text(), QStringLiteral("hello "));
        QVERIFY(editor.inlineCode());
        type(editor, QStringLiteral("abc"));
        QCOMPARE(editor.text(), QStringLiteral("hello `abc`"));
        type(editor, QStringLiteral("`"));
        QVERIFY(!editor.inlineCode());
        type(editor, QStringLiteral(" d"));
        QCOMPARE(editor.text(), QStringLiteral("hello `abc` d"));
    }
    // Three backticks in the middle of a line stay inline code.
    {
        TestSurface editor;
        type(editor, QStringLiteral("a ```b"));
        QCOMPARE(editor.text(), QStringLiteral("a `b`"));
        QVERIFY(editor.inlineCode());
    }
    // Typed out from the start of a line, it ends up as inline code too.
    {
        TestSurface editor;
        type(editor, QStringLiteral("`abc`"));
        QCOMPARE(editor.text(), QStringLiteral("`abc`"));
        type(editor, QStringLiteral(" d"));
        QCOMPARE(editor.text(), QStringLiteral("`abc` d"));
    }
    // An escaped backtick stays text.
    {
        TestSurface editor;
        type(editor, QStringLiteral("a \\`"));
        QCOMPARE(editor.text(), QStringLiteral("a \\`"));
        QVERIFY(!editor.inlineCode());
    }
}

void TestEditor::inputMethod()
{
    TestSurface editor;
    key(editor, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
    key(editor, Qt::Key_B, Qt::NoModifier, QStringLiteral("b"));
    const auto preedit = QStringLiteral("かな");
    QInputMethodEvent composing(preedit, { { QInputMethodEvent::Cursor, 1, 1, { } } });
    editor.inputMethodEvent(&composing);
    QCOMPARE(editor.text(), QStringLiteral("ab"));
    QCOMPARE(editor.position(), 2);
    QVERIFY(!editor.inputMethodQuery(Qt::ImCursorRectangle).toRectF().isEmpty());

    QInputMethodEvent commit;
    commit.setCommitString(QStringLiteral("仮名"), -1, 1);
    editor.inputMethodEvent(&commit);
    QCOMPARE(editor.text(), QStringLiteral("a仮名"));
    QCOMPARE(editor.position(), 3);
    shortcut(editor, QKeySequence::Undo);
    QCOMPARE(editor.text(), QStringLiteral("ab"));

    shortcut(editor, QKeySequence::SelectAll);
    QInputMethodEvent replace;
    replace.setCommitString(QStringLiteral("🙂"));
    editor.inputMethodEvent(&replace);
    QCOMPARE(editor.text(), QStringLiteral("🙂"));
    key(editor, Qt::Key_Backspace);
    QVERIFY(editor.text().isEmpty());
}

void TestEditor::windowInputRouting()
{
    QQuickWindow window;
    window.resize(600, 300);
    TestSurface editor;
    editor.setParentItem(window.contentItem());
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    editor.forceActiveFocus();
    QCOMPARE(window.activeFocusItem(), &editor);
    QKeyEvent input(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
    QCoreApplication::sendEvent(&window, &input);
    QCOMPARE(editor.text(), QStringLiteral("a"));
}

void TestEditor::formattingAndListKeys()
{
    QTemporaryDir directory;
    const auto url = fixture(directory, "- one\n- two");
    QVERIFY(url.isValid());
    TestSurface editor;
    QVERIFY(editor.openFile(url).isEmpty());
    shortcut(editor, QKeySequence::MoveToEndOfDocument);
    QCOMPARE(editor.listType(), Commands::BulletList);
    key(editor, Qt::Key_Tab);
    QCOMPARE(editor.text(), QStringLiteral("- one\n  - two"));
    key(editor, Qt::Key_Backtab, Qt::ShiftModifier);
    QCOMPARE(editor.text(), QStringLiteral("- one\n- two"));
    key(editor, Qt::Key_Return);
    QCOMPARE(editor.text(), QStringLiteral("- one\n- two\n- "));
    key(editor, Qt::Key_Return);
    QCOMPARE(editor.text(), QStringLiteral("- one\n- two\n\n"));
    QCOMPARE(editor.listType(), Commands::NoList);
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("- one\n- two\n- "));

    shortcut(editor, QKeySequence::SelectAll);
    editor.applyFormat(Commands::Tasks);
    QCOMPARE(editor.text(), QStringLiteral("- [ ] one\n- [ ] two\n- [ ] "));
    QVERIFY(editor.canUndo());
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("- one\n- two\n- "));
    QVERIFY(editor.canRedo());
    editor.redo();
    QCOMPARE(editor.text(), QStringLiteral("- [ ] one\n- [ ] two\n- [ ] "));
}

void TestEditor::toolbarShortcuts()
{
    QQmlApplicationEngine engine;
    engine.loadData(R"qml(
        import QtQuick
        import QtQuick.Controls
        import MdEdit
        ApplicationWindow {
            width: 900
            height: 600
            visible: true
            header: FormattingToolbar { objectName: "formatting"; surface: editor }
            MarkdownEditor { id: editor; anchors.fill: parent; focus: true }
        }
    )qml");
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst());
    QVERIFY(window);
    auto* editor = window->findChild<MarkdownEditor*>();
    QVERIFY(editor);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    editor->forceActiveFocus();
    QKeyEvent input(QEvent::KeyPress, Qt::Key_W, Qt::NoModifier, QStringLiteral("word"));
    QCoreApplication::sendEvent(window, &input);
    const auto press = [window](QKeySequence::StandardKey shortcut) {
        const auto key = QKeySequence(shortcut)[0];
        QTest::keyClick(window, key.key(), key.keyboardModifiers());
    };
    press(QKeySequence::SelectAll);
    press(QKeySequence::Bold);
    QTRY_COMPARE(
        editor->inputMethodQuery(Qt::ImSurroundingText).toString(), QStringLiteral("**word**"));
    QVERIFY(editor->bold());
    press(QKeySequence::Bold);
    QCOMPARE(editor->inputMethodQuery(Qt::ImSurroundingText).toString(), QStringLiteral("word"));

    QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier | Qt::AltModifier);
    QTRY_COMPARE(editor->headingLevel(), 2);
    QCOMPARE(editor->inputMethodQuery(Qt::ImSurroundingText).toString(), QStringLiteral("## word"));
    QTest::keyClick(window, Qt::Key_8, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_COMPARE(editor->listType(), Commands::BulletList);
    QCOMPARE(
        editor->inputMethodQuery(Qt::ImSurroundingText).toString(), QStringLiteral("- ## word"));

    const auto* toolbar = window->findChild<QQuickItem*>(QStringLiteral("formatting"));
    QVERIFY(toolbar);
    const auto fullHeight = toolbar->height();
    window->setWidth(360);
    QTRY_VERIFY(toolbar->height() > fullHeight);
}

void TestEditor::fileLifecycle()
{
    QTemporaryDir directory;
    const QByteArray original("\xef\xbb\xbf# Heading\r\nline");
    const auto url = fixture(directory, original);
    QVERIFY(url.isValid());
    QFile output(directory.filePath(QStringLiteral("copy.md")));
    const auto destination = QUrl::fromLocalFile(output.fileName());
    TestSurface editor;
    QVERIFY(editor.openFile(url).isEmpty());
    QVERIFY(editor.saveFileAs(destination).isEmpty());
    QCOMPARE(editor.fileUrl(), destination);
    QCOMPARE(editor.fileName(), QStringLiteral("copy.md"));
    QVERIFY(output.open(QIODevice::ReadOnly));
    QCOMPARE(output.readAll(), original);
    output.close();

    shortcut(editor, QKeySequence::MoveToEndOfDocument);
    key(editor, Qt::Key_X, Qt::NoModifier, QStringLiteral("X"));
    QVERIFY(editor.hasChanges());
    QVERIFY(!editor.saveFileAs(QUrl::fromLocalFile(directory.path())).isEmpty());
    QVERIFY(editor.hasChanges());
    QCOMPARE(editor.fileUrl(), destination);
    QVERIFY(editor.saveFile().isEmpty());
    QVERIFY(!editor.hasChanges());
    QVERIFY(output.open(QIODevice::ReadOnly));
    QCOMPARE(output.readAll(), original + 'X');
    output.close();

    QFile source(url.toLocalFile());
    QVERIFY(source.open(QIODevice::ReadOnly));
    QCOMPARE(source.readAll(), original);

    editor.undo();
    QVERIFY(editor.hasChanges());
    editor.redo();
    QVERIFY(!editor.hasChanges());
    QVERIFY(!editor.changedOnDisk());
    editor.newFile();
    QVERIFY(editor.fileUrl().isEmpty());
    QVERIFY(editor.text().isEmpty());
    QVERIFY(!editor.canUndo());
    QVERIFY(!editor.hasChanges());
    key(editor, Qt::Key_A, Qt::NoModifier, QStringLiteral("new document"));
    QVERIFY(editor.saveFileAs(destination).isEmpty());
    QVERIFY(!editor.hasChanges());
    QVERIFY(output.open(QIODevice::ReadOnly));
    QCOMPARE(output.readAll(), QByteArray("new document"));
}

void TestEditor::externalChanges()
{
    QTemporaryDir directory;
    const auto url = fixture(directory, "original");
    QVERIFY(url.isValid());
    TestSurface editor;
    QVERIFY(editor.openFile(url).isEmpty());
    key(editor, Qt::Key_X, Qt::NoModifier, QStringLiteral("my edit "));

    QSaveFile external(url.toLocalFile());
    QVERIFY(external.open(QIODevice::WriteOnly));
    QCOMPARE(external.write("external version"), 16);
    QVERIFY(external.commit());
    QTRY_VERIFY(editor.changedOnDisk());
    QVERIFY(!editor.saveFile().isEmpty());
    QVERIFY(editor.hasChanges());
    QCOMPARE(editor.text(), QStringLiteral("my edit original"));

    QVERIFY(editor.openFile(url).isEmpty());
    QCOMPARE(editor.text(), QStringLiteral("external version"));
    QVERIFY(!editor.changedOnDisk());
    QVERIFY(QFile::remove(url.toLocalFile()));
    QTRY_VERIFY(editor.changedOnDisk());
    QCOMPARE(fixture(directory, "external version"), url);
    QTRY_VERIFY(!editor.changedOnDisk());
    QCOMPARE(fixture(directory, "another version"), url);
    QVERIFY(!editor.saveFile().isEmpty());
    QVERIFY(editor.changedOnDisk());
    const auto destination = QUrl::fromLocalFile(directory.filePath(QStringLiteral("mine.md")));
    QVERIFY(editor.saveFileAs(destination).isEmpty());
    QVERIFY(!editor.changedOnDisk());
    QCOMPARE(editor.fileUrl(), destination);
}

void TestEditor::findAndReplace()
{
    QTemporaryDir directory;
    const auto source = QStringLiteral("**Élan** élan fox\nFOX");
    TestSurface editor;
    QVERIFY(editor.openFile(fixture(directory, source.toUtf8())).isEmpty());
    QVERIFY(!editor.findText(QString(), false, false));
    QVERIFY(!editor.findText(QStringLiteral("missing"), false, false));
    QVERIFY(editor.findText(QStringLiteral("élan"), false, true));
    QCOMPARE(editor.selection(), QStringLiteral("élan"));
    QVERIFY(editor.findText(QStringLiteral("élan"), false, true));
    QCOMPARE(editor.selection(), QStringLiteral("Élan"));
    QVERIFY(editor.findText(QStringLiteral("élan"), true, false));
    QCOMPARE(editor.selection(), QStringLiteral("élan"));
    QVERIFY(editor.findText(QStringLiteral("élan"), true, false));
    QCOMPARE(editor.selection(), QStringLiteral("élan"));
    QVERIFY(editor.replaceText(QStringLiteral("élan"), QStringLiteral("deer"), true));
    QCOMPARE(editor.text(), QStringLiteral("**Élan** deer fox\nFOX"));
    QCOMPARE(editor.replaceAll(QStringLiteral("fox"), QStringLiteral("owl\r\n"), false), 2);
    QCOMPARE(editor.text(), QStringLiteral("**Élan** deer owl\n\nowl\n"));
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("**Élan** deer fox\nFOX"));
    editor.undo();
    QCOMPARE(editor.text(), source);
}

void TestEditor::richClipboard()
{
    TestSurface editor;
    auto* mime = new QMimeData;
    mime->setText(QStringLiteral("plain version"));
    mime->setHtml(QStringLiteral("<p><strong>bold</strong> and <em>italics</em></p>"));
    QGuiApplication::clipboard()->setMimeData(mime);
    shortcut(editor, QKeySequence::Paste);
    QCOMPARE(editor.text(), QStringLiteral("**bold** and *italics*"));
    editor.undo();
    QVERIFY(editor.text().isEmpty());

    editor.setSourceMode(true);
    shortcut(editor, QKeySequence::Paste);
    QCOMPARE(editor.text(), QStringLiteral("plain version"));
    editor.undo();
    editor.setSourceMode(false);
    editor.paste(true);
    QCOMPARE(editor.text(), QStringLiteral("plain version"));
    editor.undo();

    key(editor, Qt::Key_A, Qt::NoModifier, QStringLiteral("# Heading\n\n**bold**"));
    shortcut(editor, QKeySequence::SelectAll);
    editor.copyAsHtml();
    const auto* copied = QGuiApplication::clipboard()->mimeData();
    QVERIFY(copied->hasHtml());
    QCOMPARE(copied->text(), editor.text());
    QVERIFY(copied->html().contains(QStringLiteral("<h1>Heading</h1>")));
    QVERIFY(copied->html().contains(QStringLiteral("<strong>bold</strong>")));
}

void TestEditor::pdfExport()
{
    QTemporaryDir directory;
    QImage image(100, 50, QImage::Format_RGB32);
    image.fill(Qt::cyan);
    QVERIFY(image.save(directory.filePath(QStringLiteral("figure.png"))));
    const QByteArray source = "# Print sample\n\n- [x] Complete\n\n![Figure](figure.png)\n\n"
        + QByteArray(
            "This paragraph is long enough to show pagination across the printed output.\n\n")
              .repeated(80);
    TestSurface editor;
    const auto url = fixture(directory, source);
    QVERIFY(url.isValid());
    QVERIFY(editor.openFile(url).isEmpty());
    QVERIFY(!editor.exportPdf(url).isEmpty());
    QFile pdf(directory.filePath(QStringLiteral("document.pdf")));
    const auto error = editor.exportPdf(QUrl::fromLocalFile(pdf.fileName()));
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(pdf.open(QIODevice::ReadOnly));
    const auto bytes = pdf.readAll();
    QVERIFY(bytes.startsWith("%PDF-"));
    QVERIFY(bytes.contains("/Subtype /Image"));
    QVERIFY(bytes.count("/Type /Page") > 2);
    QVERIFY(bytes.contains("%%EOF"));
    QCOMPARE(editor.text(), QString::fromUtf8(source));
    QVERIFY(!editor.hasChanges());
}

void TestEditor::accessibility()
{
    QQuickWindow window;
    window.resize(600, 300);
    TestSurface editor;
    editor.setParentItem(window.contentItem());
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    editor.forceActiveFocus();
    const auto source = QStringLiteral("# First\n\nSecond 😀");
    key(editor, Qt::Key_A, Qt::NoModifier, source);
    auto* interface = QAccessible::queryAccessibleInterface(&editor);
    QVERIFY(interface);
    QCOMPARE(interface->role(), QAccessible::EditableText);
    QVERIFY(interface->state().focused);
    QVERIFY(interface->state().multiLine);
    auto* text = interface->textInterface();
    QVERIFY(text);
    QCOMPARE(text->text(0, -1), source);
    QCOMPARE(text->characterCount(), source.size());
    text->setSelection(0, 2, 7);
    QCOMPARE(editor.selection(), QStringLiteral("First"));
    int start = -1;
    int end = -1;
    text->selection(0, &start, &end);
    QCOMPARE(start, 2);
    QCOMPARE(end, 7);
    const auto character = text->characterRect(3);
    QVERIFY(!character.isEmpty());
    QVERIFY(qAbs(text->offsetAtPoint(character.center()) - 3) <= 1);
    text->removeSelection(0);
    QCOMPARE(text->selectionCount(), 0);
    auto* edit = interface->editableTextInterface();
    QVERIFY(edit);
    edit->replaceText(2, 7, QStringLiteral("Updated"));
    QCOMPARE(editor.text(), QStringLiteral("# Updated\n\nSecond 😀"));
    editor.undo();
    QCOMPARE(editor.text(), source);
}

void TestEditor::appFilesAndSettings()
{
    QTemporaryDir directory;
    const auto url = fixture(directory, "saved");
    QVERIFY(url.isValid());
    const auto main = QUrl(QStringLiteral("qrc:/test/Main.qml"));
    {
        QQmlApplicationEngine engine;
        engine.load(main);
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto* editor = window->findChild<MarkdownEditor*>();
        auto* preferences = window->findChild<QObject*>(QStringLiteral("preferences"));
        auto* prompt = window->findChild<QObject*>(QStringLiteral("unsavedChanges"));
        auto* darkMode = window->findChild<QQuickItem*>(QStringLiteral("darkModeButton"));
        QVERIFY(editor && preferences && prompt && darkMode);
        QVERIFY(editor->openFile(url).isEmpty());
        window->resize(360, 400);
        QVERIFY(preferences->setProperty("theme", 1));
        QTRY_VERIFY(darkMode->width() > 0
            && darkMode->mapToScene(darkMode->boundingRect().bottomRight()).x() < window->width());
        const auto clickDarkMode = [window, darkMode] {
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                darkMode->mapToScene(darkMode->boundingRect().center()).toPoint());
        };
        QVERIFY(!darkMode->property("checked").toBool());
        clickDarkMode();
        QTRY_COMPARE(preferences->property("theme").toInt(), 2);
        QVERIFY(darkMode->property("checked").toBool());
        clickDarkMode();
        QTRY_COMPARE(preferences->property("theme").toInt(), 1);
        QTRY_COMPARE(editor->editorColors().value(QStringLiteral("base")).value<QColor>(),
            QColor(Qt::white));
        clickDarkMode();
        QTRY_COMPARE(preferences->property("theme").toInt(), 2);
        QVERIFY(preferences->setProperty("pageWidth", 960));
        QVERIFY(preferences->setProperty("sourceMode", true));
        QVERIFY(QMetaObject::invokeMethod(preferences, "sync"));
        QTRY_COMPARE(editor->editorColors().value(QStringLiteral("base")).value<QColor>(),
            QColor(QStringLiteral("#21252b")));
        QCOMPARE(editor->maximumPageWidth(), 960);
        QVERIFY(editor->sourceMode());

        editor->forceActiveFocus();
        const QKeySequence find(QKeySequence::Find);
        QTest::keyClick(window, find[0].key(), find[0].keyboardModifiers());
        QTRY_VERIFY(window->activeFocusItem() != editor);
        auto* field = window->activeFocusItem();
        QVERIFY(field);
        QVERIFY(field->setProperty("text", QStringLiteral("saved")));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(editor->selectionText(), QStringLiteral("saved"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(window->activeFocusItem(), editor);
        QTest::keyClick(window, Qt::Key_Left);

        const QKeySequence newFile(QKeySequence::New);
        QTest::keyClick(window, Qt::Key_A);
        QVERIFY(editor->hasChanges());
        QTest::keyClick(window, newFile[0].key(), newFile[0].keyboardModifiers());
        QTRY_VERIFY(prompt->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(prompt, "reject"));
        QTRY_VERIFY(!prompt->property("visible").toBool());
        QCOMPARE(editor->fileUrl(), url);
        QVERIFY(editor->hasChanges());

        QTest::keyClick(window, newFile[0].key(), newFile[0].keyboardModifiers());
        QTRY_VERIFY(prompt->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(prompt, "accept"));
        QTRY_VERIFY(editor->fileUrl().isEmpty());
        QFile saved(url.toLocalFile());
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), QByteArray("asaved"));
    }

    QQmlApplicationEngine engine;
    engine.load(main);
    QVERIFY(!engine.rootObjects().isEmpty());
    const auto* window = engine.rootObjects().constFirst();
    const auto* preferences = window->findChild<QObject*>(QStringLiteral("preferences"));
    const auto* editor = window->findChild<MarkdownEditor*>();
    QVERIFY(editor && preferences);
    QCOMPARE(preferences->property("recentFiles").toStringList(), QStringList { url.toString() });
    QCOMPARE(editor->maximumPageWidth(), 960);
    QVERIFY(editor->sourceMode());
    QCOMPARE(editor->editorColors().value(QStringLiteral("base")).value<QColor>(),
        QColor(QStringLiteral("#21252b")));
}

void TestEditor::taskCheckboxClicks()
{
    QTemporaryDir directory;
    const auto source = QStringLiteral("3. [ ] first\n4. [X] second\n\n> - [ ] quoted");
    const auto url = fixture(directory, source.toUtf8());
    QVERIFY(url.isValid());
    TestSurface editor;
    QVERIFY(editor.openFile(url).isEmpty());

    BlockLayoutCache cache;
    cache.setWidth(editor.width());
    cache.setBlocks(DisplayMapper::editable(source, MarkdownParser::parse(source)), false);
    (void)cache.updateViewport(0, editor.height());
    const auto offset = source.indexOf(u"[X]") + 1;
    std::optional<QPointF> point;
    for (int y = 24; y < 130 && !point; ++y) {
        for (int x = 20; x < 140; ++x) {
            if (const auto task = cache.taskAt(QPointF(x, y)); task && task->position == offset) {
                QVERIFY(task->checked);
                point = QPointF(x, y);
                break;
            }
        }
    }
    QVERIFY(point);
    mouse(editor, *point, QEvent::MouseButtonPress);
    mouse(editor, *point, QEvent::MouseButtonRelease);
    auto unchecked = source;
    unchecked[offset] = u' ';
    QCOMPARE(editor.text(), unchecked);
    editor.undo();
    QCOMPARE(editor.text(), source);

    editor.setSourceMode(true);
    mouse(editor, *point, QEvent::MouseButtonPress);
    mouse(editor, *point, QEvent::MouseButtonRelease);
    QCOMPARE(editor.text(), source);
}

void TestEditor::footnoteClick()
{
    QTemporaryDir directory;
    const auto source = QStringLiteral("A note[^tag].\n\n[^tag]: Footnote text.");
    const auto url = fixture(directory, source.toUtf8());
    QVERIFY(url.isValid());
    TestSurface editor;
    QVERIFY(editor.openFile(url).isEmpty());

    BlockLayoutCache cache;
    cache.setWidth(editor.width());
    cache.setBlocks(DisplayMapper::editable(source, MarkdownParser::parse(source)), false);
    (void)cache.updateViewport(0, editor.height());
    const auto target = source.indexOf(u"Footnote text");
    std::optional<QPointF> point;
    for (int y = 24; y < 48 && !point; ++y) {
        for (int x = 24; x < 200; ++x) {
            if (cache.footnoteAt(QPointF(x, y)) == target) {
                point = QPointF(x, y);
                break;
            }
        }
    }
    QVERIFY(point);
    mouse(editor, *point, QEvent::MouseButtonPress);
    mouse(editor, *point, QEvent::MouseButtonRelease);
    QCOMPARE(editor.position(), target);
    QCOMPARE(editor.text(), source);
}

void TestEditor::relativeImagePreview()
{
    QTemporaryDir directory;
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("assets")));
    const QColor color(28, 90, 170);
    QImage input(640, 200, QImage::Format_RGB32);
    input.fill(color);
    QVERIFY(input.save(directory.filePath(QStringLiteral("assets/test photo.png"))));

    const auto markdown = QStringLiteral("![Caption](assets/test%20photo.png)");
    const auto url = fixture(directory, markdown.toUtf8());
    QVERIFY(url.isValid());
    TestSurface editor;
    QVERIFY(editor.openFile(url).isEmpty());
    QTRY_VERIFY(editor.contentHeight() > 200);
    const auto wideHeight = editor.contentHeight();
    mouse(editor, QPointF(50, 50), QEvent::MouseButtonPress);
    mouse(editor, QPointF(50, 50), QEvent::MouseButtonRelease);
    QCOMPARE(editor.contentHeight(), wideHeight);
    QVERIFY(!editor.hasChanges());
    QImage painted(600, 300, QImage::Format_RGB32);
    painted.fill(Qt::white);
    QPainter painter(&painted);
    editor.paint(&painter);
    painter.end();
    QCOMPARE(painted.pixelColor(50, 50), color);

    editor.setWidth(280);
    QVERIFY(editor.contentHeight() < wideHeight);
    editor.setSourceMode(true);
    QVERIFY(editor.contentHeight() < 130);
    QCOMPARE(editor.text(), markdown);

    const auto inlineImage = QStringLiteral("Before ![Caption](assets/test%20photo.png) after");
    const auto syntax = MarkdownParser::parse(inlineImage);
    const auto preview = DisplayMapper::editable(inlineImage, syntax);
    QCOMPARE(preview.size(), 3);
    QCOMPARE(preview[0].text.trimmed(), QStringLiteral("Before"));
    QCOMPARE(preview[1].imageSource, QStringLiteral("assets/test%20photo.png"));
    QCOMPARE(preview[2].text.trimmed(), QStringLiteral("after"));
    const auto region = DisplayMapper::region(inlineImage, syntax, inlineImage.indexOf(u"Caption"));
    QCOMPARE(region.blocks.size(), 3);
    QCOMPARE(region.blocks[1].imageSource, preview[1].imageSource);
}

QTEST_MAIN(TestEditor)

#include "tst_editor.moc"
