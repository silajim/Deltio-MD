#include "BlockLayoutCache.h"
#include "CodeHighlighting.h"

#include <QFontDatabase>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace mdedit {
namespace {

    constexpr qreal pagePadding = 24;
    constexpr qreal checkboxSize = 14;

    bool shaded(BlockKind kind) { return kind == BlockKind::Code || kind == BlockKind::Raw; }

    QColor tint(QColor color, int alpha)
    {
        color.setAlpha(alpha);
        return color;
    }

    QSizeF imageSize(const QImage& image, qreal width)
    {
        const auto scale = qMin<qreal>(1, width / image.width());
        return QSizeF(image.size()) * scale;
    }

    struct LaidText {
        std::unique_ptr<QTextLayout> layout;
        qreal height;
    };

    LaidText layoutText(const QString& text, const QFont& font, qreal width,
        const QList<QTextLayout::FormatRange>& formats, Qt::Alignment alignment = Qt::AlignLeft)
    {
        const QFontMetricsF metrics(font);
        auto layout = std::make_unique<QTextLayout>(text, font);
        QTextOption options;
        options.setAlignment(alignment);
        options.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        options.setTabStopDistance(4 * metrics.horizontalAdvance(u' '));
        layout->setTextOption(options);
        layout->setCacheEnabled(true);
        layout->setCursorMoveStyle(Qt::VisualMoveStyle);
        layout->setFormats(formats);

        qreal height = 0;
        layout->beginLayout();
        for (auto line = layout->createLine(); line.isValid(); line = layout->createLine()) {
            line.setLineWidth(width);
            line.setPosition(QPointF(0, height));
            height += std::ceil(line.height());
        }
        layout->endLayout();
        return { std::move(layout), qMax(height, std::ceil(metrics.height())) };
    }

    qreal cellPadding(qreal width) { return qMin<qreal>(8, width * 0.18); }

} // namespace

BlockLayoutCache::BlockLayoutCache()
    : m_bodyFont(QGuiApplication::font())
    , m_codeFont(QFontDatabase::systemFont(QFontDatabase::FixedFont))
    , m_palette(QGuiApplication::palette())
{
    m_bodyFont.setPixelSize(16);
    m_codeFont.setPixelSize(14);
}

namespace {

    bool sameStyle(const BlockStyle& a, const BlockStyle& b)
    {
        return a.kind == b.kind && a.headingLevel == b.headingLevel && a.quoteDepth == b.quoteDepth
            && a.listDepth == b.listDepth && a.listLabel == b.listLabel && a.compact == b.compact
            && a.task.has_value() == b.task.has_value()
            && (!a.task || a.task->checked == b.task->checked) && a.footnote == b.footnote
            && a.footnoteLabel == b.footnoteLabel && a.flush == b.flush;
    }

    bool sameSpans(const QList<DisplaySpan>& a, const QList<DisplaySpan>& b)
    {
        return std::equal(
            a.cbegin(), a.cend(), b.cbegin(), b.cend(), [](const auto& x, const auto& y) {
                return x.start == y.start && x.length == y.length && x.styles == y.styles;
            });
    }

    // Whether two blocks lay out identically. Source offsets are ignored because an edit
    // shifts the offsets of every block after it without changing how those blocks look.
    bool sameDisplay(const DisplayBlock& a, const DisplayBlock& b)
    {
        if (a.text != b.text || a.language != b.language || a.imageSource != b.imageSource
            || !sameStyle(a.style, b.style) || !sameSpans(a.spans, b.spans)
            || a.table.has_value() != b.table.has_value()) {
            return false;
        }
        if (!a.table) {
            return true;
        }
        const auto& x = *a.table;
        const auto& y = *b.table;
        if (x.columns != y.columns || x.firstRow != y.firstRow || x.rows.size() != y.rows.size()) {
            return false;
        }
        for (qsizetype row = 0; row < x.rows.size(); ++row) {
            if (!std::equal(x.rows[row].cbegin(), x.rows[row].cend(), y.rows[row].cbegin(),
                    y.rows[row].cend(), [](const auto& c, const auto& d) {
                        return c.text == d.text && sameSpans(c.spans, d.spans);
                    })) {
                return false;
            }
        }
        return true;
    }

} // namespace

void BlockLayoutCache::setBlocks(QList<DisplayBlock> blocks, bool sourceMode, Preedit preedit)
{
    const bool reuse = sourceMode == m_sourceMode && !m_blocks.isEmpty();
    const auto oldPreedit
        = reuse && !m_preedit.text.isEmpty() ? blockIndex(m_preedit.position) : qsizetype(-1);
    const auto oldBlocks = std::exchange(m_blocks, std::move(blocks));
    const auto oldHeights = std::exchange(m_heights, { });
    const auto oldMeasured = std::exchange(m_measured, { });
    auto oldVisible = std::exchange(m_visible, { });
    m_ordered = std::all_of(m_blocks.cbegin(), m_blocks.cend(), [](const auto& block) {
        return block.source.has_value();
    }) && std::is_sorted(m_blocks.cbegin(), m_blocks.cend(), [](const auto& a, const auto& b) {
        return a.source->end < b.source->end;
    });
    m_sourceMode = sourceMode;
    m_preedit = std::move(preedit);
    invalidate();
    if (!reuse) {
        return;
    }

    // Edits usually change a few blocks. Keep the measured heights and laid-out rows of the
    // unchanged blocks before and after them so the content under the viewport does not shift.
    const auto newPreedit
        = m_preedit.text.isEmpty() ? qsizetype(-1) : blockIndex(m_preedit.position);
    const auto keep = [&](qsizetype from, qsizetype to) {
        if (oldMeasured.value(from)) {
            m_heights[to] = oldHeights[from];
            m_measured[to] = true;
        }
        if (from == oldPreedit || to == newPreedit || m_blocks[to].table) {
            return;
        }
        if (const auto row = oldVisible.find(from); row != oldVisible.end()) {
            m_visible.emplace(to, std::move(row->second));
        }
    };
    const auto common = qMin(oldBlocks.size(), m_blocks.size());
    qsizetype prefix = 0;
    while (prefix < common && sameDisplay(oldBlocks[prefix], m_blocks[prefix])) {
        keep(prefix, prefix);
        ++prefix;
    }
    for (qsizetype suffix = 0; suffix < common - prefix; ++suffix) {
        const auto from = oldBlocks.size() - 1 - suffix;
        const auto to = m_blocks.size() - 1 - suffix;
        if (!sameDisplay(oldBlocks[from], m_blocks[to])) {
            break;
        }
        keep(from, to);
    }
    updateOffsets(0);
}

