#include "SourcePositionMap.h"

#include <QtTest>
#include <cmark-gfm-core-extensions.h>
#include <cmark-gfm.h>

#include <memory>

using mdedit::SourcePositionMap;

class TestSourcePositionMap : public QObject {
    Q_OBJECT

private slots:
    void byteBoundary_data();
    void byteBoundary();
    void sourceRange();
    void cmarkRange_data();
    void cmarkRange();
};

void TestSourcePositionMap::byteBoundary_data()
{
    QTest::addColumn<QString>("source");
    QTest::addColumn<int>("line");
    QTest::addColumn<int>("byteOffset");
    QTest::addColumn<qsizetype>("utf16Offset");

    const auto unicode = QStringLiteral("Aé漢🙂Z");
    QTest::newRow("ASCII prefix") << unicode << 1 << 1 << qsizetype(1);
    QTest::newRow("two bytes") << unicode << 1 << 3 << qsizetype(2);
    QTest::newRow("three bytes") << unicode << 1 << 6 << qsizetype(3);
    QTest::newRow("surrogate pair") << unicode << 1 << 10 << qsizetype(5);
    QTest::newRow("line end") << unicode << 1 << 11 << qsizetype(6);
    QTest::newRow("mid-character") << unicode << 1 << 8 << qsizetype(-1);
    QTest::newRow("past line end") << unicode << 1 << 12 << qsizetype(-1);
    QTest::newRow("negative offset") << unicode << 1 << -1 << qsizetype(-1);
    QTest::newRow("invalid line") << unicode << 0 << 0 << qsizetype(-1);
    QTest::newRow("past last line") << unicode << 2 << 0 << qsizetype(-1);

    const auto mixedLines = QStringLiteral("\té\r\n🙂\r漢\nZ\n");
    QTest::newRow("tab is one byte") << mixedLines << 1 << 1 << qsizetype(1);
    QTest::newRow("before CRLF") << mixedLines << 1 << 3 << qsizetype(2);
    QTest::newRow("after CRLF") << mixedLines << 2 << 0 << qsizetype(4);
    QTest::newRow("after bare CR") << mixedLines << 3 << 0 << qsizetype(7);
    QTest::newRow("after LF") << mixedLines << 4 << 0 << qsizetype(9);
    QTest::newRow("trailing empty line") << mixedLines << 5 << 0 << qsizetype(11);
    QTest::newRow("empty source") << QString() << 1 << 0 << qsizetype(0);
}

void TestSourcePositionMap::byteBoundary()
{
    QFETCH(QString, source);
    QFETCH(int, line);
    QFETCH(int, byteOffset);
    QFETCH(qsizetype, utf16Offset);

    const SourcePositionMap map(source);
    QCOMPARE(map.offsetAtByteBoundary(line, byteOffset).value_or(-1), utf16Offset);
}

void TestSourcePositionMap::sourceRange()
{
    const SourcePositionMap map(u"Aé\r\n🙂Z\r\n");
    const auto span = map.range(1, 2, 2, 4);
    QVERIFY(span);
    QCOMPARE(span->start, 1);
    QCOMPARE(span->end, 6);

    const auto endOnEmptyLine = map.range(1, 1, 3, 0);
    QVERIFY(endOnEmptyLine);
    QCOMPARE(endOnEmptyLine->end, 9);

    QVERIFY(!map.range(1, 0, 1, 1));
    QVERIFY(!map.range(2, 1, 1, 3));
    QVERIFY(!map.range(1, 3, 1, 3));
    QVERIFY(!map.range(2, 1, 2, 3));
}

