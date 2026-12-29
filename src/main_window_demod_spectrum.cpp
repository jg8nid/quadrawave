// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"
#include "main_window_ui_helpers.hpp"
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace qw {
namespace {
constexpr std::array<int,4> wfmSpectrumLimits{16000,24000,60000,100000};
// Compact real-signal spectrum. Bin levels are relative to a signal amplitude
// of one; they are not calibrated RF or audio dBFS.
class DemodSpectrumView final : public QWidget {
public:
    explicit DemodSpectrumView(QWidget* parent,bool fixedAfAxis=false):QWidget(parent),fixedAfAxis_(fixedAfAxis) {
        setObjectName(QStringLiteral("demodFftPlot"));setMinimumHeight(100);
        if(fixedAfAxis_)setMouseTracking(true);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
        const auto prefix=fixedAfAxis_?QStringLiteral("demodFftWindow/"):QStringLiteral("demodFft/");
        levelLowKey_=prefix+QStringLiteral("levelLow");levelHighKey_=prefix+QStringLiteral("levelHigh");
        QSettings settings;const int low=settings.value(levelLowKey_,-120).toInt();
        const int high=settings.value(levelHighKey_,0).toInt();
        setLevelRange(low>=-200 && high<=20 && low<high?low:-120,low>=-200 && high<=20 && low<high?high:0);
    }
    void setLevelRange(int low,int high) {
        if(low< -200 || high>20 || low>=high)return;
        levelLow_=low;levelHigh_=high;setProperty("levelLow",low);setProperty("levelHigh",high);
        QSettings settings;settings.setValue(levelLowKey_,low);settings.setValue(levelHighKey_,high);update();
    }
    void setFrame(std::shared_ptr<const SpectrumFrame> frame,double requestedMax) {
        frame_=std::move(frame);maxHz_=requestedMax;setProperty("spectrumReady",static_cast<bool>(frame_));
        const double available=frame_ && frame_->sampleRateHz>0?frame_->sampleRateHz/2:0;
        setProperty("displayMaxHz",fixedAfAxis_?maxHz_:available>0?std::min(maxHz_,available):maxHz_);
        setProperty("fftAvailableHz",std::min(maxHz_,available));update();
    }
    void setAfFilter(AfFilterConfig config,bool allowed) {
        const bool visible=config.enabled && allowed;
        setProperty("afFilterOverlayVisible",visible);
        setProperty("afFilterOverlayLow",config.lowHz);setProperty("afFilterOverlayHigh",config.highHz);
        setProperty("afFilterOverlayType",static_cast<int>(config.type));
        if(filter_==config && overlayVisible_==visible)return;
        filter_=config;filterDesign_=designAfFilter(config);overlayVisible_=visible;update();
    }
protected:
    void mouseMoveEvent(QMouseEvent* event) override {
        if(fixedAfAxis_) {cursorPos_=event->position();update();}
        QWidget::mouseMoveEvent(event);
    }
    void leaveEvent(QEvent* event) override {
        if(fixedAfAxis_) {cursorPos_.reset();setProperty("cursorFrequencyHz",QVariant());update();}
        QWidget::leaveEvent(event);
    }
    void contextMenuEvent(QContextMenuEvent* event) override {
        if(event->pos().x()>=42 || event->pos().y()<8 || event->pos().y()>height()-22) {event->ignore();return;}
        const auto trText=[](const char* text){return QCoreApplication::translate("DemodSpectrum",text);};
        QMenu menu(this);
        auto* maxAction=menu.addAction(trText("Set maximum level…"));maxAction->setObjectName(QStringLiteral("demodFftLevelMaximum"));
        auto* minAction=menu.addAction(trText("Set minimum level…"));minAction->setObjectName(QStringLiteral("demodFftLevelMinimum"));
        menu.addSeparator();auto* reset=menu.addAction(trText("Reset level range"));reset->setObjectName(QStringLiteral("demodFftLevelReset"));
        const auto* chosen=menu.exec(event->globalPos());
        if(chosen==reset)setLevelRange(-120,0);
        else if(chosen==minAction || chosen==maxAction) {
            const bool minimum=chosen==minAction;bool ok=false;
            const int value=QInputDialog::getInt(this,trText("Demodulated signal spectrum level range"),trText("Level (dB relative):"),minimum?levelLow_:levelHigh_,minimum?-200:levelLow_+1,minimum?levelHigh_-1:20,1,&ok);
            if(ok)setLevelRange(minimum?value:levelLow_,minimum?levelHigh_:value);
        }
        event->accept();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);painter.fillRect(rect(),QColor(20,24,26));
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF plot(42,8,std::max(1,width()-(overlayVisible_?86:50)),std::max(1,height()-30));
        painter.setPen(QColor(80,90,90));painter.drawRect(plot);
        painter.setPen(QColor(190,200,195));
        const bool haveFrame=frame_ && !frame_->dbfs.empty() && frame_->sampleRateHz>0;
        if(!haveFrame && !overlayVisible_ && !fixedAfAxis_) {
            painter.drawText(plot,Qt::AlignCenter,QCoreApplication::translate("DemodSpectrum","No demodulated signal"));return;
        }
        const auto n=haveFrame?frame_->dbfs.size():0;
        const double upper=std::max(1.,fixedAfAxis_?maxHz_:haveFrame?std::min(maxHz_,frame_->sampleRateHz/2):maxHz_);
        const double available=haveFrame?std::min(upper,frame_->sampleRateHz/2):0;
        const auto binCount=haveFrame?std::min(n/2,static_cast<std::size_t>(std::floor(available*static_cast<double>(n)/frame_->sampleRateHz))):0;
        if(haveFrame && fixedAfAxis_ && available<upper) {
            const double start=plot.left()+plot.width()*available/upper;
            const QRectF missing(start,plot.top(),plot.right()-start,plot.height());
            painter.fillRect(missing,QBrush(QColor(120,120,120,100),Qt::BDiagPattern));
            if(missing.width()>75) {painter.setPen(QColor(170,182,176));painter.drawText(missing,Qt::AlignCenter,QCoreApplication::translate("DemodSpectrum","No FFT data"));}
        }
        const double top=levelHigh_, bottom=levelLow_;
        const auto metrics=painter.fontMetrics();
        const int yIntervals=std::max(1,std::min({4,static_cast<int>(plot.height()/(metrics.height()+5)),levelHigh_-levelLow_}));
        const double yStep=(top-bottom)/yIntervals;
        const int yDecimals=std::abs(yStep-std::round(yStep))<1e-6?0:1;
        for(int i=0;i<=yIntervals;++i) {
            const double y=plot.bottom()-plot.height()*i/yIntervals;
            const double value=bottom+yStep*i;
            painter.setPen(QColor(53,65,63));painter.drawLine(QPointF(plot.left(),y),QPointF(plot.right(),y));
            painter.setPen(QColor(170,182,176));
            painter.drawText(QRectF(0,y-metrics.height()/2.,39,metrics.height()),Qt::AlignRight|Qt::AlignVCenter,QString::number(value,'f',yDecimals));
        }
        const QString maxLabel=QStringLiteral("%1 kHz").arg(upper/1000.,0,'g',5);
        const int xIntervals=plot.width()>=4*(metrics.horizontalAdvance(maxLabel)+12)?4:2;
        for(int i=0;i<=xIntervals;++i) {
            const double x=plot.left()+plot.width()*i/xIntervals;
            painter.setPen(QColor(53,65,63));painter.drawLine(QPointF(x,plot.top()),QPointF(x,plot.bottom()));
            const QString label=i==xIntervals?maxLabel:QString::number(upper*i/(1000*xIntervals),'g',5);
            const double labelWidth=std::min(plot.width(),static_cast<double>(metrics.horizontalAdvance(label)+4));
            const double left=std::clamp(x-labelWidth/2,plot.left(),plot.right()-labelWidth);
            painter.setPen(QColor(170,182,176));
            painter.drawText(QRectF(left,plot.bottom()+2,labelWidth,metrics.height()),Qt::AlignCenter,label);
        }
        painter.setPen(QColor(170,182,176));
        painter.drawText(QRectF(plot.left()+2,plot.top()+1,60,metrics.height()),Qt::AlignLeft|Qt::AlignVCenter,QCoreApplication::translate("DemodSpectrum","dB rel."));
        QPainterPath path;const int pixels=std::max(1,static_cast<int>(plot.width()));
        if(haveFrame) {
            const int dataPixels=std::clamp(static_cast<int>(std::ceil(pixels*available/upper)),1,pixels);
            for(int x=0;x<dataPixels;++x) {
                const auto first=static_cast<std::size_t>(x)*binCount/static_cast<std::size_t>(dataPixels);
                const auto last=std::max(first,std::min(binCount,(static_cast<std::size_t>(x+1)*binCount)/static_cast<std::size_t>(dataPixels)));
                float value=-150.f;for(auto k=first;k<=last;++k)value=std::max(value,frame_->dbfs[(n/2+k)%n]);
                const double y=plot.bottom()-std::clamp((static_cast<double>(value)-bottom)/(top-bottom),0.,1.)*plot.height();
                if(x==0)path.moveTo(plot.left(),y);else path.lineTo(plot.left()+x,y);
            }
            painter.setClipRect(plot.adjusted(-1,-1,1,1));painter.setPen(QPen(QColor(112,212,167),1.2));painter.drawPath(path);painter.setClipping(false);
        } else {
            painter.setPen(QColor(190,200,195));painter.drawText(plot,Qt::AlignCenter,QCoreApplication::translate("DemodSpectrum","No demodulated signal"));
        }
        if(overlayVisible_) {
            const QColor color(242,185,91);
            painter.setPen(color);
            for(int i=0;i<=2;++i) {
                const double y=plot.top()+plot.height()*i/2;
                painter.drawText(QRectF(plot.right()+3,y-metrics.height()/2.,32,metrics.height()),Qt::AlignLeft|Qt::AlignVCenter,QString::number(-30*i));
            }
            const auto caption=QCoreApplication::translate("DemodSpectrum","AF filter (dB)");
            const double captionWidth=std::min(plot.width(),static_cast<double>(metrics.horizontalAdvance(caption)+5));
            painter.drawText(QRectF(plot.right()-captionWidth-2,plot.top()+1,captionWidth,metrics.height()),Qt::AlignRight|Qt::AlignVCenter,caption);
            QPainterPath response;
            for(int x=0;x<pixels;++x) {
                const double hz=upper*x/std::max(1,pixels-1);
                if(hz>=afRate/2.0)break;
                const double gain=std::clamp(afFilterDesignGainDb(filterDesign_,hz),-60.,0.);
                const double y=plot.bottom()-(gain+60.)/60.*plot.height();
                if(x==0)response.moveTo(plot.left(),y);else response.lineTo(plot.left()+x,y);
            }
            painter.setClipRect(plot.adjusted(-1,-1,1,1));painter.setPen(QPen(color,1.4));painter.drawPath(response);painter.setClipping(false);
        }
        if(fixedAfAxis_ && cursorPos_ && plot.contains(*cursorPos_)) {
            const double hz=(cursorPos_->x()-plot.left())/plot.width()*upper;
            setProperty("cursorFrequencyHz",hz);
            painter.setPen(QPen(QColor(220,230,225,190),1,Qt::DashLine));
            painter.drawLine(QPointF(cursorPos_->x(),plot.top()),QPointF(cursorPos_->x(),plot.bottom()));
            const QString label=QStringLiteral("%1 Hz").arg(QLocale().toString(qRound64(hz)));
            const double labelWidth=std::min(plot.width(),static_cast<double>(metrics.horizontalAdvance(label)+10));
            const double left=std::clamp(cursorPos_->x()+6,plot.left(),plot.right()-labelWidth);
            const QRectF labelRect(left,plot.top()+metrics.height()+4,labelWidth,metrics.height()+4);
            painter.fillRect(labelRect,QColor(20,24,26,230));painter.setPen(QColor(220,230,225));
            painter.drawText(labelRect,Qt::AlignCenter,label);
        } else if(fixedAfAxis_)setProperty("cursorFrequencyHz",QVariant());
    }
private:
    std::shared_ptr<const SpectrumFrame> frame_;
    double maxHz_=16000;
    int levelLow_=-120,levelHigh_=0;
    AfFilterConfig filter_;
    AfFilterDesign filterDesign_;
    bool overlayVisible_=false;
    bool fixedAfAxis_=false;
    std::optional<QPointF> cursorPos_;
    QString levelLowKey_,levelHighKey_;
};
} // namespace

