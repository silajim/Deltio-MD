#include "CodeHighlighting.h"

#include <KSyntaxHighlighting/AbstractHighlighter>
#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Format>
#include <KSyntaxHighlighting/Repository>
#include <KSyntaxHighlighting/State>
#include <KSyntaxHighlighting/Theme>

namespace mdedit
{
    namespace
    {

        class Highlighter : public KSyntaxHighlighting::AbstractHighlighter
        {
          public:
            QList<QTextLayout::FormatRange> ranges;
            int                             lineStart = 0;
            using AbstractHighlighter::highlightLine;

          protected:
            void applyFormat(int offset, int length, const KSyntaxHighlighting::Format &syntax) override
            {
                if (length <= 0 || !syntax.isValid() || syntax.isDefaultTextStyle(theme()))
                {
                    return;
                }
                QTextCharFormat format;
                if (syntax.hasTextColor(theme()))
                {
                    format.setForeground(syntax.textColor(theme()));
                }
                if (syntax.isBold(theme()))
                {
                    format.setFontWeight(QFont::Bold);
                }
                if (syntax.isItalic(theme()))
                {
                    format.setFontItalic(true);
                }
                if (syntax.isUnderline(theme()))
                {
                    format.setFontUnderline(true);
                }
                if (syntax.isStrikeThrough(theme()))
                {
                    format.setFontStrikeOut(true);
                }
                ranges.append({lineStart + offset, length, format});
            }
        };

        KSyntaxHighlighting::Definition definitionFor(const KSyntaxHighlighting::Repository &repository, const QString &language)
        {
            const auto exact = repository.definitionForName(language);
            if (exact.isValid())
            {
                return exact;
            }
            const auto extension = repository.definitionForFileName(QStringLiteral("code.") + language.toLower());
            if (extension.isValid())
            {
                return extension;
            }
            for (const auto &definition : repository.definitions())
            {
                if (definition.name().compare(language, Qt::CaseInsensitive) == 0)
                {
                    return definition;
                }
            }
            return {};
        }

    } // namespace

    QList<QTextLayout::FormatRange> codeFormats(QStringView text, const QString &language, bool dark)
    {
        if (language.isEmpty() || text.isEmpty())
        {
            return {};
        }
        static const KSyntaxHighlighting::Repository repository;
        const auto                                   definition = definitionFor(repository, language);
        if (!definition.isValid())
        {
            return {};
        }
        Highlighter highlighter;
        highlighter.setDefinition(definition);
        highlighter.setTheme(repository.defaultTheme(dark ? KSyntaxHighlighting::Repository::DarkTheme : KSyntaxHighlighting::Repository::LightTheme));

        KSyntaxHighlighting::State state;
        for (qsizetype start = 0; start <= text.size();)
        {
            const auto separator = text.indexOf(QChar::LineSeparator, start);
            const auto end = separator < 0 ? text.size() : separator;
            const auto line = text.sliced(start, end - start);
            highlighter.lineStart = static_cast<int>(start);
            state = highlighter.highlightLine(line, state);
            start = end + 1;
        }
        return highlighter.ranges;
    }

} // namespace mdedit