void BlockLayoutCache::setRegion(DisplayRegion region)
{
    const auto first = firstBlockEndingAt(region.range.start);
    auto after = first;
    while (after < m_blocks.size() && m_blocks[after].source
        && m_blocks[after].source->start <= region.range.end) {
        ++after;
    }
    if (after - first != region.blocks.size()) {
        const auto removed = after - first;
        const auto delta = region.blocks.size() - removed;
        m_blocks.remove(first, removed);
        m_heights.remove(first, removed);
        m_measured.remove(first, removed);
        auto index = first;
        for (auto& block : region.blocks) {
            m_heights.insert(index, estimateHeight(block));
            m_measured.insert(index, false);
            m_blocks.insert(index++, std::move(block));
        }
        std::map<qsizetype, Row> visible;
        for (auto& [i, row] : m_visible) {
            if (i < first) {
                visible.emplace(i, std::move(row));
            } else if (i >= after) {
                visible.emplace(i + delta, std::move(row));
            }
        }
        m_visible = std::move(visible);
        m_offsets.resize(m_blocks.size() + 1);
        updateOffsets(first);
        return;
    }
    bool changed = false;
    for (auto i = first; i < after; ++i) {
        m_blocks[i] = std::move(region.blocks[i - first]);
        m_visible.erase(i);
        const auto height = estimateHeight(m_blocks[i]);
        changed |= height != m_heights[i];
        m_heights[i] = height;
        m_measured[i] = false;
    }
    if (changed) {
        updateOffsets(first);
    }
}

void BlockLayoutCache::setPreedit(Preedit preedit)
{
    if (!m_preedit.text.isEmpty()) {
        m_visible.erase(blockIndex(m_preedit.position));
    }
    m_preedit = std::move(preedit);
    if (!m_preedit.text.isEmpty()) {
        m_visible.erase(blockIndex(m_preedit.position));
    }
}

void BlockLayoutCache::shiftSource(SourceEdit edit)
{
    const auto shiftSpan = [&](DisplaySpan& span) {
        edit.shift(span.source);
        span.footnoteTarget = edit.shifted(span.footnoteTarget);
    };
    for (auto& block : m_blocks) {
        edit.shift(block.source);
        if (block.style.task) {
            block.style.task->position = edit.shifted(block.style.task->position);
        }
        for (auto& span : block.spans) {
            shiftSpan(span);
        }
        if (block.table) {
            for (auto& row : block.table->rows) {
                for (auto& cell : row) {
                    edit.shift(cell.source);
                    for (auto& span : cell.spans) {
                        shiftSpan(span);
                    }
                }
            }
        }
    }
    m_visible.clear();
}

void BlockLayoutCache::setWidth(qreal width)
{
    width = qMax<qreal>(1, width);
    if (m_width != width) {
        m_width = width;
        invalidate();
    }
}

void BlockLayoutCache::setPalette(const QPalette& palette)
{
    m_palette = palette;
    invalidate();
}

void BlockLayoutCache::setImage(const QString& source, const QImage& image)
{
    if (image.isNull()) {
        return;
    }
    m_images.insert(source, image);
    qsizetype first = -1;
    for (qsizetype i = 0; i < m_blocks.size(); ++i) {
        if (m_blocks[i].imageSource == source) {
            m_visible.erase(i);
            m_heights[i] = estimateHeight(m_blocks[i]);
            m_measured[i] = false;
            if (first < 0) {
                first = i;
            }
        }
    }
    if (first >= 0) {
        updateOffsets(first);
    }
}

void BlockLayoutCache::clearImages()
{
    m_images.clear();
    invalidate();
}

QStringList BlockLayoutCache::visibleImages() const
{
    QStringList sources;
    for (const auto& entry : m_visible) {
        const auto& source = m_blocks[entry.first].imageSource;
        if (!source.isEmpty()) {
            sources.append(source);
        }
    }
    return sources;
}

void BlockLayoutCache::setMaximumPageWidth(int maximumWidth)
{
    const auto previousPageWidth = pageWidth();
    m_maximumPageWidth = qMax(0, maximumWidth);
    if (pageWidth() != previousPageWidth) {
        invalidate();
    }
}

qreal BlockLayoutCache::pageWidth() const
{
    const auto available = qMax<qreal>(1, m_width - 2 * pagePadding);
    return m_maximumPageWidth == 0 ? available : qMin<qreal>(m_maximumPageWidth, available);
}

void BlockLayoutCache::invalidate()
{
    m_visible.clear();
    m_offsets.resize(m_blocks.size() + 1);
    m_heights.resize(m_blocks.size());
    m_measured.fill(false, m_blocks.size());
    m_offsets[0] = pagePadding;
    for (qsizetype i = 0; i < m_blocks.size(); ++i) {
        m_heights[i] = estimateHeight(m_blocks[i]);
        m_offsets[i + 1] = m_offsets[i] + m_heights[i];
    }
}

