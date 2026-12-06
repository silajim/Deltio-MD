#include "BlockLayoutCache.h"
#include "CodeHighlighting.h"
#include "DisplayMapper.h"
#include "DocumentIO.h"
#include "MarkdownParser.h"

#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>

using namespace mdedit;

class TestMarkdown : public QObject {
    Q_OBJECT

private slots:
    void inlineFormatting();
    void blockFormatting();
    void sourceMode();
    void tables();
    void incrementalText();
    void highlighting();
    void footnoteProjection();
    void roundTrip_data();
    void roundTrip();
    void fileErrors();
    void scrolling();
    void rebuildKeepsMeasuredHeights();
    void trailingSpaceWhileEditing();
    void loneBulletUnderText();
    void pageWidths_data();
    void pageWidths();
    void specExamples_data();
    void specExamples();

private:
    void verifyRoundTrip(const QByteArray& bytes);
    QTemporaryDir m_directory;
};

void TestMarkdown::inlineFormatting()
{
    const auto source = QStringLiteral("## **é *漢*** ~~gone~~ ` x ` [label](/url) &amp; \\*\r\n"
                                       "\r\n> *abc\né*\r\n\r\n"
                                       "A  \r\nB\r\nC\r\n");
    const auto syntax = MarkdownParser::parse(source);
    const auto blocks = DisplayMapper::formatted(source, syntax);
    QCOMPARE(blocks.size(), 3);
    QCOMPARE(blocks[0].text, QStringLiteral("é 漢 gone x label & *"));
    QCOMPARE(blocks[0].style.headingLevel, 2);
    QCOMPARE(blocks[1].text, QStringLiteral("abc é"));
    QCOMPARE(blocks[1].style.quoteDepth, 1);
    QCOMPARE(blocks[2].text, QStringLiteral("A\u2028B C"));

    const auto verifySpan = [&source](
                                const DisplayBlock& block, QStringView text, InlineStyles styles) {
        const auto start = block.text.indexOf(text);
        QVERIFY(start >= 0);
        const auto span = std::find_if(
            block.spans.cbegin(), block.spans.cend(), [start, text](const DisplaySpan& entry) {
                return entry.start <= start && entry.start + entry.length >= start + text.size();
            });
        QVERIFY(span != block.spans.cend());
        QCOMPARE(span->styles, styles);
        if (span->source) {
            const auto mapped = span->source->start + start - span->start;
            QCOMPARE(QStringView(source).sliced(mapped, text.size()), text);
        }
    };
    auto strongEmphasis = InlineStyles(InlineStyle::Bold);
    strongEmphasis |= InlineStyle::Italic;
    verifySpan(blocks[0], u"é", InlineStyle::Bold);
    verifySpan(blocks[0], u"漢", strongEmphasis);
    verifySpan(blocks[0], u"gone", InlineStyle::Strike);
    verifySpan(blocks[0], u"x", InlineStyle::Code);
    verifySpan(blocks[0], u"label", InlineStyle::Link);
    verifySpan(blocks[1], u"é", InlineStyle::Italic);
}

void TestMarkdown::blockFormatting()
{
    const auto source = QStringLiteral("Title\n=====\n\n> > quoted\n\n"
                                       "3. parent\n   - child\n4. next\n\n"
                                       "---\n\n```cpp\none\ntwo\n```\n\n    indented\n");
    const auto blocks = DisplayMapper::formatted(source, MarkdownParser::parse(source));
    QCOMPARE(blocks.size(), 8);
    QCOMPARE(blocks[0].style.kind, BlockKind::Heading);
    QCOMPARE(blocks[0].style.headingLevel, 1);
    QCOMPARE(blocks[0].text, QStringLiteral("Title"));
    QCOMPARE(blocks[1].style.quoteDepth, 2);
    QCOMPARE(blocks[1].text, QStringLiteral("quoted"));
    QCOMPARE(blocks[2].style.listLabel, QStringLiteral("3."));
    QCOMPARE(blocks[2].style.listDepth, 1);
    QCOMPARE(blocks[3].style.listLabel, QStringLiteral("•"));
    QCOMPARE(blocks[3].style.listDepth, 2);
    QCOMPARE(blocks[4].style.listLabel, QStringLiteral("4."));
    QCOMPARE(blocks[4].text, QStringLiteral("next"));
    QCOMPARE(blocks[5].style.kind, BlockKind::ThematicBreak);
    QCOMPARE(blocks[6].style.kind, BlockKind::Code);
    QCOMPARE(blocks[6].text, QStringLiteral("one\u2028two"));
    QCOMPARE(blocks[7].style.kind, BlockKind::Code);
    QCOMPARE(blocks[7].text, QStringLiteral("indented"));
}

