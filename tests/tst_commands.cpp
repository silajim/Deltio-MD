#include "Commands.h"
#include "MarkdownParser.h"

#include <QtTest>

#include <algorithm>

using namespace mdedit;

namespace {

struct MarkedText {
    QString source;
    SourceRange selection;
};

MarkedText extractSelection(QString text)
{
    const auto start = text.indexOf(u'¦');
    text.remove(start, 1);
    const auto end = text.indexOf(u'¦');
    if (end >= 0) {
        text.remove(end, 1);
    }
    return { std::move(text), { start, end < 0 ? start : end } };
}

void verifyChange(const MarkedText& before, const MarkdownChange& change, const MarkedText& after)
{
    auto text = before.source;
    auto last = before.source.size();
    for (auto edit = change.edits.crbegin(); edit != change.edits.crend(); ++edit) {
        QVERIFY(edit->range.start >= 0);
        QVERIFY(edit->range.end >= edit->range.start);
        QVERIFY(edit->range.end <= last);
        text.replace(edit->range.start, edit->range.end - edit->range.start, edit->text);
        last = edit->range.start;
    }
    QCOMPARE(text, after.source);
    QCOMPARE(change.selection.start, after.selection.start);
    QCOMPARE(change.selection.end, after.selection.end);
}

} // namespace

class TestCommands : public QObject {
    Q_OBJECT
private slots:
    void format_data();
    void format();
    void headings();
    void linkAndImage();
    void states();
    void smartLists_data();
    void smartLists();
    void nonListKeys();
};

void TestCommands::format_data()
{
    QTest::addColumn<QString>("input");
    QTest::addColumn<int>("action");
    QTest::addColumn<int>("level");
    QTest::addColumn<QString>("expected");
    const auto add = [](const char* name, const char16_t* input, Commands::Action action,
                         const char16_t* expected, int level = 0) {
        QTest::newRow(name) << QStringView(input).toString() << static_cast<int>(action) << level
                            << QStringView(expected).toString();
    };
    add("bold partial", u"Before ¦word¦ after", Commands::Bold, u"Before **¦word¦** after");
    add("bold off", u"Before **wo¦rd** after", Commands::Bold, u"Before wo¦rd after");
    add("bold only removes selected part", u"**a¦bc¦de**", Commands::Bold, u"**a**¦bc¦**de**");
    add("bold empty starts typing", u"¦", Commands::Bold, u"**¦**");
    add("bold empty canceled", u"**¦**", Commands::Bold, u"¦");
    add("italic nested", u"**one ¦part¦ more**", Commands::Italic, u"**one *¦part¦* more**");
    add("italic off keeps enclosing bold", u"**one *pa¦rt* more**", Commands::Italic,
        u"**one pa¦rt more**");
    add("strike line selection", u"¦one\ntwo¦", Commands::Strike, u"~~¦one~~\n~~two¦~~");
    add("strike off", u"~~¦text¦~~", Commands::Strike, u"¦text¦");
    add("code with backtick", u"¦a`b¦", Commands::InlineCode, u"``¦a`b¦``");
    add("code padding reversed", u"`` ¦`a¦ ``", Commands::InlineCode, u"¦`a¦");
    add("heading in quote", u"> he¦ading", Commands::Heading, u"> ### he¦ading", 3);
    add("heading to paragraph", u"## he¦ading ##", Commands::Heading, u"he¦ading");
    add("setext to heading", u"Ti¦tle\n===", Commands::Heading, u"#### Ti¦tle", 4);
    add("setext to paragraph", u"Ti¦tle\n---\n\nnext", Commands::Heading, u"Ti¦tle\n\nnext");
    add("bullets", u"¦one\ntwo¦", Commands::Bullets, u"- ¦one\n- two¦");
    add("bullets off", u"- ¦one\n- two¦", Commands::Bullets, u"¦one\ntwo¦");
    add("bullets off from continuation", u"- one\n  t¦wo", Commands::Bullets, u"one\nt¦wo");
    add("numbering preserves nesting", u"¦- parent\n  - child\n- peer¦", Commands::Numbered,
        u"1. ¦parent\n   1. child\n2. peer¦");
    add("numbering off", u"3. on¦e", Commands::Numbered, u"on¦e");
    add("tasks", u"- on¦e", Commands::Tasks, u"- [ ] on¦e");
    add("tasks off", u"- [x] on¦e", Commands::Tasks, u"on¦e");
    add("quote", u"¦one\n\ntwo¦", Commands::Quote, u"> ¦one\n> \n> two¦");
    add("quote off nested", u"> > on¦e", Commands::Quote, u"> on¦e");
    add("code block", u"on¦e", Commands::CodeBlock, u"```\non¦e\n```");
    add("empty code block", u"¦", Commands::CodeBlock, u"```\n¦\n```");
    add("code block off", u"```cpp\non¦e\n```", Commands::CodeBlock, u"on¦e");
    add("indented code off", u"    on¦e", Commands::CodeBlock, u"on¦e");
    add("rule", u"after¦", Commands::Rule, u"after\n\n---\n\n¦");
    add("rule off", u"- ¦- -", Commands::Rule, u"¦");
    add("rule after code block", u"```\nco¦de\n```", Commands::Rule, u"```\ncode\n```\n\n---\n\n¦");
}