qreal BlockLayoutCache::contentHeight() const
{
    return m_blocks.isEmpty() ? 0 : m_offsets.constLast() + pagePadding;
}

QFont BlockLayoutCache::fontFor(const BlockStyle& style) const
{
    if (m_sourceMode || shaded(style.kind)) {
        return m_codeFont;
    }
    auto font = m_bodyFont;
    if (style.footnote > 0) {
        font.setPixelSize(14);
    }
    if (style.kind == BlockKind::Heading) {
        constexpr std::array sizes { 34, 28, 24, 21, 18, 16 };
        font.setPixelSize(sizes[std::clamp(style.headingLevel, 1, 6) - 1]);
        font.setWeight(QFont::Bold);
    }
    return font;
}

BlockLayoutCache::Geometry BlockLayoutCache::geometryFor(const BlockStyle& style) const
{
    const auto width = pageWidth();
    const auto pageX = (m_width - width) / 2;
    const auto quoteStep = qMin<qreal>(18, width * 0.3 / qMax(1, style.quoteDepth));
    const auto listStep = qMin<qreal>(style.task && !style.listLabel.isEmpty() ? 57 : 36,
        width * 0.35 / qMax(1, style.listDepth));
    const auto codePadding = shaded(style.kind) ? qMin<qreal>(10, width * 0.1) : 0;
    const auto footnoteIndent = style.footnote > 0 ? qMin<qreal>(38, width * 0.12) : 0;
    const auto indent
        = quoteStep * style.quoteDepth + listStep * style.listDepth + codePadding + footnoteIndent;
    const qreal spacing = m_sourceMode || style.kind == BlockKind::Table || style.flush ? 0
        : style.compact                                                                 ? 4
                                                                                        : 12;
    return { pageX + indent, qMax<qreal>(1, width - indent - codePadding), quoteStep, codePadding,
        spacing };
}

qreal BlockLayoutCache::estimateHeight(const DisplayBlock& block) const
{
    const auto geometry = geometryFor(block.style);
    if (block.style.kind == BlockKind::ThematicBreak) {
        return 12 + geometry.spacing;
    }
    if (block.style.kind == BlockKind::Image) {
        const auto image = m_images.value(block.imageSource);
        if (!image.isNull()) {
            return imageSize(image, geometry.textWidth).height() + geometry.spacing;
        }
    }

    const QFontMetricsF metrics(fontFor(block.style));
    if (block.table && !block.table->columns.isEmpty()) {
        const auto columnWidth = geometry.textWidth / block.table->columns.size();
        return block.table->rows.size()
            * (std::ceil(metrics.height()) + 2 * cellPadding(columnWidth))
            + geometry.spacing;
    }
    const auto charsPerLine = qMax<qreal>(1, geometry.textWidth / metrics.averageCharWidth());
    const auto explicitLines = 1 + block.text.count(QChar::LineSeparator);
    const auto wrappedLines = qMax<qreal>(1, std::ceil(block.text.size() / charsPerLine));
    return qMax<qreal>(explicitLines, wrappedLines) * std::ceil(metrics.height())
        + 2 * geometry.codePadding + geometry.spacing;
}

QList<QTextLayout::FormatRange> BlockLayoutCache::inlineFormats(
    const QList<DisplaySpan>& spans, int preeditAt) const
{
    QList<QTextLayout::FormatRange> formats;
    for (const auto& span : spans) {
        if (!span.styles) {
            continue;
        }
        QTextCharFormat format;
        if (span.styles.testFlag(InlineStyle::Bold)) {
            format.setFontWeight(QFont::Bold);
        }
        if (span.styles.testFlag(InlineStyle::Italic)) {
            format.setFontItalic(true);
        }
        if (span.styles.testFlag(InlineStyle::Strike)) {
            format.setFontStrikeOut(true);
        }
        if (span.styles.testFlag(InlineStyle::Code)) {
            format.setFontFamilies({ m_codeFont.family() });
            format.setBackground(tint(m_palette.text().color(), 24));
        }
        if (span.styles.testFlag(InlineStyle::Link)) {
            format.setForeground(m_palette.link());
            format.setFontUnderline(true);
        }
        if (span.styles.testFlag(InlineStyle::Footnote)) {
            format.setForeground(m_palette.link());
            format.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
        }
        auto start = span.start;
        auto length = span.length;
        if (preeditAt >= 0) {
            if (start >= preeditAt) {
                start += m_preedit.text.size();
            } else if (start + length > preeditAt) {
                length += m_preedit.text.size();
            }
        }
        formats.append({ static_cast<int>(start), static_cast<int>(length), format });
    }
    return formats;
}