void TestMarkdown::sourceMode()
{
    const auto source = QStringLiteral("# É\r\n\t**🙂**\r\n\rEnd\n");
    const auto blocks = DisplayMapper::raw(source);
    QCOMPARE(blocks.size(), 5);
    const QStringList expected { QStringLiteral("# É"), QStringLiteral("\t**🙂**"), QString(),
        QStringLiteral("End"), QString() };
    for (qsizetype i = 0; i < blocks.size(); ++i) {
        const auto& block = blocks[i];
        QCOMPARE(block.text, expected[i]);
        QCOMPARE(block.style.kind, BlockKind::Paragraph);
        QCOMPARE(block.spans.size(), 1);
        const auto& span = block.spans.constFirst();
        QVERIFY(!span.styles);
        QVERIFY(span.source);
        QCOMPARE(source.sliced(span.source->start, span.length), expected[i]);
    }
}

void TestMarkdown::tables()
{
    const auto source = QStringLiteral("| Name | Qty | Note |\n| :--- | ---: | :---: |\n"
                                       "| **bolt** | 2 | `okay` |");
    const auto syntax = MarkdownParser::parse(source);
    QCOMPARE(syntax.size(), 1);
    const auto projected = DisplayMapper::editable(source, syntax);
    QCOMPARE(projected.size(), 2);
    QCOMPARE(projected[0].style.kind, BlockKind::Table);
    QVERIFY(projected[0].table);
    const auto& table = *projected[0].table;
    QCOMPARE(table.columns,
        (QList { ColumnAlignment::Left, ColumnAlignment::Right, ColumnAlignment::Center }));
    QCOMPARE(table.rows.size(), 1);
    QCOMPARE(table.rows[0][0].text, QStringLiteral("Name"));
    const auto& body = projected[1].table->rows[0];
    QCOMPARE(body[0].text, QStringLiteral("bolt"));
    QVERIFY(body[0].spans[0].styles.testFlag(InlineStyle::Bold));
    QCOMPARE(body[2].text, QStringLiteral("okay"));

    BlockLayoutCache cache;
    cache.setWidth(600);
    cache.setBlocks(projected, false);
    (void)cache.updateViewport(0, 300);
    const auto hit = cache.hitTest(QPointF(100, 65));
    QVERIFY(hit >= source.indexOf(u"| **bolt**"));
    const auto row = DisplayMapper::region(source, syntax, hit).blocks.constFirst();
    QCOMPARE(row.style.kind, BlockKind::Table);
    QCOMPARE(row.table->rows[0][0].text, QStringLiteral("bolt"));
    QCOMPARE(row.table->rows[0][2].text, QStringLiteral("okay"));
}

void TestMarkdown::incrementalText()
{
    const auto source = QStringLiteral("A footnote[^n].\n\nOrdinary text for the editor.\n\n"
                                       "| A | B |\n| --- | --- |\n| one | two |\n\n"
                                       "- [x] A task\n\n[^n]: The definition.\n");
    auto current = MarkdownParser::parse(source);
    auto edited = source;
    edited.insert(source.indexOf(u"text") + 2, QStringLiteral("x"));
    QVERIFY(MarkdownParser::updatePlainText(current, source, edited));
    const auto expected = MarkdownParser::parse(edited);
    QCOMPARE(current.size(), expected.size());
    for (qsizetype i = 0; i < current.size(); ++i) {
        QCOMPARE(current[i].source, expected[i].source);
        QCOMPARE(current[i].spans.size(), expected[i].spans.size());
        for (qsizetype j = 0; j < current[i].spans.size(); ++j) {
            QCOMPARE(current[i].spans[j].source, expected[i].spans[j].source);
            QCOMPARE(current[i].spans[j].footnoteTarget, expected[i].spans[j].footnoteTarget);
        }
        if (current[i].table) {
            QCOMPARE(current[i].table->rowSources, expected[i].table->rowSources);
            QCOMPARE(current[i].table->rows[1][1].source, expected[i].table->rows[1][1].source);
        }
        if (current[i].style.task) {
            QCOMPARE(current[i].style.task->position, expected[i].style.task->position);
        }
    }
    auto structural = edited;
    structural.insert(edited.indexOf(u"editor"), u'*');
    QVERIFY(!MarkdownParser::updatePlainText(current, edited, structural));
}