void TestCommands::format()
{
    QFETCH(QString, input);
    QFETCH(int, action);
    QFETCH(int, level);
    QFETCH(QString, expected);
    const auto before = extractSelection(input);
    const auto syntax = MarkdownParser::parse(before.source);
    verifyChange(before,
        Commands::format(
            before.source, syntax, before.selection, static_cast<Commands::Action>(action), level),
        extractSelection(expected));
}

void TestCommands::headings()
{
    const auto before = extractSelection(QStringLiteral("Title¦"));
    for (int level = 1; level <= 6; ++level) {
        const auto text = QString(level, u'#') + QStringLiteral(" Title¦");
        const auto after = extractSelection(text);
        const auto syntax = MarkdownParser::parse(before.source);
        verifyChange(before,
            Commands::format(before.source, syntax, before.selection, Commands::Heading, level),
            after);
        const auto heading = MarkdownParser::parse(after.source);
        QCOMPARE(Commands::state(after.source, heading, after.selection).headingLevel, level);
        verifyChange(after,
            Commands::format(after.source, heading, after.selection, Commands::Heading, 0), before);
    }
}

void TestCommands::linkAndImage()
{
    const auto before = extractSelection(QStringLiteral("A ¦cat¦."));
    const auto syntax = MarkdownParser::parse(before.source);
    verifyChange(before,
        Commands::link(before.source, syntax, before.selection, false, { }, u"/cat (1)"),
        extractSelection(QStringLiteral("A [cat](/cat%20%281%29)¦.")));
    verifyChange(before,
        Commands::link(before.source, syntax, before.selection, true, u"[cat]", u"cat.png"),
        extractSelection(QStringLiteral("A ![\\[cat\\]](cat.png)¦.")));
    const auto link = extractSelection(QStringLiteral("A [ca¦t](/cat)."));
    verifyChange(link,
        Commands::link(
            link.source, MarkdownParser::parse(link.source), link.selection, false, { }, { }),
        extractSelection(QStringLiteral("A ca¦t.")));
    const auto image = extractSelection(QStringLiteral("A ![ca¦t](cat.png)."));
    verifyChange(image,
        Commands::link(
            image.source, MarkdownParser::parse(image.source), image.selection, true, { }, { }),
        extractSelection(QStringLiteral("A ca¦t.")));
}

void TestCommands::states()
{
    const auto before = extractSelection(QStringLiteral("> - ### **some *t¦ext***"));
    const auto syntax = MarkdownParser::parse(before.source);
    const auto state = Commands::state(before.source, syntax, before.selection);
    QVERIFY(state.inlineStyles.testFlag(InlineStyle::Bold));
    QVERIFY(state.inlineStyles.testFlag(InlineStyle::Italic));
    QVERIFY(state.quoted);
    QCOMPARE(state.listType, Commands::BulletList);
    QCOMPARE(state.headingLevel, 3);
    const auto task = extractSelection(QStringLiteral("- [ ] Ta¦sk"));
    QCOMPARE(
        Commands::state(task.source, MarkdownParser::parse(task.source), task.selection).listType,
        Commands::TaskList);
}

