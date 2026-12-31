// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "spectrum_analyzer.hpp"
#include "band_plan.hpp"
#include "bookmarks.hpp"
#include <QWidget>
#include <optional>
#include <utility>

namespace qw {
class SpectrumWidget final : public QWidget {
    Q_OBJECT
public:
    enum class CenterResult { Centered, NoSignal, OutsideSampledBand, EntireBandView };
    explicit SpectrumWidget(QWidget* parent=nullptr);
    void setFrame(std::shared_ptr<const SpectrumFrame> frame);
    void setReceiveFrequency(std::optional<double> hz);
    void setReceivePassband(DemodMode mode,double bandwidthHz,EcssSideband sideband=EcssSideband::Both,double ssbLowCut=ssbLowCutHz);
    void setPassbandEditingEnabled(bool enabled) { passbandEditingEnabled_=enabled; }
    std::optional<std::pair<double,double>> receivePassband() const;
    void setZoomFactor(int factor);
    void setBandView(std::optional<std::pair<double,double>> range);
    void setBandPlans(BandPlans bands);
    void setActiveBandId(const QString& id);
    struct FrequencyTick { double hz; QRectF rect; QString label; bool receive; };
    QVector<FrequencyTick> frequencyTicks() const;
    void setBookmarks(QVector<Bookmark> bookmarks);
    void setBookmarksVisible(bool visible);
    bool bandViewActive() const noexcept {return bandView_.has_value();}
    std::optional<std::pair<double,double>> visibleBand() const;
    std::shared_ptr<const SpectrumFrame> frame() const { return frame_; }
    QRectF plotRect() const;
    std::pair<int,int> levelRange() const noexcept { return {levelLow_,levelHigh_}; }
    void setLevelRange(int low,int high);
    void resetLevelRange() { setLevelRange(-120,0); }
    std::optional<qint64> pointerFrequency() const;
    void zoomAtX(double x,int delta);
    void panByPixels(double dx);
    void tuneAtX(double x);
    CenterResult centerViewOnReceive();
signals:
    void zoomChanged(int factor);
    void frequencySelected(double hz);
    void viewChanged();
    void frameChanged();
    void bookmarkSelected(int index);
    void passbandEdited(int bandwidthHz,int ssbLowCutHz);
protected:
    bool event(QEvent* event) override;
    void paintEvent(QPaintEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
private:
    int bandStripHeight() const;
    void clampView();
    void centerOnReceive();
    struct BookmarkLabel { QRectF rect; QVector<int> indexes; };
    QVector<BookmarkLabel> bookmarkLabels() const;
    std::shared_ptr<const SpectrumFrame> frame_;
    std::optional<double> receiveHz_,viewCenter_;
    std::optional<std::pair<double,double>> passbandOffsets_;
    DemodMode passbandMode_=DemodMode::AM;
    EcssSideband passbandSideband_=EcssSideband::Both;
    double passbandWidth_=0,passbandLowCut_=ssbLowCutHz;
    bool passbandEditingEnabled_=true;
    int draggedEdge_=0,previewWidth_=0,previewLowCut_=0;
    std::optional<std::pair<double,double>> bandView_;
    BandPlans bands_;
    QString activeBandId_;
    QVector<Bookmark> bookmarks_;
    bool bookmarksVisible_=true;
    int zoom_=1;
    int levelLow_=-120,levelHigh_=0;
    std::optional<QPointF> pressPos_;
    std::optional<QPointF> pointerPos_;
    std::optional<std::pair<double,double>> pressBand_;
    double dragX_=0;
    bool dragged_=false;
};
}