void TestSourcePositionMap::cmarkRange_data()
{
    QTest::addColumn<QString>("source");
    QTest::addColumn<QByteArray>("nodeType");
    QTest::addColumn<QString>("expectedSlice");

    QTest::newRow("UTF-8 heading with CRLF")
        << QStringLiteral("intro\r\n\r\n# Café 漢 🙂\r\n") << QByteArray("heading")
        << QStringLiteral("# Café 漢 🙂");
    QTest::newRow("BOM is counted in source columns")
        << QStringLiteral("\uFEFF# é\r\n") << QByteArray("heading") << QStringLiteral("# é");
    QTest::newRow("tab after list marker")
        << QStringLiteral("-\t*é*\r\n") << QByteArray("emph") << QStringLiteral("*é*");
    QTest::newRow("strong delimiters included")
        << QStringLiteral("é **żółć**.") << QByteArray("strong") << QStringLiteral("**żółć**");
    QTest::newRow("GFM strike delimiters included")
        << QStringLiteral("🙂 ~~猫~~.") << QByteArray("strikethrough") << QStringLiteral("~~猫~~");
    QTest::newRow("code span excludes backticks but keeps source padding")
        << QStringLiteral("a `` é `` b") << QByteArray("code") << QStringLiteral(" é ");
    QTest::newRow("inline link includes destination")
        << QStringLiteral("é [猫](/url)") << QByteArray("link") << QStringLiteral("[猫](/url)");
    QTest::newRow("closing ATX markers excluded")
        << QStringLiteral("### Café ###\n") << QByteArray("heading") << QStringLiteral("### Café");
    QTest::newRow("indented code ends at column zero")
        << QStringLiteral("\tcode\r\n\r\nnext") << QByteArray("code_block")
        << QStringLiteral("code\r\n");
    QTest::newRow("GFM table cell includes padding")
        << QStringLiteral("| é | x |\r\n| --- | --- |\r\n| a | b |\r\n") << QByteArray("table_cell")
        << QStringLiteral(" é ");
    QTest::newRow("GFM bare autolink range is shifted")
        << QStringLiteral("é www.example.com or https://example.com now") << QByteArray("link")
        << QStringLiteral(" www.example.com");
    QTest::newRow("lazy quote continuation reports out-of-bounds columns")
        << QStringLiteral("> *abc\né*\n") << QByteArray("emph") << QString();
    QTest::newRow("soft break has no coordinates")
        << QStringLiteral("a\r\nb") << QByteArray("softbreak") << QString();
}

void TestSourcePositionMap::cmarkRange()
{
    QFETCH(QString, source);
    QFETCH(QByteArray, nodeType);
    QFETCH(QString, expectedSlice);

    cmark_gfm_core_extensions_ensure_registered();
    const std::unique_ptr<cmark_parser, decltype(&cmark_parser_free)> parser(
        cmark_parser_new(CMARK_OPT_SOURCEPOS | CMARK_OPT_FOOTNOTES), cmark_parser_free);
    for (const char* name : { "table", "strikethrough", "autolink", "tagfilter", "tasklist" }) {
        auto* extension = cmark_find_syntax_extension(name);
        QVERIFY2(extension, name);
        QVERIFY(cmark_parser_attach_syntax_extension(parser.get(), extension));
    }
    const auto utf8 = source.toUtf8();
    cmark_parser_feed(parser.get(), utf8.constData(), static_cast<size_t>(utf8.size()));
    const std::unique_ptr<cmark_node, decltype(&cmark_node_free)> document(
        cmark_parser_finish(parser.get()), cmark_node_free);
    QVERIFY(document);

    const std::unique_ptr<cmark_iter, decltype(&cmark_iter_free)> iterator(
        cmark_iter_new(document.get()), cmark_iter_free);
    cmark_node* node = nullptr;
    for (auto event = cmark_iter_next(iterator.get()); event != CMARK_EVENT_DONE;
        event = cmark_iter_next(iterator.get())) {
        auto* candidate = cmark_iter_get_node(iterator.get());
        if (event == CMARK_EVENT_ENTER && nodeType == cmark_node_get_type_string(candidate)) {
            node = candidate;
            break;
        }
    }
    QVERIFY2(node, nodeType.constData());

    const SourcePositionMap map(source);
    const auto span = map.range(cmark_node_get_start_line(node), cmark_node_get_start_column(node),
        cmark_node_get_end_line(node), cmark_node_get_end_column(node));
    if (expectedSlice.isNull()) {
        QVERIFY(!span);
    } else {
        QVERIFY(span);
        QCOMPARE(source.sliced(span->start, span->end - span->start), expectedSlice);
    }
}

QTEST_APPLESS_MAIN(TestSourcePositionMap)

#include "tst_sourcepositionmap.moc"