void TestCommands::smartLists_data()
{
    QTest::addColumn<QString>("input");
    QTest::addColumn<int>("action");
    QTest::addColumn<QString>("expected");
    const auto add = [](const char* name, const char16_t* input, Commands::ListInput action,
                         const char16_t* expected) {
        QTest::newRow(name) << QStringView(input).toString() << static_cast<int>(action)
                            << QStringView(expected).toString();
    };
    using Key = Commands::ListInput;
    add("split bullet", u"- one¦ and two", Key::Enter, u"- one\n- ¦ and two");
    add("ordered", u"3) text¦", Key::Enter, u"3) text\n4) ¦");
    add("checked task", u"- [x] foo¦", Key::Enter, u"- [x] foo\n- [ ] ¦");
    add("quote and ordered task", u"> 3) [x] foo¦", Key::Enter, u"> 3) [x] foo\n> 4) [ ] ¦");
    add("empty list exits", u"- ¦", Key::Enter, u"¦");
    add("empty list after items exits with empty line", u"- a\n- ¦", Key::Enter, u"- a\n\n¦");
    add("empty ordered item exits", u"1. a\n2. ¦", Key::Enter, u"1. a\n\n¦");
    add("empty nested item outdents", u"- a\n  - ¦", Key::Enter, u"- a\n- ¦");
    add("empty quoted task exits", u"> - [ ] ¦", Key::Enter, u"> ¦");
    add("empty quoted item exits with empty line", u"> - a\n> - ¦", Key::Enter, u"> - a\n>\n> ¦");
    add("remove marker", u"- [x] ¦foo", Key::Backspace, u"¦foo");
    add("remove marker from line start", u"- a\n¦- b", Key::Backspace, u"- a\n¦b");
    add("preserve enclosing indent when removing marker", u"- a\n  - ¦b", Key::Backspace,
        u"- a\n  ¦b");
    add("indent subtree", u"- a\n- b¦\n  - child\n- end", Key::Indent,
        u"- a\n  - b¦\n    - child\n- end");
    add("width of ordered marker", u"10. a\n11. b¦", Key::Indent, u"10. a\n    1. b¦");
    add("ordered subtree", u"10. a\n11. b¦\n    - child", Key::Indent,
        u"10. a\n    1. b¦\n       - child");
    add("outdent subtree", u"- a\n  - b¦\n    - child\n- end", Key::Outdent,
        u"- a\n- b¦\n  - child\n- end");
    add("indent several siblings", u"- a\n- ¦b\n- c¦", Key::Indent, u"- a\n  - ¦b\n  - c¦");
    add("first item has no parent", u"- a¦", Key::Indent, u"- a¦");
}

void TestCommands::smartLists()
{
    QFETCH(QString, input);
    QFETCH(int, action);
    QFETCH(QString, expected);
    const auto before = extractSelection(input);
    const auto syntax = MarkdownParser::parse(before.source);
    const auto change = Commands::smartList(
        before.source, syntax, before.selection, static_cast<Commands::ListInput>(action));
    QVERIFY(change);
    const auto after = extractSelection(expected);
    verifyChange(before, *change, after);
    if (action == static_cast<int>(Commands::ListInput::Indent) && !change->edits.isEmpty()) {
        const auto nested = MarkdownParser::parse(after.source);
        QVERIFY(std::any_of(nested.cbegin(), nested.cend(),
            [](const auto& block) { return block.style.listDepth > 1; }));
    }
}

void TestCommands::nonListKeys()
{
    for (const auto& text : { QStringLiteral("plain¦"), QStringLiteral("```\n- raw¦\n```"),
             QStringLiteral("    - indented code¦") }) {
        const auto before = extractSelection(text);
        const auto syntax = MarkdownParser::parse(before.source);
        for (auto key : { Commands::ListInput::Enter, Commands::ListInput::Indent,
                 Commands::ListInput::Outdent }) {
            QVERIFY(!Commands::smartList(before.source, syntax, before.selection, key));
        }
    }
}

QTEST_APPLESS_MAIN(TestCommands)

#include "tst_commands.moc"