void TestMarkdown::highlighting()
{
    const auto source = QStringLiteral("```cpp title\n/* first\nsecond */\nint answer = 42;\n```");
    const auto syntax = MarkdownParser::parse(source);
    const auto rendered = DisplayMapper::editable(source, syntax).constFirst();
    QCOMPARE(rendered.language, QStringLiteral("cpp"));
    const auto ranges = codeFormats(rendered.text, rendered.language, false);
    const auto comment = std::find_if(ranges.cbegin(), ranges.cend(), [](const auto& range) {
        return range.start == 0 && range.format.foreground().style() != Qt::NoBrush;
    });
    QVERIFY(comment != ranges.cend());
    const auto continuation = rendered.text.indexOf(u"second");
    QVERIFY(std::any_of(ranges.cbegin(), ranges.cend(), [&](const auto& range) {
        return range.start == continuation
            && range.format.foreground() == comment->format.foreground();
    }));
    const auto region = DisplayMapper::region(source, syntax, source.indexOf(u"answer"));
    QCOMPARE(region.blocks.constFirst().text, rendered.text);
    QVERIFY(!rendered.text.contains(u"```"));
    QVERIFY(codeFormats(rendered.text, QStringLiteral("mdedit-unknown-language"), false).isEmpty());
}

void TestMarkdown::footnoteProjection()
{
    const auto source
        = QStringLiteral("First[^second], then[^first].\n\n[^first]: *Other note*.\n\n"
                         "[^second]: First note.\n\nInline <b>HTML</b> stays visible.");
    const auto syntax = MarkdownParser::parse(source);
    const auto blocks = DisplayMapper::editable(source, syntax);
    QCOMPARE(blocks[0].text, QStringLiteral("First1, then2."));
    const auto reference = std::find_if(blocks[0].spans.cbegin(), blocks[0].spans.cend(),
        [](const auto& span) { return span.styles.testFlag(InlineStyle::Footnote); });
    QVERIFY(reference != blocks[0].spans.cend());
    QCOMPARE(reference->footnoteTarget, source.indexOf(u"First note"));
    QCOMPARE(DisplayMapper::toSource(blocks[0], reference->start + 1, Boundary::Before),
        source.indexOf(u']') + 1);
    const auto definition = std::find_if(blocks.cbegin(), blocks.cend(),
        [](const auto& block) { return block.style.footnote == 2; });
    QVERIFY(definition != blocks.cend());
    QVERIFY(definition->style.footnoteLabel);
    QCOMPARE(definition->text, QStringLiteral("Other note."));
    const auto region = DisplayMapper::region(source, syntax, source.indexOf(u"second"));
    QCOMPARE(region.blocks.constFirst().text, blocks.constFirst().text);
    QVERIFY(blocks.constLast().text.contains(u"<b>HTML</b>"));
}

void TestMarkdown::roundTrip_data()
{
    QTest::addColumn<QByteArray>("bytes");
    QTest::newRow("BOM and CRLF") << QByteArray("\xef\xbb\xbf# Caf\xc3\xa9\r\n\r\n");
    QTest::newRow("mixed CRLF bare CR and LF") << QByteArray("a\r\nb\rc\n\n");
    QTest::newRow("no final newline") << QByteArray("\t**bold**");
    QTest::newRow("empty") << QByteArray();
    QTest::newRow("invalid UTF-8 bytes") << QByteArray("a\xff\xfe\r\n");
    QTest::newRow("embedded NUL") << QByteArray("a\0b", 3);
    QFile sample(QStringLiteral(MDEDIT_DEMO));
    QVERIFY(sample.open(QIODevice::ReadOnly));
    QTest::newRow("demo") << sample.readAll();
}

void TestMarkdown::roundTrip()
{
    QFETCH(QByteArray, bytes);
    verifyRoundTrip(bytes);
}