BlockLayoutCache::Row BlockLayoutCache::tableLayout(
    const DisplayTable& table, Geometry geometry, QFont font) const
{
    Row result { nullptr, geometry, 0 };
    const auto columnCount = table.columns.size();
    const auto cellWidth = geometry.textWidth / columnCount;
    const auto padding = cellPadding(cellWidth);
    const auto textWidth = qMax<qreal>(1, cellWidth - 2 * padding);
    const auto headerFont = [&font] {
        auto bold = font;
        bold.setBold(true);
        return bold;
    }();

    for (qsizetype i = 0; i < table.rows.size(); ++i) {
        const auto& row = table.rows[i];
        const auto firstCell = result.cells.size();
        qreal rowHeight = 0;
        for (qsizetype col = 0; col < columnCount; ++col) {
            const auto cell = row.value(col);
            const auto IME = !m_preedit.text.isEmpty() && cell.source
                && m_preedit.position >= cell.source->start
                && m_preedit.position <= cell.source->end;
            const auto preeditAt
                = IME ? static_cast<int>(DisplayMapper::toDisplay(cell, m_preedit.position)) : -1;
            auto text = cell.text;
            auto formats = inlineFormats(cell.spans, preeditAt);
            if (preeditAt >= 0) {
                text.insert(preeditAt, m_preedit.text);
                QTextCharFormat underlined;
                underlined.setFontUnderline(true);
                formats.append({ preeditAt, static_cast<int>(m_preedit.text.size()), underlined });
                for (auto format : m_preedit.formats) {
                    format.start += preeditAt;
                    formats.append(format);
                }
            }
            const auto alignment = table.columns[col] == ColumnAlignment::Right ? Qt::AlignRight
                : table.columns[col] == ColumnAlignment::Center                 ? Qt::AlignHCenter
                                                                                : Qt::AlignLeft;
            const bool header = table.firstRow + i == 0;
            auto laid = layoutText(text, header ? headerFont : font, textWidth, formats, alignment);
            rowHeight = qMax(rowHeight, laid.height + 2 * padding);
            result.cells.push_back(
                { std::move(laid.layout), QRectF(col * cellWidth, result.bodyHeight, cellWidth, 0),
                    cell.source, header, i, col, preeditAt });
        }
        for (auto col = firstCell; col < result.cells.size(); ++col) {
            result.cells[col].rect.setHeight(rowHeight);
        }
        result.bodyHeight += rowHeight;
    }
    return result;
}

BlockLayoutCache::Row BlockLayoutCache::layout(qsizetype index) const
{
    const auto& block = m_blocks[index];
    const auto geometry = geometryFor(block.style);
    if (block.style.kind == BlockKind::ThematicBreak) {
        return { nullptr, geometry, 12 };
    }
    const auto font = fontFor(block.style);
    if (block.table && !block.table->columns.isEmpty() && !block.table->rows.isEmpty()) {
        return tableLayout(*block.table, geometry, font);
    }
    if (block.style.kind == BlockKind::Image) {
        const auto image = m_images.value(block.imageSource);
        if (!image.isNull()) {
            return { nullptr, geometry, imageSize(image, geometry.textWidth).height(), image };
        }
    }

    const auto preeditAt = preeditOffset(index);
    auto text = block.text;
    if (preeditAt >= 0) {
        text.insert(preeditAt, m_preedit.text);
    }
    auto formats = inlineFormats(block.spans, preeditAt);
    if (!block.language.isEmpty()) {
        formats.append(
            codeFormats(text, block.language, m_palette.base().color().lightnessF() < 0.5));
    }
    if (preeditAt >= 0) {
        QTextCharFormat underlined;
        underlined.setFontUnderline(true);
        formats.append({ preeditAt, static_cast<int>(m_preedit.text.size()), underlined });
        for (auto format : m_preedit.formats) {
            format.start += preeditAt;
            formats.append(format);
        }
    }
    if (block.style.kind == BlockKind::Image && text.isEmpty()) {
        text = QCoreApplication::translate("MarkdownEditor", "Image unavailable");
    }
    auto laid = layoutText(text, font, geometry.textWidth, formats);
    return { std::move(laid.layout), geometry, laid.height };
}

qreal BlockLayoutCache::updateViewport(qreal requestedY, qreal height)
{
    if (m_blocks.isEmpty() || height <= 0) {
        m_visible.clear();
        return 0;
    }

    const auto maxY = [this, height] { return qMax<qreal>(0, contentHeight() - height); };
    const bool atEnd = requestedY > 0 && requestedY >= maxY();
    auto y = qBound<qreal>(0, requestedY, maxY());
    for (;;) {
        const auto first = qMax<qsizetype>(
            0, std::upper_bound(m_offsets.cbegin(), m_offsets.cend(), y) - m_offsets.cbegin() - 1);
        auto top = m_offsets[first];
        auto after = first;
        bool changed = false;
        while (after < m_blocks.size() && top < y + height) {
            auto row = m_visible.find(after);
            if (row == m_visible.end()) {
                row = m_visible.emplace(after, layout(after)).first;
            }
            const auto& placed = row->second;
            const auto measured
                = placed.bodyHeight + 2 * placed.geometry.codePadding + placed.geometry.spacing;
            changed |= m_heights[after] != measured;
            m_heights[after] = measured;
            m_measured[after] = true;
            top += measured;
            ++after;
        }
        if (changed) {
            updateOffsets(first);
        }
        const auto clamped = atEnd ? maxY() : qMin(y, maxY());
        if (y == clamped) {
            std::erase_if(m_visible, [first, after](const auto& entry) {
                return entry.first < first || entry.first >= after;
            });
            return y;
        }
        y = clamped;
    }
}

