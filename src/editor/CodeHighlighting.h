#pragma once

#include <QTextLayout>

namespace mdedit {

[[nodiscard]] QList<QTextLayout::FormatRange> codeFormats(
    QStringView text, const QString& language, bool dark);

} // namespace mdedit