void TestMarkdown::verifyRoundTrip(const QByteArray& bytes)
{
    QVERIFY(m_directory.isValid());
    QFile input(m_directory.filePath(QStringLiteral("input.md")));
    QVERIFY(input.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(input.write(bytes), bytes.size());
    input.close();

    QString error;
    const auto file = MarkdownFile::open(QUrl::fromLocalFile(input.fileName()), error);
    QVERIFY2(file, qPrintable(error));
    QCOMPARE(file->source(), QString::fromUtf8(bytes));
    QFile output(m_directory.filePath(QStringLiteral("copy.md")));
    QVERIFY2(file->saveCopy(QUrl::fromLocalFile(output.fileName()), error), qPrintable(error));
    QVERIFY(output.open(QIODevice::ReadOnly));
    QCOMPARE(output.readAll(), bytes);
}

void TestMarkdown::fileErrors()
{
    QString error;
    QVERIFY(!MarkdownFile::open(QUrl(QStringLiteral("https://example.com/doc.md")), error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!MarkdownFile::open(
        QUrl::fromLocalFile(m_directory.filePath(QStringLiteral("missing.md"))), error));
    QVERIFY(!error.isEmpty());

    const auto sample = MarkdownFile::open(QUrl::fromLocalFile(QStringLiteral(MDEDIT_DEMO)), error);
    QVERIFY2(sample, qPrintable(error));
    QVERIFY(error.isEmpty());
    QVERIFY(!sample->saveCopy(QUrl::fromLocalFile(m_directory.path()), error));
    QVERIFY(!error.isEmpty());
}

void TestMarkdown::scrolling()
{
    const auto source = QStringLiteral("## A heading\n\nA paragraph.\n\n").repeated(80);
    BlockLayoutCache cache;
    cache.setWidth(520);
    cache.setBlocks(DisplayMapper::formatted(source, MarkdownParser::parse(source)), false);
    QCOMPARE(cache.updateViewport(-100, 440), 0);
    QVERIFY(cache.contentHeight() > 440);
    const auto end = cache.updateViewport(cache.contentHeight(), 440);
    QCOMPARE(end, cache.contentHeight() - 440);
    QVERIFY(end > 0);
    QCOMPARE(cache.updateViewport(0, 440), 0);

    QImage frame(520, 440, QImage::Format_ARGB32_Premultiplied);
    frame.fill(QGuiApplication::palette().base().color());
    const auto blank = frame;
    QPainter painter(&frame);
    cache.paint(painter, 0);
    painter.end();
    QVERIFY(frame != blank);

    cache.setWidth(100);
    const auto narrowEnd = cache.updateViewport(cache.contentHeight(), 440);
    QCOMPARE(narrowEnd, cache.contentHeight() - 440);
    QVERIFY(narrowEnd > end);
}

void TestMarkdown::rebuildKeepsMeasuredHeights()
{
    const auto paragraph
        = QStringLiteral("Words of quite different lengths wrap unlike the average estimate. ")
              .repeated(5);
    auto source
        = (QStringLiteral("## Heading\n\n") + paragraph + QStringLiteral("\n\n")).repeated(40);
    const auto lastParagraph = source.lastIndexOf(QStringLiteral("Words"));
    BlockLayoutCache cache;
    cache.setWidth(320);
    cache.setBlocks(DisplayMapper::editable(source, MarkdownParser::parse(source)), false);
    for (qreal y = 0; y < cache.contentHeight(); y += 100) {
        static_cast<void>(cache.updateViewport(y, 400));
    }
    const auto measuredTop = cache.caretBlockTop(lastParagraph);

    BlockLayoutCache fresh;
    fresh.setWidth(320);
    fresh.setBlocks(DisplayMapper::editable(source, MarkdownParser::parse(source)), false);
    QVERIFY2(fresh.caretBlockTop(lastParagraph) != measuredTop,
        "The estimate must differ from the layout for this test to detect anything.");

    // Typing in the last paragraph must not move the blocks above it.
    source.insert(source.size() - 2, u'x');
    cache.setBlocks(DisplayMapper::editable(source, MarkdownParser::parse(source)), false);
    QCOMPARE(cache.caretBlockTop(lastParagraph), measuredTop);
    // Typing in the first heading must not move the blocks below it either, once the edited
    // heading is laid out again as it is whenever the caret is on screen.
    source.insert(3, u'x');
    cache.setBlocks(DisplayMapper::editable(source, MarkdownParser::parse(source)), false);
    static_cast<void>(cache.updateViewport(0, 400));
    QCOMPARE(cache.caretBlockTop(lastParagraph + 1), measuredTop);
}

void TestMarkdown::trailingSpaceWhileEditing()
{
    const QList<QPair<QString, QString>> cases {
        { QStringLiteral("abc "), QStringLiteral("abc ") },
        { QStringLiteral("- abc "), QStringLiteral("abc ") },
        { QStringLiteral("1. abc  "), QStringLiteral("abc  ") },
        { QStringLiteral("- [ ] abc "), QStringLiteral("abc ") },
        { QStringLiteral("> abc "), QStringLiteral("abc ") },
        { QStringLiteral("## abc "), QStringLiteral("abc ") },
        { QStringLiteral("## abc ##"), QStringLiteral("abc") },
        { QStringLiteral("abc\n===\n"), QStringLiteral("abc") },
    };
    for (const auto& [source, text] : cases) {
        const auto blocks = DisplayMapper::editable(source, MarkdownParser::parse(source));
        QVERIFY2(!blocks.isEmpty(), qPrintable(source));
        const auto& block = blocks.constFirst();
        QCOMPARE(block.text, text);
        if (text.endsWith(u' ')) {
            QCOMPARE(DisplayMapper::toDisplay(block, source.size()), text.size());
        }
    }

    // Each line keeps its own row while editing, and spaces before a line break show.
    for (const auto& prefix : { QString(), QStringLiteral("- "), QStringLiteral("> ") }) {
        for (const auto& spaces : { QString(), QStringLiteral(" "), QStringLiteral("\t") }) {
            const auto source = prefix + QStringLiteral("abc") + spaces + QStringLiteral("\ndef");
            const auto blocks = DisplayMapper::editable(source, MarkdownParser::parse(source));
            QVERIFY(!blocks.isEmpty());
            const auto& block = blocks.constFirst();
            QCOMPARE(block.text,
                QStringLiteral("abc") + spaces + QChar::LineSeparator + QStringLiteral("def"));
            const auto lineEnd = prefix.size() + 3 + spaces.size();
            QCOMPARE(DisplayMapper::toDisplay(block, prefix.size() + 3), 3);
            QCOMPARE(DisplayMapper::toDisplay(block, lineEnd), 3 + spaces.size());
            QCOMPARE(DisplayMapper::toDisplay(block, source.indexOf(u'd')), 4 + spaces.size());
        }
    }
    // Two spaces make a hard break, which shows the same way.
    const auto hardBreak = QStringLiteral("abc  \ndef");
    QCOMPARE(DisplayMapper::editable(hardBreak, MarkdownParser::parse(hardBreak)).constFirst().text,
        QStringLiteral("abc  ") + QChar::LineSeparator + QStringLiteral("def"));

    // A newline inside inline code also keeps its row, and the text stays code.
    const QChar separator = QChar::LineSeparator;
    for (const auto& [source, text] :
        QList<QPair<QString, QString>> {
            { QStringLiteral("`ab\ncd`"), QStringLiteral("ab") + separator + QStringLiteral("cd") },
            { QStringLiteral("x `a\nb\nc` y"),
                QStringLiteral("x a") + separator + u'b' + separator + QStringLiteral("c y") },
            { QStringLiteral("- `ab\n  cd`"),
                QStringLiteral("ab") + separator + QStringLiteral("cd") },
        }) {
        const auto block
            = DisplayMapper::editable(source, MarkdownParser::parse(source)).constFirst();
        QCOMPARE(block.text, text);
        const auto code = std::find_if(block.spans.cbegin(), block.spans.cend(),
            [](const auto& span) { return span.styles.testFlag(InlineStyle::Code); });
        QVERIFY(code != block.spans.cend());
        const auto newline = source.indexOf(u'\n');
        QCOMPARE(block.text[DisplayMapper::toDisplay(block, newline)], separator);
    }
}

void TestMarkdown::loneBulletUnderText()
{
    // A lone "-" under text is a setext underline in CommonMark; while editing it is a bullet.
    const auto source = QStringLiteral(
        "1. **Discovery.** Key. \n   - \n   - Update\n\nText\n-\n\nTitle\n--\n");
    const auto syntax = MarkdownParser::parse(source);
    QCOMPARE(syntax.size(), 6);
    QCOMPARE(syntax[0].style.kind, BlockKind::Paragraph);
    QCOMPARE(syntax[0].style.listDepth, 1);
    QCOMPARE(syntax[1].style.listDepth, 2);
    QCOMPARE(syntax[1].style.listLabel, QStringLiteral("•"));
    QVERIFY(syntax[1].spans.isEmpty());
    QCOMPARE(syntax[1].source->start, source.indexOf(u"- \n"));
    QCOMPARE(syntax[2].style.listDepth, 2);
    QCOMPARE(syntax[2].spans.constFirst().source->start, source.indexOf(u"Update"));
    QCOMPARE(syntax[3].style.kind, BlockKind::Paragraph);
    QCOMPARE(syntax[4].style.listDepth, 1);
    QCOMPARE(syntax[4].source->start, source.indexOf(u"-\n\nTitle"));
    QCOMPARE(syntax[5].style.kind, BlockKind::Heading);
    QCOMPARE(syntax[5].spans.constFirst().source->start, source.indexOf(u"Title"));
    const auto display = DisplayMapper::editable(source, syntax);
    QCOMPARE(std::count_if(display.cbegin(), display.cend(),
                 [](const DisplayBlock& block) { return block.style.kind == BlockKind::Heading; }),
        1);
    QVERIFY(std::any_of(display.cbegin(), display.cend(), [](const DisplayBlock& block) {
        return block.style.listDepth == 2 && block.text.trimmed().isEmpty();
    }));
}

void TestMarkdown::pageWidths_data()
{
    QTest::addColumn<bool>("sourceMode");
    QTest::newRow("preview") << false;
    QTest::newRow("source") << true;
}

void TestMarkdown::pageWidths()
{
    QFETCH(bool, sourceMode);
    const auto source = QStringLiteral("Preview width needs room to wrap. ").repeated(36);
    BlockLayoutCache cache;
    cache.setWidth(1440);
    cache.setBlocks(sourceMode ? DisplayMapper::raw(source)
                               : DisplayMapper::formatted(source, MarkdownParser::parse(source)),
        sourceMode);

    const auto measure = [&cache](int maximumWidth) {
        cache.setMaximumPageWidth(maximumWidth);
        (void)cache.updateViewport(0, 1000);
        return cache.contentHeight();
    };

    QCOMPARE(cache.maximumPageWidth(), 760);
    const auto standard = measure(760);
    const auto narrow = measure(560);
    const auto wide = measure(960);
    const auto full = measure(0);
    QVERIFY(narrow > standard);
    QVERIFY(standard > wide);
    QVERIFY(wide > full);

    cache.setWidth(520);
    const auto smallWindow = measure(0);
    QCOMPARE(measure(560), smallWindow);
    QCOMPARE(measure(960), smallWindow);
    cache.setWidth(1440);
    QCOMPARE(measure(760), standard);
}

void TestMarkdown::specExamples_data()
{
    QTest::addColumn<QByteArray>("bytes");
    const auto registerExamples = [](const QString& path, const char* suite, int expectedCount) {
        QFile file(path);
        QVERIFY2(file.open(QIODevice::ReadOnly | QIODevice::Text), qPrintable(path));
        const QByteArray fence(32, '`');
        const auto marker = fence + " example";
        bool reading = false;
        QByteArray example;
        int count = 0;
        while (!file.atEnd()) {
            auto line = file.readLine();
            const auto trimmed = line.trimmed();
            if (!reading && trimmed.startsWith(marker)) {
                reading = true;
                example.clear();
            } else if (reading && trimmed == ".") {
                reading = false;
                example.replace("\xe2\x86\x92", "\t");
                QTest::addRow("%s-%d", suite, ++count) << example;
            } else if (reading) {
                example.append(line);
            }
        }
        QCOMPARE(count, expectedCount);
    };
    registerExamples(QStringLiteral(COMMONMARK_SPEC), "CommonMark", 652);
    registerExamples(QStringLiteral(GFM_SPEC), "GFM", 672);
    registerExamples(QStringLiteral(GFM_EXTENSIONS), "GFM-extensions", 30);
}

void TestMarkdown::specExamples()
{
    QFETCH(QByteArray, bytes);
    verifyRoundTrip(bytes);
    const auto source = normalizeLineEndings(QString::fromUtf8(bytes));
    const auto syntax = MarkdownParser::parse(source);
    BlockLayoutCache cache;
    QImage frame(520, 440, QImage::Format_ARGB32_Premultiplied);
    cache.setWidth(frame.width());
    for (const bool sourceMode : { false, true }) {
        cache.setBlocks(
            sourceMode ? DisplayMapper::raw(source) : DisplayMapper::editable(source, syntax),
            sourceMode);
        qreal requestedY = 0;
        for (;;) {
            const auto y = cache.updateViewport(requestedY, frame.height());
            frame.fill(Qt::white);
            QPainter painter(&frame);
            cache.paint(painter, y);
            if (y + frame.height() >= cache.contentHeight()) {
                break;
            }
            requestedY = y + frame.height();
        }
    }
}

QTEST_MAIN(TestMarkdown)

#include "tst_markdown.moc"