void BlockLayoutCache::paint(QPainter& painter, qreal contentY, SourceRange selection) const
{
    const auto pageX = (m_width - pageWidth()) / 2;
    const auto textColor = m_palette.text().color();
    const auto gutterColor = tint(textColor, 95);

    for (const auto& [index, row] : m_visible) {
        const auto& block = m_blocks[index];
        const auto& style = block.style;
        const auto& geometry = row.geometry;
        const auto top = m_offsets[index] - contentY;
        const auto bodyTop = top + geometry.codePadding;
        for (int level = 0; level < style.quoteDepth; ++level) {
            const auto x = pageX + geometry.quoteStep * level;
            painter.fillRect(
                QRectF(x, top, qMin<qreal>(3, geometry.quoteStep), m_heights[index]), gutterColor);
        }
        if (shaded(style.kind)) {
            painter.fillRect(QRectF(geometry.textX - geometry.codePadding, top,
                                 geometry.textWidth + 2 * geometry.codePadding,
                                 row.bodyHeight + 2 * geometry.codePadding),
                tint(textColor, 15));
        }
        if (!style.listLabel.isEmpty()) {
            painter.setFont(m_bodyFont);
            painter.setPen(textColor);
            const auto labelWidth = QFontMetricsF(m_bodyFont).horizontalAdvance(style.listLabel);
            const auto x = geometry.textX - geometry.codePadding - labelWidth - 8
                - (style.task ? checkboxSize + 6 : 0);
            const auto baseline = row.layout && row.layout->lineCount() > 0
                ? row.layout->lineAt(0).ascent()
                : QFontMetricsF(m_bodyFont).ascent();
            painter.drawText(QPointF(x, bodyTop + baseline), style.listLabel);
        }
        if (style.footnoteLabel) {
            auto font = m_bodyFont;
            font.setPixelSize(13);
            painter.setFont(font);
            painter.setPen(m_palette.link().color());
            const auto label = QStringLiteral("[%1]").arg(style.footnote);
            const auto width = QFontMetricsF(font).horizontalAdvance(label);
            const auto x = pageX + geometry.quoteStep * style.quoteDepth + 30 - width;
            const auto baseline = row.layout && row.layout->lineCount() > 0
                ? row.layout->lineAt(0).ascent()
                : QFontMetricsF(font).ascent();
            painter.drawText(QPointF(x, bodyTop + baseline), label);
        }
        if (style.task) {
            const auto box = checkboxRect(row, top);
            const auto checked = style.task->checked;
            painter.save();
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QPen(checked ? m_palette.highlight().color() : gutterColor, 1));
            painter.setBrush(checked ? m_palette.highlight() : QBrush(Qt::NoBrush));
            painter.drawRoundedRect(box, 2, 2);
            if (checked) {
                QPainterPath check;
                check.moveTo(box.left() + 3, box.center().y());
                check.lineTo(box.left() + 6, box.bottom() - 3.5);
                check.lineTo(box.right() - 2.5, box.top() + 3.5);
                painter.setPen(QPen(m_palette.highlightedText().color(), 1.7, Qt::SolidLine,
                    Qt::RoundCap, Qt::RoundJoin));
                painter.drawPath(check);
            }
            painter.restore();
        }
        const bool intersectsSelection = selection.start < selection.end && block.source
            && selection.start <= block.source->end && selection.end > block.source->start;
        if (!row.image.isNull()) {
            const auto rect = QRectF(
                QPointF(geometry.textX, bodyTop), imageSize(row.image, geometry.textWidth));
            painter.save();
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(rect, row.image);
            if (intersectsSelection) {
                painter.fillRect(rect, tint(m_palette.highlight().color(), 45));
            }
            painter.restore();
            continue;
        }
        if (!row.cells.empty()) {
            const QPointF origin(geometry.textX, bodyTop);
            for (const auto& cell : row.cells) {
                const auto rect = cell.rect.translated(origin);
                if (cell.header) {
                    painter.fillRect(rect, tint(textColor, 24));
                }
                const auto& display = block.table->rows[cell.row][cell.column];
                const auto selectedCell = intersectsSelection && cell.source
                    && selection.start < cell.source->end && selection.end > cell.source->start;
                painter.setPen(QPen(tint(textColor, 70), 1));
                painter.setBrush(Qt::NoBrush);
                painter.drawRect(rect);
                const auto padding = cellPadding(rect.width());
                painter.save();
                painter.setClipRect(rect, Qt::IntersectClip);
                painter.setPen(textColor);
                QList<QTextLayout::FormatRange> selected;
                if (selectedCell) {
                    auto start = DisplayMapper::toDisplay(display, selection.start);
                    auto end = DisplayMapper::toDisplay(display, selection.end);
                    if (cell.preeditAt >= 0 && start >= cell.preeditAt) {
                        start += m_preedit.text.size();
                    }
                    if (cell.preeditAt >= 0 && end >= cell.preeditAt) {
                        end += m_preedit.text.size();
                    }
                    QTextCharFormat highlight;
                    highlight.setBackground(m_palette.highlight());
                    highlight.setForeground(m_palette.highlightedText());
                    selected.append(
                        { static_cast<int>(start), static_cast<int>(end - start), highlight });
                }
                cell.layout->draw(&painter, rect.topLeft() + QPointF(padding, padding), selected);
                painter.restore();
            }
            continue;
        }
        if (row.layout) {
            painter.setPen(textColor);
            QList<QTextLayout::FormatRange> selected;
            if (intersectsSelection) {
                auto first = DisplayMapper::toDisplay(block, selection.start);
                auto last = DisplayMapper::toDisplay(block, selection.end);
                const auto preeditAt = preeditOffset(index);
                if (preeditAt >= 0 && first >= preeditAt) {
                    first += m_preedit.text.size();
                }
                if (preeditAt >= 0 && last >= preeditAt) {
                    last += m_preedit.text.size();
                }
                QTextCharFormat highlight;
                highlight.setBackground(m_palette.highlight());
                highlight.setForeground(m_palette.highlightedText());
                selected.append(
                    { static_cast<int>(first), static_cast<int>(last - first), highlight });
                if (selection.end > block.source->end) {
                    const auto line = row.layout->lineAt(row.layout->lineCount() - 1);
                    const auto x = line.isValid() ? line.cursorToX(static_cast<int>(last)) : 0;
                    const auto y = line.isValid() ? line.y() : 0;
                    const auto height = line.isValid() ? line.height() : row.bodyHeight;
                    painter.fillRect(
                        QRectF(geometry.textX + x, bodyTop + y, 4, height), m_palette.highlight());
                }
            }
            row.layout->draw(&painter, QPointF(geometry.textX, bodyTop), selected);
        } else {
            painter.setPen(gutterColor);
            const auto y = top + row.bodyHeight / 2;
            painter.drawLine(
                QPointF(geometry.textX, y), QPointF(geometry.textX + geometry.textWidth, y));
        }
    }
}

