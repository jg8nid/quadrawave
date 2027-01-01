// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "spectrum_widget.hpp"
#include <QPainter>
#include <QApplication>
#include <QPainterPath>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QHelpEvent>
#include <QToolTip>
#include <QMenu>
#include <QContextMenuEvent>
#include <QInputDialog>
#include <QSettings>
#include <QLocale>
#include <algorithm>
#include <cmath>

namespace qw {
SpectrumWidget::SpectrumWidget(QWidget* parent):QWidget(parent) {
    setMinimumHeight(180);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    setMouseTracking(true);
    setToolTip(tr("Click to tune; scroll to zoom; drag to pan or drag a passband edge to change the filter. Right-click the level axis to adjust its range."));
    QSettings settings;
    const int low=settings.value(QStringLiteral("fft/levelLow"),-120).toInt();
    const int high=settings.value(QStringLiteral("fft/levelHigh"),0).toInt();
    if(low>=-200 && high<=20 && low<high) {levelLow_=low;levelHigh_=high;}
}
void SpectrumWidget::setLevelRange(int low,int high) {
    if(low< -200 || high>20 || low>=high)return;
    levelLow_=low;levelHigh_=high;
    QSettings settings;settings.setValue(QStringLiteral("fft/levelLow"),low);settings.setValue(QStringLiteral("fft/levelHigh"),high);
    update();
}
void SpectrumWidget::contextMenuEvent(QContextMenuEvent* event) {
    const auto plot=plotRect();
    if(event->pos().x()>=plot.left() || event->pos().y()<plot.top() || event->pos().y()>plot.bottom()) {event->ignore();return;}
    QMenu menu(this);
    auto* maxAction=menu.addAction(tr("Set maximum level…"));maxAction->setObjectName(QStringLiteral("spectrumLevelMaximum"));
    auto* minAction=menu.addAction(tr("Set minimum level…"));minAction->setObjectName(QStringLiteral("spectrumLevelMinimum"));
    menu.addSeparator();auto* resetAction=menu.addAction(tr("Reset level range"));resetAction->setObjectName(QStringLiteral("spectrumLevelReset"));
    const auto* chosen=menu.exec(event->globalPos());
    if(chosen==resetAction)resetLevelRange();
    else if(chosen==minAction || chosen==maxAction) {
        const bool minimum=chosen==minAction;bool ok=false;
        const int value=QInputDialog::getInt(this,tr("Spectrum level range"),tr("Level (dBFS/bin):"),minimum?levelLow_:levelHigh_,minimum?-200:levelLow_+1,minimum?levelHigh_-1:20,1,&ok);
        if(ok)setLevelRange(minimum?value:levelLow_,minimum?levelHigh_:value);
    }
    event->accept();
}
QRectF SpectrumWidget::plotRect() const {
    const auto fm=fontMetrics();
    const auto left=fm.horizontalAdvance(QStringLiteral("-120"))+14;
    return QRectF(left,22,width()-left-12,height()-22-fm.height()*2-6-bandStripHeight());
}
int SpectrumWidget::bandStripHeight() const {return bands_.isEmpty()?0:fontMetrics().height()+4;}
void SpectrumWidget::setBandPlans(BandPlans bands) {bands_=std::move(bands);update();}
void SpectrumWidget::setActiveBandId(const QString& id) {
    if(activeBandId_==id) return;
    activeBandId_=id;update();
}
QVector<SpectrumWidget::FrequencyTick> SpectrumWidget::frequencyTicks() const {
    QVector<FrequencyTick> ticks;
    const auto visible=visibleBand();
    const auto plot=plotRect();
    if(!visible || plot.width()<10 || plot.height()<10) return ticks;
    const auto [lo,hi]=*visible;
    const double span=hi-lo;
    if(!std::isfinite(lo) || !std::isfinite(hi) || span<=0) return ticks;

    // Use the same selected band as the tuning controls, including explicit
    // selections in overlapping band plans. Otherwise use whole kHz ticks.
    const BandPlan* active=nullptr;
    if(receiveHz_ && std::isfinite(*receiveHz_) && *receiveHz_>=0 && *receiveHz_<=maxBandHz) {
        const auto hz=std::llround(*receiveHz_);
        const auto chosen=std::find_if(bands_.begin(),bands_.end(),[&](const BandPlan& b){return b.id==activeBandId_ && b.contains(hz);});
        active=chosen!=bands_.end()?&*chosen:bandAt(bands_,hz);
    }
    const bool channelGrid=active && active->stepHz>=5000;
    const qint64 base=channelGrid?active->stepHz:1000;
    const qint64 origin=channelGrid?active->originHz%base:0;
    // Integer-kHz steps need just three MHz decimals. Fractional-kHz
    // channel grids (e.g. 12.5 kHz or an offset origin) need extra digits.
    int decimals=3;
    for(qint64 unit=1000;unit>1 && (base%unit || origin%unit);unit/=10) ++decimals;
    const auto text=[&](double hz){return QString::number(hz/1e6,'f',decimals);};
    const auto fm=fontMetrics();
    const double top=plot.bottom()+bandStripHeight()+2;
    constexpr double gap=8;
    const auto add=[&](double hz,bool receive) {
        if(hz<lo || hz>hi) return;
        const QString label=text(hz);
        const double w=fm.horizontalAdvance(label)+2.;
        if(w>width()) return;
        const double px=plot.left()+(hz-lo)/span*plot.width();
        const QRectF rect(std::clamp(px-w/2,0.,width()-w),top,w,fm.height());
        for(const auto& tick:ticks)
            if(tick.rect.adjusted(-gap,0,gap,0).intersects(rect)) return;
        ticks.append({hz,rect,label,receive});
    };
    const bool rxVisible=receiveHz_ && *receiveHz_>=lo && *receiveHz_<=hi;
    const double baseHz=static_cast<double>(base), originHz=static_cast<double>(origin);
    // Preserve the channel raster for coarse steps; otherwise anchor the
    // axis at the whole kHz at or immediately below the receive frequency.
    // The separate carrier marker remains exact.
    double anchor=originHz;
    if(rxVisible) {
        const double index=(*receiveHz_-originHz)/baseHz;
        anchor+= (channelGrid?std::round(index):std::floor(index))*baseHz;
    }
    if(rxVisible) add(anchor,true);

    // Choose a readable 1/2/5 multiple of the base step and keep grid lines
    // aligned with their labels, rather than spacing labels at arbitrary Hz.
    const double labelWidth=std::max(fm.horizontalAdvance(text(lo)),fm.horizontalAdvance(text(hi)))+2.+gap;
    const double ideal=std::max(1.,span/plot.width()*labelWidth/baseHz);
    const double magnitude=std::pow(10.,std::floor(std::log10(ideal)));
    const double normalized=ideal/magnitude;
    const double interval=baseHz*magnitude*(normalized<=1?1:normalized<=2?2:normalized<=5?5:10);
    // Keep the major grid anchored to the selected base tick, skipping
    // labels that would overlap (including at the edges of the widget).
    const double first=std::ceil((lo-anchor)/interval);
    const double last=std::floor((hi-anchor)/interval);
    for(double i=first;i<=last;++i) add(anchor+i*interval,false);
    std::sort(ticks.begin(),ticks.end(),[](const FrequencyTick& a,const FrequencyTick& b){return a.hz<b.hz;});
    return ticks;
}
void SpectrumWidget::setBookmarks(QVector<Bookmark> bookmarks) {bookmarks_=std::move(bookmarks);update();}
void SpectrumWidget::setBookmarksVisible(bool visible) {bookmarksVisible_=visible;update();}
QVector<SpectrumWidget::BookmarkLabel> SpectrumWidget::bookmarkLabels() const {
    QVector<BookmarkLabel> labels;
    const auto band=visibleBand();const auto plot=plotRect();
    if(!bookmarksVisible_ || !band || plot.width()<30) return labels;
    QVector<int> order;
    for(int i=0;i<bookmarks_.size();++i) {
        const auto frequency=static_cast<double>(bookmarks_[i].frequency);
        if(frequency>=band->first && frequency<=band->second) order.append(i);
    }
    std::stable_sort(order.begin(),order.end(),[&](int a,int b){return bookmarks_[a].frequency<bookmarks_[b].frequency;});
    for(int i:order) {
        const double x=plot.left()+(static_cast<double>(bookmarks_[i].frequency)-band->first)/(band->second-band->first)*plot.width();
        const double w=std::min(plot.width(),std::max(42.,static_cast<double>(fontMetrics().horizontalAdvance(bookmarks_[i].name)+12)));
        QRectF rect(std::clamp(x-w/2,plot.left(),plot.right()-w),plot.top(),w,fontMetrics().height()+4);
        if(!labels.isEmpty() && labels.last().rect.adjusted(-3,0,3,0).intersects(rect)) labels.last().indexes.append(i);
        else labels.append({rect,{i}});
    }
    return labels;
}
bool SpectrumWidget::event(QEvent* event) {
    if(event->type()==QEvent::ToolTip) {
        auto* help=static_cast<QHelpEvent*>(event);
        for(const auto& label:bookmarkLabels()) if(label.rect.contains(help->pos())) {
            QStringList details;for(int i:label.indexes) details.append(bookmarks_[i].name+QStringLiteral("\n")+bookmarkDetails(bookmarks_[i]));
            QToolTip::showText(help->globalPos(),details.join(QStringLiteral("\n\n")),this);return true;
        }
    }
    if(event->type()==QEvent::ToolTip && !bands_.isEmpty()) {
        auto* help=static_cast<QHelpEvent*>(event);const auto plot=plotRect();const auto visible=visibleBand();
        const QRectF strip(plot.left(),plot.bottom(),plot.width(),bandStripHeight());
        if(visible && strip.contains(help->pos())) {
            const auto hz=visible->first+(help->pos().x()-plot.left())/plot.width()*(visible->second-visible->first);
            if(const auto* b=bandAt(bands_,static_cast<qint64>(std::llround(hz)))) {
                QToolTip::showText(help->globalPos(),tr("%1\n%2 – %3 Hz\nStep: %4 Hz · Origin: %5 Hz").arg(b->name).arg(b->lowHz).arg(b->highHz).arg(b->stepHz).arg(b->originHz),this);return true;
            }
        }
    }
    return QWidget::event(event);
}
void SpectrumWidget::clampView() {
    if(!frame_ || bandView_) return;
    const double half=frame_->sampleRateHz/2;
    const double viewHalf=half/zoom_;
    viewCenter_=std::clamp(viewCenter_.value_or(frame_->centerHz),
                          frame_->centerHz-half+viewHalf,frame_->centerHz+half-viewHalf);
}
void SpectrumWidget::centerOnReceive() {
    viewCenter_=receiveHz_;
    clampView();
}
SpectrumWidget::CenterResult SpectrumWidget::centerViewOnReceive() {
    const auto band=visibleBand();
    if(!frame_ || !band || !receiveHz_ || !std::isfinite(*receiveHz_) ||
       !std::isfinite(frame_->centerHz) || !std::isfinite(frame_->sampleRateHz) || frame_->sampleRateHz<=0)
        return CenterResult::NoSignal;
    constexpr double toleranceHz=0.01;
    if(bandView_) {
        return std::abs((band->first+band->second)/2-*receiveHz_)<=toleranceHz
            ?CenterResult::Centered:CenterResult::EntireBandView;
    }
    const double viewHalf=frame_->sampleRateHz/(2*zoom_);
    const double availableHalf=frame_->sampleRateHz/2-viewHalf;
    if(std::abs(*receiveHz_-frame_->centerHz)>availableHalf+toleranceHz)
        return CenterResult::OutsideSampledBand;
    const auto previous=visibleBand();
    centerOnReceive();
    if(previous!=visibleBand()) emit viewChanged();
    update();
    return CenterResult::Centered;
}
void SpectrumWidget::setFrame(std::shared_ptr<const SpectrumFrame> frame) {
    if(frame_==frame) return;
    const auto previousBand=visibleBand();
    const bool changed=frame && (!frame_ || frame->centerHz!=frame_->centerHz || frame->sampleRateHz!=frame_->sampleRateHz);
    frame_=std::move(frame);
    if(changed) {
        // Preserve panning across a temporary loss/reconfiguration of the FFT
        // frame; clamp to the new sampled band on a hardware retune.
        if(!viewCenter_) centerOnReceive();
        else if(auto band=visibleBand(); receiveHz_ && band && (*receiveHz_<band->first || *receiveHz_>band->second))
            centerOnReceive();
        else clampView();
    }
    if(previousBand!=visibleBand()) emit viewChanged();
    emit frameChanged();
    update();
}
void SpectrumWidget::setReceiveFrequency(std::optional<double> hz) {
    if(receiveHz_==hz) return;
    const auto previousBand=visibleBand();
    receiveHz_=hz;
    if(auto band=visibleBand(); hz && band && (*hz<band->first || *hz>band->second)) centerOnReceive();
    if(previousBand!=visibleBand()) emit viewChanged();
    update();
}
void SpectrumWidget::setReceivePassband(DemodMode mode,double bandwidthHz,EcssSideband sideband,double ssbLowCut) {
    passbandMode_=mode;passbandSideband_=sideband;passbandWidth_=bandwidthHz;passbandLowCut_=ssbLowCut;
    std::optional<std::pair<double,double>> offsets;
    if(std::isfinite(bandwidthHz) && bandwidthHz>0) {
        if(mode==DemodMode::USB) offsets=std::pair{ssbLowCut,ssbLowCut+bandwidthHz};
        else if(mode==DemodMode::LSB) offsets=std::pair{-ssbLowCut-bandwidthHz,-ssbLowCut};
        else if(mode==DemodMode::ECSS && sideband==EcssSideband::Upper) offsets=std::pair{0.,bandwidthHz/2};
        else if(mode==DemodMode::ECSS && sideband==EcssSideband::Lower) offsets=std::pair{-bandwidthHz/2,0.};
        else offsets=std::pair{-bandwidthHz/2,bandwidthHz/2};
    }
    if(offsets==passbandOffsets_) return;
    passbandOffsets_=offsets;
    update();
}
std::optional<std::pair<double,double>> SpectrumWidget::receivePassband() const {
    if(!receiveHz_ || !std::isfinite(*receiveHz_) || !passbandOffsets_) return {};
    return std::pair{*receiveHz_+passbandOffsets_->first,*receiveHz_+passbandOffsets_->second};
}
std::optional<std::pair<double,double>> SpectrumWidget::visibleBand() const {
    if(!frame_ || frame_->sampleRateHz<=0) return {};
    if(bandView_) {
        const double fullLo=frame_->centerHz-frame_->sampleRateHz/2, fullHi=frame_->centerHz+frame_->sampleRateHz/2;
        const double lo=std::max(fullLo,bandView_->first),hi=std::min(fullHi,bandView_->second);
        return lo<hi?std::pair{lo,hi}:std::pair{fullLo,fullHi};
    }
    const double half=frame_->sampleRateHz/(2*zoom_);
    const double fullHalf=frame_->sampleRateHz/2;
    const double center=std::clamp(viewCenter_.value_or(frame_->centerHz),frame_->centerHz-fullHalf+half,frame_->centerHz+fullHalf-half);
    return std::pair{center-half,center+half};
}
void SpectrumWidget::setZoomFactor(int factor) {
    factor=std::clamp(factor,1,256);
    if(factor==zoom_ && !bandView_) return;
    bandView_.reset();
    zoom_=factor;
    centerOnReceive();
    emit zoomChanged(zoom_);
    emit viewChanged();
    update();
}
void SpectrumWidget::setBandView(std::optional<std::pair<double,double>> range) {
    if(!range || !std::isfinite(range->first) || !std::isfinite(range->second) || range->first>=range->second) {setZoomFactor(1);return;}
    if(bandView_==range) return;
    bandView_=range; zoom_=0; emit zoomChanged(0); emit viewChanged(); update();
}
void SpectrumWidget::wheelEvent(QWheelEvent* event) {
    const auto plot=plotRect();
    const auto band=visibleBand();
    if(!band || !plot.contains(event->position()) || event->angleDelta().y()==0) { event->ignore(); return; }
    zoomAtX(event->position().x(),event->angleDelta().y());
    event->accept();
}
void SpectrumWidget::zoomAtX(double px,int delta) {
    const auto plot=plotRect(); const auto band=visibleBand();
    if(!band || plot.width()<=0 || !delta) return;
    int base=zoom_;
    if(bandView_) base=1<<std::clamp(static_cast<int>(std::lround(std::log2(frame_->sampleRateHz/(band->second-band->first)))),0,8);
    const int factor=delta>0?std::min(256,base*2):std::max(1,base/2);
    if(factor!=zoom_ || bandView_) {
        const double ratio=std::clamp((px-plot.left())/plot.width(),0.,1.);
        const double anchor=band->first+ratio*(band->second-band->first);
        bandView_.reset(); zoom_=factor;
        viewCenter_=anchor+(0.5-ratio)*frame_->sampleRateHz/zoom_;
        clampView(); emit zoomChanged(zoom_); emit viewChanged(); update();
    }
}
void SpectrumWidget::panByPixels(double dx) {
    const auto band=visibleBand(); const auto plot=plotRect();
    if(!band || plot.width()<=0) return;
    if(bandView_) {zoom_=1<<std::clamp(static_cast<int>(std::lround(std::log2(frame_->sampleRateHz/(band->second-band->first)))),0,8);bandView_.reset();emit zoomChanged(zoom_);}
    if(zoom_<=1) {emit viewChanged();update();return;}
    viewCenter_=(band->first+band->second)/2-dx*(band->second-band->first)/plot.width();
    clampView();
    if(band!=visibleBand()) { emit viewChanged(); update(); }
}
void SpectrumWidget::tuneAtX(double px) {
    const auto plot=plotRect(); const auto band=visibleBand();
    if(!band || plot.width()<=0 || px<plot.left() || px>plot.right()) return;
    const double hz=band->first+(px-plot.left())/plot.width()*(band->second-band->first);
    if(std::isfinite(hz) && hz>=0) emit frequencySelected(std::round(hz));
}
std::optional<qint64> SpectrumWidget::pointerFrequency() const {
    const auto band=visibleBand();const auto plot=plotRect();
    if(!pointerPos_ || !band || !frame_ || frame_->dbfs.empty() || plot.width()<=0 || !plot.contains(*pointerPos_)) return {};
    const double hz=band->first+(pointerPos_->x()-plot.left())/plot.width()*(band->second-band->first);
    if(!std::isfinite(hz) || hz<0 || hz>static_cast<double>(maxBandHz)) return {};
    return std::llround(hz);
}
void SpectrumWidget::mousePressEvent(QMouseEvent* event) {
    if(event->button()==Qt::LeftButton && frame_ && !frame_->dbfs.empty() && plotRect().contains(event->position())) {
        const auto band=visibleBand();const auto rx=receivePassband();const auto plot=plotRect();
        bool onLabel=false;for(const auto& label:bookmarkLabels()) if(label.rect.contains(event->position())) {onLabel=true;break;}
        if(passbandEditingEnabled_ && band && rx && !onLabel) {
            const auto px=[&](double hz){return plot.left()+(hz-band->first)/(band->second-band->first)*plot.width();};
            const auto dl=std::abs(event->position().x()-px(rx->first)),dr=std::abs(event->position().x()-px(rx->second));
            const int edge=dl<=dr?-1:1;
            const bool fixedEcssEdge=passbandMode_==DemodMode::ECSS && ((passbandSideband_==EcssSideband::Upper && edge<0)||(passbandSideband_==EcssSideband::Lower && edge>0));
            if(!fixedEcssEdge && std::min(dl,dr)<=6 && (rx->second-rx->first)/(band->second-band->first)*plot.width()>=8) {
                draggedEdge_=edge;previewWidth_=qRound(passbandWidth_);previewLowCut_=qRound(passbandLowCut_);
                setCursor(Qt::SizeHorCursor);event->accept();return;
            }
        }
        pressPos_=event->position();
        pressBand_=visibleBand();
        dragX_=event->position().x();
        dragged_=false;
        event->accept(); return;
    }
    QWidget::mousePressEvent(event);
}
void SpectrumWidget::mouseMoveEvent(QMouseEvent* event) {
    pointerPos_=event->position();update();
    if(draggedEdge_) {
        const auto band=visibleBand();const auto plot=plotRect();
        if(band && receiveHz_ && plot.width()>0) {
            const auto hz=band->first+std::clamp((event->position().x()-plot.left())/plot.width(),0.,1.)*(band->second-band->first);
            const double delta=hz-*receiveHz_;const auto snap=[](double value){return qRound(value/50.)*50;};
            const int min=isFm(passbandMode_)?150000:isSsb(passbandMode_)?1500:passbandMode_==DemodMode::NBFM?8000:passbandMode_==DemodMode::CW?100:2000;
            const int max=isFm(passbandMode_)?250000:isSsb(passbandMode_)?4000:passbandMode_==DemodMode::NBFM?25000:passbandMode_==DemodMode::CW?1000:12000;
            if(isSsb(passbandMode_)) {
                const double distance=passbandMode_==DemodMode::USB?delta:-delta;
                const bool inner=(passbandMode_==DemodMode::USB?draggedEdge_<0:draggedEdge_>0);
                if(inner) {
                    const int outer=qRound(passbandLowCut_+passbandWidth_);
                    previewLowCut_=std::clamp(snap(distance),50,1000);
                    // Keep the outer edge fixed where possible. At a width
                    // limit, let that edge move so the inner edge still moves.
                    previewWidth_=std::clamp(outer-previewLowCut_,min,max);
                }
                else previewWidth_=std::clamp(snap(distance-passbandLowCut_),min,max);
            } else {
                previewWidth_=std::clamp(snap(std::max(0.,delta*draggedEdge_)*2),min,max);
            }
            event->accept();return;
        }
    }
    if(pressPos_) {
        if(!dragged_ && (event->position()-*pressPos_).manhattanLength()>=QApplication::startDragDistance()) {
            dragged_=true;
            if(zoom_>1 || bandView_) setCursor(Qt::ClosedHandCursor);
        }
        if(dragged_ && (zoom_>1 || bandView_) && frame_ && plotRect().width()>0) {
            panByPixels(event->position().x()-dragX_);
            dragX_=event->position().x();
        }
        event->accept(); return;
    }
    QWidget::mouseMoveEvent(event);
}
void SpectrumWidget::leaveEvent(QEvent* event) {
    pointerPos_.reset();update();QWidget::leaveEvent(event);
}
void SpectrumWidget::mouseReleaseEvent(QMouseEvent* event) {
    if(event->button()==Qt::LeftButton && draggedEdge_) {
        draggedEdge_=0;unsetCursor();emit passbandEdited(previewWidth_,previewLowCut_);update();event->accept();return;
    }
    if(event->button()==Qt::LeftButton && pressPos_) {
        const auto plot=plotRect();
        const auto band=visibleBand();
        const bool click=!dragged_ && (event->position()-*pressPos_).manhattanLength()<QApplication::startDragDistance()
            && band && pressBand_==band && plot.width()>0 && plot.contains(event->position());
        pressPos_.reset(); pressBand_.reset(); dragged_=false; unsetCursor();
        if(click) {
            bool handled=false;
            for(const auto& label:bookmarkLabels()) if(label.rect.contains(event->position())) {
                handled=true;
                if(label.indexes.size()==1) emit bookmarkSelected(label.indexes.first());
                else {QMenu menu(this);for(int i:label.indexes) {auto* action=menu.addAction(QStringLiteral("%1 · %2 Hz").arg(bookmarks_[i].name).arg(bookmarks_[i].frequency));action->setData(i);}if(auto* selected=menu.exec(event->globalPosition().toPoint())) emit bookmarkSelected(selected->data().toInt());}
                break;
            }
            if(!handled) tuneAtX(event->position().x());
        }
        event->accept(); return;
    }
    QWidget::mouseReleaseEvent(event);
}
void SpectrumWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(),QColor("#101820"));
    const auto fm=p.fontMetrics();
    const auto plot=plotRect();
    const auto left=plot.left();
    if(plot.width()<10||plot.height()<10) return;
    const auto band=visibleBand();
    p.setPen(QColor("#c6d0d8"));
    const bool partial=bandView_ && band && (band->first>bandView_->first || band->second<bandView_->second);
    const auto cursorHz=pointerFrequency();
    const auto heading=partial?tr("Spectrum · dBFS/bin · Partial band"):tr("Spectrum · dBFS/bin");
    const auto headingWidth=cursorHz?std::max(0,width()/2-12):std::max(0,width()-16);
    p.drawText(QRectF(8,0,headingWidth,22),Qt::AlignLeft|Qt::AlignVCenter,fm.elidedText(heading,Qt::ElideRight,headingWidth));
    if(const auto hz=cursorHz) {
        p.setPen(QColor("#e9f4fa"));
        p.drawText(QRectF(width()/2.,0,width()/2.-8,22),Qt::AlignRight|Qt::AlignVCenter,tr("Cursor: %1 Hz").arg(QLocale().toString(*hz)));
    }
    if(!band || frame_->dbfs.empty()) {
        p.drawText(plot,Qt::AlignCenter,tr("Waiting for IQ spectrum"));
        return;
    }
    const auto [lo,hi]=*band;
    const double span=hi-lo;
    const auto size=frame_->dbfs.size();
    const double binHz=frame_->sampleRateHz/static_cast<double>(size);
    const double fullLo=frame_->centerHz-frame_->sampleRateHz/2;
    const double low=levelLow_, high=levelHigh_;
    auto y=[&](double db) {return plot.bottom()-std::clamp((db-low)/(high-low),0.,1.)*plot.height();};
    auto x=[&](double hz) {return plot.left()+(hz-lo)/span*plot.width();};
    // Draw the nominal RF passband behind both the grid and spectrum.
    // Clip to the visible band; keep a subpixel channel visible at full zoom.
    auto shown=receivePassband();
    if(draggedEdge_ && receiveHz_) {
        if(passbandMode_==DemodMode::USB)shown=std::pair{*receiveHz_+previewLowCut_,*receiveHz_+previewLowCut_+previewWidth_};
        else if(passbandMode_==DemodMode::LSB)shown=std::pair{*receiveHz_-previewLowCut_-previewWidth_,*receiveHz_-previewLowCut_};
        else if(passbandMode_==DemodMode::ECSS && passbandSideband_==EcssSideband::Upper)shown=std::pair{*receiveHz_,*receiveHz_+previewWidth_/2.};
        else if(passbandMode_==DemodMode::ECSS && passbandSideband_==EcssSideband::Lower)shown=std::pair{*receiveHz_-previewWidth_/2.,*receiveHz_};
        else shown=std::pair{*receiveHz_-previewWidth_/2.,*receiveHz_+previewWidth_/2.};
    }
    if(const auto rx=shown; rx && rx->second>lo && rx->first<hi) {
        const auto l=x(std::max(lo,rx->first)), r=x(std::min(hi,rx->second));
        const auto shadeWidth=std::clamp(r-l,1.,plot.width());
        const auto shadeLeft=std::clamp((l+r-shadeWidth)/2,plot.left(),plot.right()-shadeWidth);
        p.save(); p.setClipRect(plot);
        p.fillRect(QRectF(shadeLeft,plot.top(),shadeWidth,plot.height()),QColor(255,196,92,54));
        if(r-l>=3) {
            p.setPen(QPen(QColor(255,196,92,130),1));
            if(rx->first>=lo) p.drawLine(QPointF(l,plot.top()),QPointF(l,plot.bottom()));
            if(rx->second<=hi) p.drawLine(QPointF(r,plot.top()),QPointF(r,plot.bottom()));
        }
        if(passbandEditingEnabled_ && r-l>=8) {
            p.setPen(QPen(QColor("#ffc45c"),2));
            if(rx->first>=lo && rx->first<=hi) p.drawLine(QPointF(l,plot.top()+4),QPointF(l,plot.top()+16));
            if(rx->second>=lo && rx->second<=hi) p.drawLine(QPointF(r,plot.top()+4),QPointF(r,plot.top()+16));
        }
        p.restore();
    }
    const double ideal=(high-low)/6.;
    const double magnitude=std::pow(10.,std::floor(std::log10(ideal)));
    const double normalized=ideal/magnitude;
    const double step=(normalized<=1?1:normalized<=2?2:normalized<=5?5:10)*magnitude;
    for(double db=std::ceil(low/step)*step;db<=high+step*1e-9;db+=step) {
        p.setPen(QColor("#30414d")); p.drawLine(QPointF(plot.left(),y(db)),QPointF(plot.right(),y(db)));
        p.setPen(QColor("#aebcc7")); p.drawText(QRectF(0,y(db)-fm.height()/2.,left-5,fm.height()),Qt::AlignRight|Qt::AlignVCenter,QString::number(db,'f',step<1?1:0));
    }
    for(const auto& tick:frequencyTicks()) {
        const auto px=x(tick.hz);
        // Preserve the short carrier marker instead of covering the
        // receive signal with a full-height highlighted line.
        p.setPen(QColor(tick.receive?"#ffc45c":"#30414d"));
        p.drawLine(QPointF(px,tick.receive?plot.bottom()-5:plot.top()),QPointF(px,plot.bottom()));
        p.setPen(QColor(tick.receive?"#ffc45c":"#aebcc7"));
        p.drawText(tick.rect,Qt::AlignCenter,tick.label);
    }
    p.setPen(QColor("#aebcc7"));
    p.drawText(QRectF(plot.left(),plot.bottom()+bandStripHeight()+fm.height()+2,plot.width(),fm.height()),Qt::AlignCenter,
        tr("MHz · FFT %1 · bin %2 Hz").arg(size).arg(binHz,0,'g',5));
    p.save(); p.setClipRect(plot);
    QPainterPath path;
    // Peak reduction is restricted to visible bins, with real bin positions.
    const auto first=static_cast<std::size_t>(std::clamp(std::floor((lo-fullLo)/binHz),0.,static_cast<double>(size-1)));
    const auto end=static_cast<std::size_t>(std::clamp(std::ceil((hi-fullLo)/binHz)+1,static_cast<double>(first+1),static_cast<double>(size)));
    const auto columns=std::min(end-first,static_cast<std::size_t>(std::max(1.,plot.width())));
    for(std::size_t col=0;col<columns;++col) {
        const auto begin=first+col*(end-first)/columns;
        const auto stop=first+(col+1)*(end-first)/columns;
        const auto peak=std::max_element(frame_->dbfs.begin()+static_cast<std::ptrdiff_t>(begin),frame_->dbfs.begin()+static_cast<std::ptrdiff_t>(stop));
        const auto index=std::distance(frame_->dbfs.begin(),peak);
        const auto pt=QPointF(x(fullLo+static_cast<double>(index)*binHz),y(*peak));
        if(!col) path.moveTo(pt); else path.lineTo(pt);
    }
    if(frame_->centerHz>=lo && frame_->centerHz<=hi) {
        p.setPen(QPen(QColor("#91a7bd"),1,Qt::DashLine));
        p.drawLine(QPointF(x(frame_->centerHz),plot.top()),QPointF(x(frame_->centerHz),plot.bottom()));
    }
    if(receiveHz_ && *receiveHz_>=lo && *receiveHz_<=hi) {
        p.setPen(QPen(QColor("#ffc45c"),1.5));
        // A short carrier-frequency marker also identifies the suppressed
        // carrier of SSB without covering a signal peak with a full line.
        const auto px=x(*receiveHz_); p.drawLine(QPointF(px,plot.top()),QPointF(px,plot.top()+8));
    }
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor("#54d8b2"),1.3)); p.drawPath(path);
    if(cursorHz && pointerPos_) {
        p.setRenderHint(QPainter::Antialiasing,false);
        p.setPen(QPen(QColor("#e9f4fa"),1,Qt::DashLine));
        p.drawLine(QPointF(pointerPos_->x(),plot.top()),QPointF(pointerPos_->x(),plot.bottom()));
    }
    p.restore();
    for(const auto& label:bookmarkLabels()) {
        for(int i:label.indexes) {const double px=x(static_cast<double>(bookmarks_[i].frequency));p.setPen(QPen(QColor(233,185,77,150),1,Qt::DashLine));p.drawLine(QPointF(px,plot.top()),QPointF(px,plot.bottom()));}
        p.fillRect(label.rect,QColor("#203746"));p.setPen(QColor("#e9f4fa"));
        const auto text=label.indexes.size()==1?bookmarks_[label.indexes.first()].name:tr("%1 stations").arg(label.indexes.size());
        p.drawText(label.rect.adjusted(4,0,-4,0),Qt::AlignCenter,fm.elidedText(text,Qt::ElideRight,static_cast<int>(label.rect.width())-8));
    }
    p.setPen(QColor("#72828f")); p.drawRect(plot);
    if(!bands_.isEmpty()) {
        const QRectF strip(plot.left(),plot.bottom()+1,plot.width(),bandStripHeight()-1);
        p.save();p.setClipRect(strip);
        // Low priority first, and first entry wins ties just like bandAt().
        auto ordered=bands_;std::reverse(ordered.begin(),ordered.end());
        std::stable_sort(ordered.begin(),ordered.end(),[](const BandPlan& a,const BandPlan& b){return a.priority<b.priority;});
        for(const auto& b:ordered) if(static_cast<double>(b.highHz)>lo && static_cast<double>(b.lowHz)<hi) {
            const double l=x(std::max(lo,static_cast<double>(b.lowHz))),r=x(std::min(hi,static_cast<double>(b.highHz)));
            const QRectF rect(l,strip.top(),std::max(1.,r-l),strip.height());
            p.fillRect(rect,b.color);p.setPen(b.color.lightness()<135?Qt::white:Qt::black);
            if(rect.width()>10) p.drawText(rect.adjusted(2,0,-2,0),Qt::AlignCenter,fm.elidedText(b.name,Qt::ElideRight,static_cast<int>(rect.width())-4));
        }
        p.restore();
    }
}
}