std::function<void()> MainWindow::setupDemodSpectrum(QWidget* controls,QVBoxLayout* controlLayout,QMenu* viewMenu,int availableHeight) {
    auto* demodFftToggle=new QToolButton(controls);
    demodFftToggle->setObjectName(QStringLiteral("demodFftToggle"));
    demodFftToggle->setText(tr("Demodulated signal spectrum"));demodFftToggle->setCheckable(true);
    demodFftToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    demodFftToggle->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    controlLayout->addWidget(demodFftToggle);
    auto* demodFftPanel=new QWidget(controls);demodFftPanel->setObjectName(QStringLiteral("demodFftPanel"));
    auto* demodFftLayout=new QVBoxLayout(demodFftPanel);demodFftLayout->setContentsMargins(0,0,0,0);
    auto* demodFft=new DemodSpectrumView(demodFftPanel);demodFftLayout->addWidget(demodFft);
    auto* demodFftOptions=new CompactFormGroup(demodFftPanel);demodFftOptions->setObjectName(QStringLiteral("demodFftOptions"));
    auto* demodFftOptionsLayout=new QFormLayout(demodFftOptions);
    demodFftOptionsLayout->setContentsMargins(0,0,0,0);demodFftOptionsLayout->setVerticalSpacing(3);
    demodFftOptionsLayout->setRowWrapPolicy(QFormLayout::WrapLongRows);demodFftOptionsLayout->setLabelAlignment(Qt::AlignVCenter);
    auto* demodFftDc=new QCheckBox(tr("Remove DC"),demodFftOptions);demodFftDc->setObjectName(QStringLiteral("demodFftDc"));
    demodFftDc->setToolTip(tr("Remove the mean from each FFT frame only; the received signal and recording are unchanged."));
    demodFftDc->setChecked(QSettings().value(QStringLiteral("demodFft/removeDc"),false).toBool());
    auto* demodFftLimit=new ContentSizedComboBox(demodFftOptions);demodFftLimit->setObjectName(QStringLiteral("demodFftLimit"));
    for(int limit:wfmSpectrumLimits)demodFftLimit->addItem(tr("%1 kHz").arg(limit/1000),limit);
    demodFftLimit->updateContentWidth();
    const int savedLimit=demodFftLimit->findData(QSettings().value(QStringLiteral("demodFft/wfmMaxHz"),16000));
    demodFftLimit->setCurrentIndex(savedLimit>=0?savedLimit:0);
    demodFftOptionsLayout->addRow(demodFftDc,demodFftLimit);
    demodFftOptionsLayout->setAlignment(demodFftDc,Qt::AlignVCenter);
    demodFftOptionsLayout->setAlignment(demodFftLimit,Qt::AlignVCenter);
    demodFftLayout->addWidget(demodFftOptions);demodFftPanel->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Expanding);controlLayout->addWidget(demodFftPanel,1);
    connect(demodFftLimit,&QComboBox::currentIndexChanged,this,[demodFftLimit]{QSettings().setValue(QStringLiteral("demodFft/wfmMaxHz"),demodFftLimit->currentData());});
    auto* demodWindow=new QDialog(this);demodWindow->setObjectName(QStringLiteral("demodSpectrumWindow"));
    demodWindow->setWindowTitle(tr("Demodulated signal spectrum"));demodWindow->resize(960,420);
    auto* demodWindowLayout=new QVBoxLayout(demodWindow);
    auto* demodWindowPlot=new DemodSpectrumView(demodWindow,true);demodWindowPlot->setObjectName(QStringLiteral("demodFftWindowPlot"));
    demodWindowLayout->addWidget(demodWindowPlot,1);
    auto* demodWindowOptions=new QFormLayout;
    demodWindowOptions->setObjectName(QStringLiteral("demodWindowOptions"));
    demodWindowOptions->setContentsMargins(0,0,0,0);
    demodWindowOptions->setRowWrapPolicy(QFormLayout::WrapLongRows);
    auto* demodWindowDc=new QCheckBox(tr("Remove DC"),demodWindow);demodWindowDc->setObjectName(QStringLiteral("demodFftWindowDc"));
    demodWindowDc->setToolTip(demodFftDc->toolTip());demodWindowDc->setChecked(demodFftDc->isChecked());
    auto* demodWindowLimit=new ContentSizedComboBox(demodWindow);demodWindowLimit->setObjectName(QStringLiteral("demodFftWindowLimit"));
    const auto updateWindowLimits=[this,demodWindowLimit] {
        const bool wfm=isFm(configuredMode_);
        const auto currentMode=demodWindowLimit->property("wfmLimits");
        if(currentMode.isValid() && currentMode.toBool()==wfm)return;
        const QSignalBlocker block(demodWindowLimit);
        demodWindowLimit->clear();
        if(wfm) {
            for(int limit:wfmSpectrumLimits)demodWindowLimit->addItem(tr("%1 kHz").arg(limit/1000),limit);
        } else {
            for(int limit:{3000,6000,12000})if(limit<=afRate/2.0)demodWindowLimit->addItem(tr("%1 kHz").arg(limit/1000),limit);
            demodWindowLimit->addItem(tr("AF Nyquist (%1 kHz)").arg(QString::number(afRate/2000.0,'g',5)),0);
        }
        const auto key=wfm?QStringLiteral("demodFftWindow/wfmMaxHz"):QStringLiteral("demodFftWindow/maxHz");
        const int fallback=wfm?16000:0;
        const int saved=demodWindowLimit->findData(QSettings().value(key,fallback));
        demodWindowLimit->setCurrentIndex(saved>=0?saved:demodWindowLimit->findData(fallback));
        demodWindowLimit->setProperty("wfmLimits",wfm);
        demodWindowLimit->updateContentWidth();
    };
    updateWindowLimits();
    auto* demodWindowLimitLabel=new QLabel(tr("Maximum frequency:"),demodWindow);demodWindowLimitLabel->setBuddy(demodWindowLimit);
    auto* demodWindowLimitRow=new QHBoxLayout;
    demodWindowLimitRow->addStretch();demodWindowLimitRow->addWidget(demodWindowLimitLabel);demodWindowLimitRow->addWidget(demodWindowLimit);
    demodWindowOptions->addRow(demodWindowDc,demodWindowLimitRow);
    demodWindowLayout->addLayout(demodWindowOptions);
    connect(demodWindowLimit,&QComboBox::currentIndexChanged,this,[demodWindowLimit] {
        const auto key=demodWindowLimit->property("wfmLimits").toBool()?QStringLiteral("demodFftWindow/wfmMaxHz"):QStringLiteral("demodFftWindow/maxHz");
        QSettings().setValue(key,demodWindowLimit->currentData());
    });
    connect(demodWindowDc,&QCheckBox::toggled,demodFftDc,&QCheckBox::setChecked);
    connect(demodFftDc,&QCheckBox::toggled,demodWindowDc,&QCheckBox::setChecked);
    auto* demodWindowAction=viewMenu->addAction(tr("Demodulated signal spectrum"));
    demodWindowAction->setObjectName(QStringLiteral("demodSpectrumWindowAction"));demodWindowAction->setCheckable(true);
    demodWindowAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+F")));demodWindowAction->setShortcutContext(Qt::ApplicationShortcut);
    connect(demodWindow,&QDialog::finished,this,[demodWindowAction]{demodWindowAction->setChecked(false);});
    connect(demodWindowAction,&QAction::toggled,this,[this,demodWindow,demodFftToggle](bool visible) {
        if(visible) {demodWindow->show();demodWindow->raise();demodWindow->activateWindow();}
        else demodWindow->hide();
        if(worker_)worker_->setDemodSpectrumEnabled(visible || demodFftToggle->isChecked());
    });
    const auto fftVisible=[this,demodFftToggle,demodFftPanel,demodWindowAction](bool visible) {
        demodFftToggle->setArrowType(visible?Qt::DownArrow:Qt::RightArrow);demodFftPanel->setVisible(visible);
        QSettings().setValue(QStringLiteral("demodFft/visible"),visible);
        if(worker_)worker_->setDemodSpectrumEnabled(visible || demodWindowAction->isChecked());
    };
    connect(demodFftToggle,&QToolButton::toggled,this,fftVisible);
    const bool initialFftVisible=QSettings().value(QStringLiteral("demodFft/visible"),availableHeight>=1000).toBool();
    demodFftToggle->setChecked(initialFftVisible);fftVisible(initialFftVisible);
    connect(demodFftDc,&QCheckBox::toggled,this,[this](bool enabled) {
        QSettings().setValue(QStringLiteral("demodFft/removeDc"),enabled);if(worker_)worker_->setDemodSpectrumDcRemoval(enabled);
    });
    return [this,demodFftDc,demodFftToggle,demodWindowAction,demodFft,demodFftLimit,demodWindowPlot,demodWindowLimit,updateWindowLimits] {
    worker_->setDemodSpectrumDcRemoval(demodFftDc->isChecked());
    worker_->setDemodSpectrumEnabled(demodFftToggle->isChecked() || demodWindowAction->isChecked());
    auto* demodFftTimer=new QTimer(this);
    connect(demodFftTimer,&QTimer::timeout,this,[this,demodFft,demodFftToggle,demodFftLimit,demodWindowAction,demodWindowPlot,demodWindowLimit,updateWindowLimits] {
        updateWindowLimits();
        if(!demodFftToggle->isChecked() && !demodWindowAction->isChecked())return;
        const AfFilterConfig filter{afFilterEnabled_->isChecked(),afFilterLow_->value(),afFilterHigh_->value(),static_cast<AfFilterType>(afFilterType_->currentData().toInt())};
        demodFftLimit->setVisible(isFm(configuredMode_));
        double upper=4000;
        if(configuredMode_==DemodMode::AM || configuredMode_==DemodMode::ECSS)upper=amBandwidth_->currentData().toDouble()/2;
        else if(isFm(configuredMode_))upper=demodFftLimit->currentData().toDouble();
        else if(isSsb(configuredMode_))upper=ssbHighCut_->value()*1.1;
        else if(configuredMode_==DemodMode::CW)upper=std::max(1500,cwPitch_->value()+cwBandwidth_->value());
        const auto state=worker_->streamStatus();
        const auto frame=state.active && state.demodRequested && state.demod.active && state.demod.mode==configuredMode_ && state.demod.error.empty()?worker_->demodSpectrumFrame():nullptr;
        if(demodFftToggle->isChecked()) {demodFft->setAfFilter(filter,!isFm(configuredMode_));demodFft->setFrame(frame,upper);}
        if(demodWindowAction->isChecked()) {
            const int windowLimit=demodWindowLimit->currentData().toInt();
            demodWindowPlot->setAfFilter(filter,!isFm(configuredMode_));demodWindowPlot->setFrame(frame,windowLimit>0?windowLimit:afRate/2.0);
        }
    });
    demodFftTimer->start(100);
    };
}
} // namespace qw