QRectF BlockLayoutCache::checkboxRect(const Row& row, qreal top) const
{
    const auto lineHeight = row.layout && row.layout->lineCount() > 0
        ? row.layout->lineAt(0).height()
        : QFontMetricsF(m_bodyFont).height();
    return { row.geometry.textX - row.geometry.codePadding - checkboxSize - 7,
        top + row.geometry.codePadding + (lineHeight - checkboxSize) / 2, checkboxSize,
        checkboxSize };
}

std::optional<TaskCheckbox> BlockLayoutCache::taskAt(QPointF point) const
{
    for (const auto& [index, row] : m_visible) {
        const auto task = m_blocks[index].style.task;
        if (task && checkboxRect(row, m_offsets[index]).adjusted(-2, -2, 2, 2).contains(point)) {
            return task;
        }
    }
    return std::nullopt;
}

std::optional<TableHit> BlockLayoutCache::tableAt(QPointF point) const
{
    for (const auto& [index, row] : m_visible) {
        const auto local
            = point - QPointF(row.geometry.textX, m_offsets[index] + row.geometry.codePadding);
        for (const auto& cell : row.cells) {
            if (cell.rect.contains(local) && m_blocks[index].source) {
                return TableHit { m_blocks[index].source->start, cell.column, !cell.source };
            }
        }
    }
    return std::nullopt;
}

const BlockLayoutCache::Row::Cell* BlockLayoutCache::cellContaining(
    const Row& row, qsizetype source) const
{
    const auto found
        = std::find_if(row.cells.cbegin(), row.cells.cend(), [source](const auto& cell) {
              return cell.source && source >= cell.source->start && source <= cell.source->end;
          });
    return found == row.cells.cend() ? nullptr : &*found;
}

qsizetype BlockLayoutCache::footnoteAt(QPointF point) const
{
    for (const auto& [index, row] : m_visible) {
        const auto top = m_offsets[index] + row.geometry.codePadding;
        if (!row.layout || point.y() < top || point.y() >= top + row.bodyHeight) {
            continue;
        }
        for (const auto& span : m_blocks[index].spans) {
            if (span.footnoteTarget < 0) {
                continue;
            }
            auto offset = static_cast<int>(span.start);
            const auto preeditAt = preeditOffset(index);
            if (preeditAt >= 0 && span.start >= preeditAt) {
                offset += static_cast<int>(m_preedit.text.size());
            }
            const auto line = row.layout->lineForTextPosition(offset);
            if (line.isValid() && point.y() >= top + line.y()
                && point.y() <= top + line.y() + line.height()) {
                const auto x1 = row.geometry.textX + line.cursorToX(offset);
                const auto x2
                    = row.geometry.textX + line.cursorToX(offset + static_cast<int>(span.length));
                if (point.x() >= qMin(x1, x2) && point.x() <= qMax(x1, x2)) {
                    return span.footnoteTarget;
                }
            }
        }
    }
    return -1;
}

qsizetype BlockLayoutCache::blockIndex(qsizetype source) const
{
    auto index = firstBlockEndingAt(source);
    while (index + 1 < m_blocks.size() && m_blocks[index].source->end == source
        && m_blocks[index + 1].source && m_blocks[index + 1].source->start == source) {
        ++index;
    }
    return qMin(index, m_blocks.size() - 1);
}

qsizetype BlockLayoutCache::firstBlockEndingAt(qsizetype source) const
{
    const auto startsBefore
        = [source](const auto& block) { return !block.source || block.source->end < source; };
    const auto first = m_ordered
        ? std::partition_point(m_blocks.cbegin(), m_blocks.cend(), startsBefore)
        : std::find_if_not(m_blocks.cbegin(), m_blocks.cend(), startsBefore);
    return first - m_blocks.cbegin();
}

void BlockLayoutCache::updateOffsets(qsizetype first)
{
    for (auto i = first; i < m_blocks.size(); ++i) {
        m_offsets[i + 1] = m_offsets[i] + m_heights[i];
    }
}

int BlockLayoutCache::preeditOffset(qsizetype index) const
{
    if (m_preedit.text.isEmpty() || index != blockIndex(m_preedit.position)) {
        return -1;
    }
    return static_cast<int>(DisplayMapper::toDisplay(m_blocks[index], m_preedit.position));
}

qreal BlockLayoutCache::caretBlockTop(qsizetype source) const
{
    const auto index = blockIndex(source);
    return index >= 0 ? m_offsets[index] : 0;
}

