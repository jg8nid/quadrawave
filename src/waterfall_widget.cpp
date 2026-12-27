// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "waterfall_widget.hpp"
#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace qw {
namespace {
constexpr std::size_t historyBudget=64*1024*1024;
constexpr std::size_t maxHistoryBudget=256*1024*1024;
constexpr std::size_t preferredRows=600;
constexpr int encodingFloor=-150;
QRgb interpolate(QRgb a,QRgb b,double t) {
    const auto mix=[t](int x,int y){return qRound(x+(y-x)*t);};
    return qRgb(mix(qRed(a),qRed(b)),mix(qGreen(a),qGreen(b)),mix(qBlue(a),qBlue(b)));
}
template<std::size_t N> QRgb ramp(const std::array<QRgb,N>& stops,double t) {
    const double at=std::clamp(t,0.,1.)*static_cast<double>(N-1);
    const auto i=std::min(static_cast<std::size_t>(at),N-2);
    return interpolate(stops[i],stops[i+1],at-static_cast<double>(i));
}
}
WaterfallWidget::WaterfallWidget(SpectrumWidget* spectrum,QWidget* parent):QWidget(parent),spectrum_(spectrum) {
    setMinimumHeight(100);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    setToolTip(tr("Click to tune; scroll to zoom; drag horizontally to pan. Newest signals are at the top."));
    updateColors();
    connect(spectrum_,&SpectrumWidget::frameChanged,this,&WaterfallWidget::appendFrame);
    connect(spectrum_,&SpectrumWidget::viewChanged,this,[this]{dirty_=true; update();});
    appendFrame();
}
QRectF WaterfallWidget::plotRect() const {
    const auto axis=spectrum_->plotRect();
    return {axis.left(),22,axis.width(),static_cast<double>(std::max(0,height()-23))};
}
std::size_t WaterfallWidget::historyCapacity(std::size_t bins,int visibleRows) noexcept {
    if(!bins)return 0;
    const auto height=static_cast<std::size_t>(std::max(1,visibleRows));
    // Avoid overflowing the byte calculation for malformed frames.
    const auto visibleBytes=height>maxHistoryBudget/bins?maxHistoryBudget:height*bins;
    const auto budget=std::max(historyBudget,visibleBytes);
    return std::max<std::size_t>(1,std::min(std::max(preferredRows,height),budget/bins));
}
std::size_t WaterfallWidget::historyCapacity() const noexcept {
    return historyCapacity(binCount_,qRound(plotRect().height()));
}
void WaterfallWidget::setLevels(int low,int high) {
    low=std::clamp(low,-150,9); high=std::clamp(high,low+1,10);
    if(low_==low && high_==high) return;
    low_=low; high_=high; updateColors(); update();
}
void WaterfallWidget::setPalette(WaterfallPalette palette) {
    if(palette_==palette) return;
    palette_=palette; updateColors(); update();
}
void WaterfallWidget::setRowsPerSecond(int rate) {
    rate=std::clamp(rate,1,15);
    if(rate==rowsPerSecond_) return;
    rowsPerSecond_=rate; nextRow_.reset();
}
void WaterfallWidget::setCollecting(bool enabled) {
    if(collecting_==enabled) return;
    collecting_=enabled; clearHistory();
    if(enabled) appendFrame();
}
void WaterfallWidget::clearHistory() {
    rows_.clear(); projection_.clear(); image_=QImage{}; binCount_=0; nextRow_.reset(); dirty_=true; update();
}
void WaterfallWidget::updateColors() {
    const std::array<QRgb,6> classic{qRgb(5,8,19),qRgb(17,32,100),qRgb(24,104,188),qRgb(25,212,205),qRgb(255,210,70),qRgb(255,255,245)};
    const std::array<QRgb,6> thermal{qRgb(7,5,16),qRgb(61,10,100),qRgb(185,30,91),qRgb(242,87,36),qRgb(255,197,66),qRgb(255,255,235)};
    colors_.clear(); colors_.reserve(256);
    for(int i=0;i<256;++i) {
        const double t=std::clamp(static_cast<double>(i+encodingFloor-low_)/(high_-low_),0.,1.);
        if(palette_==WaterfallPalette::Grayscale) {const int g=qRound(t*255); colors_.append(qRgb(g,g,g));}
        else colors_.append(palette_==WaterfallPalette::Thermal?ramp(thermal,t):ramp(classic,t));
    }
    if(!image_.isNull()) image_.setColorTable(colors_);
}
void WaterfallWidget::appendFrame() {
    const auto frame=spectrum_->frame();
    if(!collecting_ || !frame || frame->dbfs.empty() || frame->sampleRateHz<=0) {
        if(!rows_.empty() || binCount_) clearHistory();
        return;
    }
    if(binCount_!=frame->dbfs.size() || center_!=frame->centerHz || rate_!=frame->sampleRateHz || config_!=frame->config) {
        clearHistory(); center_=frame->centerHz; rate_=frame->sampleRateHz; config_=frame->config; binCount_=frame->dbfs.size();
    }
    const auto now=Clock::now();
    // The GUI polls every 16 ms; allow a small jitter tolerance to avoid
    // unintentionally halving the configured row rate.
    const auto interval=std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1./rowsPerSecond_));
    if(nextRow_ && now+std::chrono::milliseconds(4)<*nextRow_) return;
    // Keep the fractional cadence even when FFT publication is slower or
    // irregular. Never synthesize missed rows.
    nextRow_=nextRow_ && now<*nextRow_+interval?*nextRow_+interval:now+interval;
    Row row; row.time=now; row.bins.resize(binCount_);
    for(std::size_t i=0;i<binCount_;++i) {
        const float db=frame->dbfs[i];
        row.bins[i]=std::isfinite(db)?static_cast<std::uint8_t>(std::clamp(qRound(std::clamp(db,-150.f,105.f))-encodingFloor,0,255)):0;
    }
    rows_.push_front(std::move(row));
    const auto limit=historyCapacity();
    while(rows_.size()>limit) rows_.pop_back();
    if(!dirty_ && !image_.isNull()) {
        const auto stride=static_cast<std::size_t>(image_.bytesPerLine());
        auto* bits=image_.bits();
        std::memmove(bits+stride,bits,stride*static_cast<std::size_t>(image_.height()-1));
        renderRow(rows_.front(),bits);
        if(rows_.size()<static_cast<std::size_t>(image_.height())) std::memset(image_.scanLine(historyRows()),0,stride);
    } else dirty_=true;
    update();
}
void WaterfallWidget::renderRow(const Row& row,uchar* dest) const {
    for(std::size_t x=0;x<projection_.size();++x) {
        const auto [first,end]=projection_[x];
        dest[x]=*std::max_element(row.bins.data()+first,row.bins.data()+end);
    }
}
void WaterfallWidget::rebuild() {
    dirty_=false;
    const auto plot=plotRect(); const auto band=spectrum_->visibleBand();
    const int w=qRound(plot.width()),h=qRound(plot.height());
    if(w<=0 || h<=0 || !band || !binCount_ || rows_.empty()) {image_=QImage{}; return;}
    image_=QImage(w,h,QImage::Format_Indexed8);
    if(image_.isNull()) return;
    image_.setColorTable(colors_); image_.fill(0);
    projection_.resize(static_cast<std::size_t>(w));
    const double fullLo=center_-rate_/2,binHz=rate_/static_cast<double>(binCount_);
    const double firstBin=(band->first-fullLo)/binHz,step=(band->second-band->first)/(binHz*w);
    for(int x=0;x<w;++x) {
        const double a=firstBin+x*step,b=a+step;
        if(std::ceil(b)<=std::ceil(a)) {
            const auto nearest=static_cast<std::size_t>(std::clamp(std::round((a+b)/2),0.,static_cast<double>(binCount_-1)));
            projection_[static_cast<std::size_t>(x)]={nearest,nearest+1};
            continue;
        }
        const auto first=static_cast<std::size_t>(std::clamp(std::ceil(a),0.,static_cast<double>(binCount_-1)));
        const auto end=static_cast<std::size_t>(std::clamp(std::ceil(b),static_cast<double>(first+1),static_cast<double>(binCount_)));
        projection_[static_cast<std::size_t>(x)]={first,end};
    }
    for(int y=0;y<h && static_cast<std::size_t>(y)<rows_.size();++y) renderRow(rows_[static_cast<std::size_t>(y)],image_.scanLine(y));
}
void WaterfallWidget::resizeEvent(QResizeEvent* e) {dirty_=true; QWidget::resizeEvent(e);}
void WaterfallWidget::paintEvent(QPaintEvent*) {
    QPainter p(this); p.fillRect(rect(),QColor("#101820"));
    p.setPen(QColor("#c6d0d8"));
    p.drawText(QRectF(8,0,width()-16,22),Qt::AlignLeft|Qt::AlignVCenter,tr("Waterfall · dBFS/bin"));
    const auto plot=plotRect();
    if(plot.width()<10 || plot.height()<10) return;
    if(dirty_) rebuild();
    if(image_.isNull()) {p.drawText(plot,Qt::AlignCenter,tr("Waiting for IQ waterfall")); return;}
    const auto count=std::min(historyRows(),image_.height());
    // If even the memory ceiling cannot hold one full row per screen pixel,
    // fill the plot with the retained history instead of leaving a dead area.
    const bool stretch=count>0 && count<image_.height() && rows_.size()>=historyCapacity();
    if(stretch)
        p.drawImage(plot,image_,QRectF(0,0,image_.width(),count));
    else p.drawImage(plot.topLeft(),image_);
    p.setPen(QColor("#72828f")); p.drawRect(plot.adjusted(-1,-1,0,0));
    // Left axis is elapsed time relative to the newest acquired row, not
    // an assumed constant line rate (FFT publication can be slower).
    const int displayRows=stretch?image_.height():count;
    const int step=std::max(35,fontMetrics().height()*2);
    for(int y=0;y<displayRows;y+=step) {
        const auto row=stretch?static_cast<std::size_t>(y)*static_cast<std::size_t>(count)/static_cast<std::size_t>(displayRows):static_cast<std::size_t>(y);
        const auto seconds=std::chrono::duration<double>(rows_.front().time-rows_[row].time).count();
        p.setPen(QColor("#aebcc7"));
        p.drawText(QRectF(0,plot.top()+y,plot.left()-4,fontMetrics().height()),Qt::AlignRight|Qt::AlignTop,QString::number(seconds,'f',1)+QStringLiteral("s"));
    }
}
void WaterfallWidget::wheelEvent(QWheelEvent* e) {
    if(!spectrum_->visibleBand() || !plotRect().contains(e->position()) || !e->angleDelta().y()) {e->ignore(); return;}
    spectrum_->zoomAtX(e->position().x(),e->angleDelta().y()); e->accept();
}
void WaterfallWidget::mousePressEvent(QMouseEvent* e) {
    if(e->button()==Qt::LeftButton && spectrum_->visibleBand() && plotRect().contains(e->position())) {
        press_=e->position(); pressBand_=spectrum_->visibleBand(); dragX_=e->position().x(); dragged_=false; e->accept(); return;
    }
    QWidget::mousePressEvent(e);
}
void WaterfallWidget::mouseMoveEvent(QMouseEvent* e) {
    if(!press_) {QWidget::mouseMoveEvent(e); return;}
    if(!dragged_ && (e->position()-*press_).manhattanLength()>=QApplication::startDragDistance()) dragged_=true;
    if(dragged_) {spectrum_->panByPixels(e->position().x()-dragX_); dragX_=e->position().x();}
    e->accept();
}
void WaterfallWidget::mouseReleaseEvent(QMouseEvent* e) {
    if(e->button()!=Qt::LeftButton || !press_) {QWidget::mouseReleaseEvent(e); return;}
    const bool click=!dragged_ && (e->position()-*press_).manhattanLength()<QApplication::startDragDistance() &&
        pressBand_==spectrum_->visibleBand() && plotRect().contains(e->position());
    press_.reset(); pressBand_.reset(); dragged_=false;
    if(click) spectrum_->tuneAtX(e->position().x());
    e->accept();
}
}
