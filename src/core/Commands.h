#pragma once

#include "SyntaxMap.h"

namespace mdedit {

struct MarkdownEdit {
    SourceRange range;
    QString text;
};

struct MarkdownChange {
    // Ranges refer to the original source. Apply these edits from end to start.
    QList<MarkdownEdit> edits;
    // Selection in the resulting source.
    SourceRange selection { };
};

class Commands {
public:
    // Commands operate on LF-normalized Markdown with UTF-16 offsets.
    enum Action {
        Bold,
        Italic,
        Strike,
        InlineCode,
        Heading,
        Bullets,
        Numbered,
        Tasks,
        Quote,
        CodeBlock,
        Rule
    };

    enum ListType { NoList, BulletList, OrderedList, TaskList };

    enum class ListInput { Enter, Backspace, Indent, Outdent };

    struct State {
        InlineStyles inlineStyles;
        int headingLevel = 0;
        ListType listType = NoList;
        bool quoted = false;
        bool codeBlock = false;
        bool operator==(const State&) const = default;
    };

    [[nodiscard]] static State state(
        QStringView source, const SyntaxMap& syntax, SourceRange selection);
    [[nodiscard]] static MarkdownChange format(QStringView source, const SyntaxMap& syntax,
        SourceRange selection, Action action, int headingLevel = 0);
    [[nodiscard]] static MarkdownChange link(QStringView source, const SyntaxMap& syntax,
        SourceRange selection, bool image, QStringView label, QStringView destination);
    [[nodiscard]] static std::optional<MarkdownChange> smartList(
        QStringView source, const SyntaxMap& syntax, SourceRange selection, ListInput input);
};

} // namespace mdedit