QRectF BlockLayoutCache::caretRect(qsizetype source, bool composition) const
{
    const auto index = blockIndex(source);
    const auto found = m_visible.find(index);
    if (found == m_visible.end()) {
        return { };
    }
    const auto& row = found->second;
    if (const auto* cell = cellContaining(row, source)) {
        const auto& display = m_blocks[index].table->rows[cell->row][cell->column];
        auto offset = static_cast<int>(DisplayMapper::toDisplay(display, source));
        if (cell->preeditAt >= 0) {
            if (composition && source == m_preedit.position) {
                offset += m_preedit.cursor;
            } else if (offset > cell->preeditAt) {
                offset += static_cast<int>(m_preedit.text.size());
            }
        }
        const auto padding = cellPadding(cell->rect.width());
        const auto line = cell->layout->lineForTextPosition(offset);
        const auto origin = cell->rect.topLeft()
            + QPointF(row.geometry.textX + padding,
                m_offsets[index] + row.geometry.codePadding + padding);
        if (line.isValid()) {
            return { origin.x() + line.cursorToX(offset), origin.y() + line.y(), 1, line.height() };
        }
        return { origin, QSizeF(1, QFontMetricsF(fontFor(m_blocks[index].style)).height()) };
    }
    auto offset = static_cast<int>(DisplayMapper::toDisplay(m_blocks[index], source));
    const auto preeditAt = preeditOffset(index);
    if (preeditAt >= 0) {
        if (composition && source == m_preedit.position) {
            offset += m_preedit.cursor;
        } else if (offset > preeditAt) {
            offset += static_cast<int>(m_preedit.text.size());
        }
    }
    const auto line = row.layout ? row.layout->lineForTextPosition(offset) : QTextLine();
    const auto top = m_offsets[index] + row.geometry.codePadding;
    if (!line.isValid()) {
        return { row.geometry.textX, top, 1, row.bodyHeight };
    }
    return { row.geometry.textX + line.cursorToX(offset), top + line.y(), 1, line.height() };
}

qsizetype BlockLayoutCache::hitTest(QPointF point, Boundary affinity) const
{
    if (m_blocks.isEmpty()) {
        return 0;
    }
    if (point.y() >= m_offsets.constLast() && m_blocks.constLast().source) {
        return m_blocks.constLast().source->end;
    }
    const auto index = qBound<qsizetype>(0,
        std::upper_bound(m_offsets.cbegin(), m_offsets.cend(), point.y()) - m_offsets.cbegin() - 1,
        m_blocks.size() - 1);
    const auto found = m_visible.find(index);
    const auto& block = m_blocks[index];
    const auto temporary = found == m_visible.end() ? std::optional(layout(index)) : std::nullopt;
    const auto& row = temporary ? *temporary : found->second;
    if (block.style.kind == BlockKind::Image && block.source) {
        const auto width = row.image.isNull()
            ? row.geometry.textWidth
            : imageSize(row.image, row.geometry.textWidth).width();
        return point.x() < row.geometry.textX + width / 2 ? block.source->start : block.source->end;
    }
    if (!row.cells.empty()) {
        const auto local
            = point - QPointF(row.geometry.textX, m_offsets[index] + row.geometry.codePadding);
        for (const auto& cell : row.cells) {
            if (cell.source && cell.rect.contains(local)) {
                const auto& display = block.table->rows[cell.row][cell.column];
                const auto inCell = local - cell.rect.topLeft();
                const auto padding = cellPadding(cell.rect.width());
                if (cell.layout->lineCount() == 0) {
                    return cell.source->start;
                }
                auto line = cell.layout->lineAt(0);
                for (int i = 1; i < cell.layout->lineCount()
                    && inCell.y() - padding >= line.y() + line.height();
                    ++i) {
                    line = cell.layout->lineAt(i);
                }
                auto offset = line.xToCursor(inCell.x() - padding);
                if (cell.preeditAt >= 0 && offset > cell.preeditAt) {
                    offset = qMax(cell.preeditAt, offset - static_cast<int>(m_preedit.text.size()));
                }
                return qBound(cell.source->start,
                    DisplayMapper::toSource(display, offset, affinity), cell.source->end);
            }
        }
    }
    if (!row.layout || row.layout->lineCount() == 0) {
        return block.source ? block.source->start : 0;
    }
    const auto y = point.y() - m_offsets[index] - row.geometry.codePadding;
    auto line = row.layout->lineAt(0);
    for (int i = 1; i < row.layout->lineCount() && y >= line.y() + line.height(); ++i) {
        line = row.layout->lineAt(i);
    }
    auto offset = line.xToCursor(point.x() - row.geometry.textX);
    const auto preeditAt = preeditOffset(index);
    if (preeditAt >= 0 && offset > preeditAt) {
        offset = qMax(preeditAt, offset - static_cast<int>(m_preedit.text.size()));
    }
    return DisplayMapper::toSource(block, offset, affinity);
}

qsizetype BlockLayoutCache::step(qsizetype source, int direction, bool word) const
{
    const auto index = blockIndex(source);
    if (index < 0) {
        return source;
    }
    const auto& block = m_blocks[index];
    const auto found = m_visible.find(index);
    const auto temporary = found == m_visible.end() ? std::optional(layout(index)) : std::nullopt;
    const auto& row = temporary ? *temporary : found->second;
    if (const auto* cell = cellContaining(row, source)) {
        const auto& display = block.table->rows[cell->row][cell->column];
        const auto offset = static_cast<int>(DisplayMapper::toDisplay(display, source));
        const auto mode = word ? QTextLayout::SkipWords : QTextLayout::SkipCharacters;
        const auto next = direction < 0 ? cell->layout->previousCursorPosition(offset, mode)
                                        : cell->layout->nextCursorPosition(offset, mode);
        if (next != offset) {
            return DisplayMapper::toSource(
                display, next, direction < 0 ? Boundary::Before : Boundary::After);
        }
        auto neighbor = cell - row.cells.data() + direction;
        if (neighbor >= 0 && static_cast<size_t>(neighbor) < row.cells.size()) {
            if (const auto target = row.cells[static_cast<size_t>(neighbor)].source) {
                return direction < 0 ? target->end : target->start;
            }
        }
    }
    if (row.layout) {
        const auto offset = static_cast<int>(DisplayMapper::toDisplay(block, source));
        const auto advance = [&](int position) {
            if (word) {
                return direction < 0
                    ? row.layout->previousCursorPosition(position, QTextLayout::SkipWords)
                    : row.layout->nextCursorPosition(position, QTextLayout::SkipWords);
            }
            return direction < 0 ? row.layout->leftCursorPosition(position)
                                 : row.layout->rightCursorPosition(position);
        };
        for (auto current = offset;;) {
            const auto next = advance(current);
            if (next == current) {
                break;
            }
            const auto mapped = DisplayMapper::toSource(
                block, next, direction < 0 ? Boundary::Before : Boundary::After);
            if (mapped != source) {
                return mapped;
            }
            current = next;
        }
    }
    if (block.source && !row.layout) {
        // Blocks without text, such as rules, step over their whole source. Text blocks end
        // where their text does: their source can end in hidden syntax such as a code fence.
        const auto edge = direction < 0 ? block.source->start : block.source->end;
        if ((direction < 0 && edge < source) || (direction > 0 && edge > source)) {
            return edge;
        }
    }
    const auto adjacent = index + direction;
    if (adjacent >= 0 && adjacent < m_blocks.size()) {
        const auto& next = m_blocks[adjacent];
        return DisplayMapper::toSource(next, direction < 0 ? next.text.size() : 0,
            direction < 0 ? Boundary::Before : Boundary::After);
    }
    return source;
}

