// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "spectrum_widget.hpp"
#include <QImage>
#include <chrono>
#include <deque>
#include <cstdint>
#include <vector>

namespace qw {
enum class WaterfallPalette { Classic, Thermal, Grayscale };
class WaterfallWidget final : public QWidget {
    Q_OBJECT
public:
    explicit WaterfallWidget(SpectrumWidget* spectrum,QWidget* parent=nullptr);
    void setLevels(int low,int high);
    void setPalette(WaterfallPalette palette);
    void setRowsPerSecond(int rate);
    void setCollecting(bool enabled);
    int historyRows() const noexcept { return static_cast<int>(rows_.size()); }
    static std::size_t historyCapacity(std::size_t bins,int visibleRows) noexcept;
    QRectF plotRect() const;
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
private:
    using Clock=std::chrono::steady_clock;
    struct Row { std::vector<std::uint8_t> bins; Clock::time_point time; };
    using Range=std::pair<std::size_t,std::size_t>;
    void appendFrame();
    void clearHistory();
    void rebuild();
    void renderRow(const Row& row,uchar* dest) const;
    void updateColors();
    std::size_t historyCapacity() const noexcept;
    SpectrumWidget* spectrum_;
    std::deque<Row> rows_;
    std::vector<Range> projection_;
    QImage image_;
    QList<QRgb> colors_;
    std::optional<Clock::time_point> nextRow_;
    std::optional<QPointF> press_;
    std::optional<std::pair<double,double>> pressBand_;
    double center_=0,rate_=0,dragX_=0;
    SpectrumConfig config_{};
    std::size_t binCount_=0;
    int low_=-100,high_=-35,rowsPerSecond_=15;
    WaterfallPalette palette_=WaterfallPalette::Classic;
    bool dirty_=true,collecting_=true,dragged_=false;
};
}
