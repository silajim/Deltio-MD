#pragma once

#include "DisplayMapper.h"

#include <QFont>
#include <QHash>
#include <QImage>
#include <QPalette>
#include <QTextLayout>

#include <map>
#include <memory>
#include <vector>

namespace mdedit {

struct Preedit {
    QString text;
    qsizetype position = 0;
    int cursor = 0;
    bool cursorVisible = true;
    QList<QTextLayout::FormatRange> formats;
};

struct TableHit {
    qsizetype rowStart;
    qsizetype column;
    bool missing;
};

class BlockLayoutCache {
public:
    BlockLayoutCache();

    void setBlocks(QList<DisplayBlock> blocks, bool sourceMode, Preedit preedit = { });
    void setRegion(DisplayRegion region);
    void setPreedit(Preedit preedit);
    void shiftSource(SourceEdit edit);
    void setWidth(qreal width);
    void setPalette(const QPalette& palette);
    void setImage(const QString& source, const QImage& image);
    void clearImages();
    [[nodiscard]] QStringList visibleImages() const;
    // A cap of zero uses the available width inside the page margins.
    [[nodiscard]] int maximumPageWidth() const { return m_maximumPageWidth; }
    void setMaximumPageWidth(int maximumWidth);
    [[nodiscard]] qreal updateViewport(qreal requestedY, qreal height);
    [[nodiscard]] qreal contentHeight() const;
    void paint(QPainter& painter, qreal contentY, SourceRange selection = { }) const;

    [[nodiscard]] qsizetype hitTest(QPointF point, Boundary affinity = Boundary::After) const;
    [[nodiscard]] QRectF caretRect(qsizetype source, bool composition = true) const;
    [[nodiscard]] qreal caretBlockTop(qsizetype source) const;
    [[nodiscard]] qsizetype step(qsizetype source, int direction, bool word = false) const;
    [[nodiscard]] qsizetype lineEdge(qsizetype source, bool end) const;
    [[nodiscard]] qsizetype vertical(qsizetype source, qreal x, int direction) const;
    [[nodiscard]] std::optional<SourceRange> characterRange(qsizetype source, bool backward) const;
    [[nodiscard]] std::optional<SourceRange> sourceBlockRange(qsizetype source) const;
    [[nodiscard]] std::optional<TaskCheckbox> taskAt(QPointF point) const;
    [[nodiscard]] std::optional<TableHit> tableAt(QPointF point) const;
    [[nodiscard]] qsizetype footnoteAt(QPointF point) const;

private:
    struct Geometry {
        qreal textX;
        qreal textWidth;
        qreal quoteStep;
        qreal codePadding;
        qreal spacing;
    };

    struct Row {
        std::unique_ptr<QTextLayout> layout;
        Geometry geometry;
        qreal bodyHeight;
        QImage image { };
        struct Cell {
            std::unique_ptr<QTextLayout> layout;
            QRectF rect;
            std::optional<SourceRange> source;
            bool header;
            qsizetype row;
            qsizetype column;
            int preeditAt;
        };
        std::vector<Cell> cells { };
    };

    void invalidate();
    [[nodiscard]] qreal pageWidth() const;
    [[nodiscard]] QFont fontFor(const BlockStyle& style) const;
    [[nodiscard]] Geometry geometryFor(const BlockStyle& style) const;
    [[nodiscard]] qreal estimateHeight(const DisplayBlock& block) const;
    [[nodiscard]] Row layout(qsizetype index) const;
    [[nodiscard]] Row tableLayout(const DisplayTable& table, Geometry geometry, QFont font) const;
    [[nodiscard]] QList<QTextLayout::FormatRange> inlineFormats(
        const QList<DisplaySpan>& spans, int preeditAt = -1) const;
    [[nodiscard]] QRectF checkboxRect(const Row& row, qreal top) const;
    [[nodiscard]] const Row::Cell* cellContaining(const Row& row, qsizetype source) const;
    [[nodiscard]] qsizetype blockIndex(qsizetype source) const;
    [[nodiscard]] qsizetype firstBlockEndingAt(qsizetype source) const;
    void updateOffsets(qsizetype first);
    [[nodiscard]] int preeditOffset(qsizetype index) const;

    QList<DisplayBlock> m_blocks;
    QList<qreal> m_offsets;
    QList<qreal> m_heights;
    // Whether m_heights holds a laid-out height rather than an estimate.
    QList<bool> m_measured;
    std::map<qsizetype, Row> m_visible;
    QHash<QString, QImage> m_images;
    QFont m_bodyFont;
    QFont m_codeFont;
    QPalette m_palette;
    Preedit m_preedit;
    qreal m_width = 1;
    int m_maximumPageWidth = 760;
    bool m_sourceMode = false;
    bool m_ordered = true;
};

} // namespace mdedit
