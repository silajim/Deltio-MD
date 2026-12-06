#pragma once

#include "SyntaxMap.h"

namespace mdedit {

class MarkdownParser {
public:
    [[nodiscard]] static SyntaxMap parse(QStringView source);
    [[nodiscard]] static std::optional<SourceEdit> updatePlainText(
        SyntaxMap& syntax, QStringView before, QStringView after);
    [[nodiscard]] static QString renderHtml(QStringView source);
};

} // namespace mdedit