qsizetype BlockLayoutCache::lineEdge(qsizetype source, bool end) const
{
    const auto index = blockIndex(source);
    if (index < 0) {
        return source;
    }
    const auto& block = m_blocks[index];
    const auto found = m_visible.find(index);
    const auto temporary = found == m_visible.end() ? std::optional(layout(index)) : std::nullopt;
    const auto& row = temporary ? *temporary : found->second;
    if (const auto* cell = cellContaining(row, source)) {
        return end ? cell->source->end : cell->source->start;
    }
    auto offset = end ? block.text.size() : 0;
    if (row.layout) {
        const auto line = row.layout->lineForTextPosition(
            static_cast<int>(DisplayMapper::toDisplay(block, source)));
        if (line.isValid()) {
            offset = line.textStart() + (end ? line.textLength() : 0);
            if (end && offset > line.textStart()
                && block.text[offset - 1] == QChar::LineSeparator) {
                --offset;
            }
        }
    }
    return DisplayMapper::toSource(block, offset, end ? Boundary::Before : Boundary::After);
}

qsizetype BlockLayoutCache::vertical(qsizetype source, qreal x, int direction) const
{
    const auto index = blockIndex(source);
    if (index < 0) {
        return source;
    }
    const auto offset = static_cast<int>(DisplayMapper::toDisplay(m_blocks[index], source));
    const auto found = m_visible.find(index);
    const auto temporary = found == m_visible.end() ? std::optional(layout(index)) : std::nullopt;
    const auto& row = temporary ? *temporary : found->second;
    if (row.layout) {
        const auto line = row.layout->lineForTextPosition(offset);
        if (line.isValid()) {
            const auto lineIndex = line.lineNumber() + direction;
            if (lineIndex >= 0 && lineIndex < row.layout->lineCount()) {
                const auto target = row.layout->lineAt(lineIndex);
                return DisplayMapper::toSource(
                    m_blocks[index], target.xToCursor(x - row.geometry.textX), Boundary::After);
            }
        }
    }
    const auto adjacent = index + direction;
    if (adjacent < 0 || adjacent >= m_blocks.size()) {
        return source;
    }
    const auto nextFound = m_visible.find(adjacent);
    const auto nextTemporary
        = nextFound == m_visible.end() ? std::optional(layout(adjacent)) : std::nullopt;
    const auto& next = nextTemporary ? *nextTemporary : nextFound->second;
    const auto& block = m_blocks[adjacent];
    if (next.layout && next.layout->lineCount() > 0) {
        const auto line = next.layout->lineAt(direction < 0 ? next.layout->lineCount() - 1 : 0);
        return DisplayMapper::toSource(
            block, line.xToCursor(x - next.geometry.textX), Boundary::After);
    }
    return block.source ? block.source->start : source;
}

std::optional<SourceRange> BlockLayoutCache::characterRange(qsizetype source, bool backward) const
{
    const auto index = blockIndex(source);
    if (index < 0) {
        return std::nullopt;
    }
    const auto& block = m_blocks[index];
    if (block.source
        && (block.style.kind == BlockKind::Image || block.style.kind == BlockKind::ThematicBreak)) {
        return (backward ? source > block.source->start : source < block.source->end)
            ? block.source
            : std::nullopt;
    }
    const auto found = m_visible.find(index);
    const auto temporary = found == m_visible.end() ? std::optional(layout(index)) : std::nullopt;
    const auto& row = temporary ? *temporary : found->second;
    const auto mappedRange = [source, backward](const auto& display,
                                 const QTextLayout& text) -> std::optional<SourceRange> {
        const auto offset = static_cast<int>(DisplayMapper::toDisplay(display, source));
        for (auto current = offset;;) {
            const auto other = backward ? text.previousCursorPosition(current)
                                        : text.nextCursorPosition(current);
            if (other == current) {
                return std::nullopt;
            }
            const auto start
                = DisplayMapper::toSource(display, qMin(offset, other), Boundary::After);
            const auto end
                = DisplayMapper::toSource(display, qMax(offset, other), Boundary::Before);
            if (start < end) {
                return SourceRange { start, end };
            }
            current = other;
        }
    };
    if (const auto* cell = cellContaining(row, source)) {
        return mappedRange(block.table->rows[cell->row][cell->column], *cell->layout);
    }
    return row.layout ? mappedRange(block, *row.layout) : std::nullopt;
}

std::optional<SourceRange> BlockLayoutCache::sourceBlockRange(qsizetype source) const
{
    const auto index = blockIndex(source);
    if (index >= 0) {
        return m_blocks[index].source;
    }
    return std::nullopt;
}

} // namespace mdedit
