// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QSignalBlocker>
#include "main_window.hpp"
#include "frequency_edit.hpp"
#include "demod_bandwidth.hpp"
#include "button_text_layout.hpp"
#include "spectrum_widget.hpp"
#include "waterfall_widget.hpp"
#include "s_meter_widget.hpp"
#include "device_profile.hpp"
#include "ui_language.hpp"
#include "window_visibility_toggle.hpp"
#include "af_output.hpp"
#include <QAction>
#include <QActionGroup>
#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QContextMenuEvent>
#include <QFormLayout>
#include <QFileDialog>
#include <QDoubleValidator>
#include <QDockWidget>
#include <QDialog>
#include <QDialogButtonBox>
#include <QIcon>
#include <QGuiApplication>
#include <QScreen>
#include <QInputDialog>
#include <QKeySequence>
#include <QKeyEvent>
#include <QLocale>
#include <QGroupBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QSettings>
#include <QMetaObject>
#include <QPushButton>
#include <QToolButton>
#include <QPainter>
#include <QPainterPath>
#include <QStylePainter>
#include <QStyleOptionButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QStatusBar>
#include <QButtonGroup>
#include <QSplitter>
#include <QSpinBox>
#include <QTimer>
#include <QTextEdit>
#include <QTextDocument>
#include <QTreeWidget>
#include <QHeaderView>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <map>
#include <utility>
#include <tuple>

namespace qw {
namespace {
constexpr int afSliderSteps=1000;
constexpr std::array<int,4> wfmSpectrumLimits{16000,24000,60000,100000};
int afSliderPosition(int hz,int minimum,int maximum) {
    const double fraction=std::log(static_cast<double>(std::clamp(hz,minimum,maximum))/minimum)/std::log(static_cast<double>(maximum)/minimum);
    return std::clamp(static_cast<int>(std::lround(fraction*afSliderSteps)),0,afSliderSteps);
}
int afSliderFrequency(int position,int minimum,int maximum) {
    const double fraction=static_cast<double>(std::clamp(position,0,afSliderSteps))/afSliderSteps;
    return std::clamp(static_cast<int>(std::lround(minimum*std::exp(fraction*std::log(static_cast<double>(maximum)/minimum)))),minimum,maximum);
}
void centerRowContents(QHBoxLayout* row) {
    for(int i=0;i<row->count();++i) {
        auto* item=row->itemAt(i);
        if(item->spacerItem())continue;
        item->setAlignment((item->alignment() & ~Qt::Alignment(Qt::AlignVertical_Mask)) | Qt::AlignVCenter);
    }
    row->invalidate();
}
void centerFormFields(QFormLayout* form) {
    form->setLabelAlignment((form->labelAlignment() & ~Qt::Alignment(Qt::AlignVertical_Mask)) | Qt::AlignVCenter);
    for(int row=0;row<form->rowCount();++row) {
        auto* label=form->itemAt(row,QFormLayout::LabelRole);
        auto* field=form->itemAt(row,QFormLayout::FieldRole);
        if(!label || !field)continue;
        if(auto* text=qobject_cast<QLabel*>(label->widget())) {
            text->setAlignment((text->alignment() & ~Qt::Alignment(Qt::AlignVertical_Mask)) | Qt::AlignVCenter);
            auto policy=text->sizePolicy();policy.setVerticalPolicy(QSizePolicy::Expanding);text->setSizePolicy(policy);
        }
    }
    form->invalidate();
}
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
// Keep the native button height and painting while avoiding a style's wide
// default minimum for short sideband names.
class SidebandButton final : public QPushButton {
public:
    SidebandButton(const QString& text,QWidget* parent):QPushButton(text,parent) {}
    QSize sizeHint() const override {
        QSize size=QPushButton::sizeHint();
        QStyleOptionButton option;initStyleOption(&option);
        option.rect=QRect(0,0,200,std::max(1,size.height()));
        const auto content=style()->subElementRect(QStyle::SE_PushButtonContents,&option,this);
        const int inset=content.isValid()?std::max(0,option.rect.width()-content.width()):0;
        size.setWidth(fontMetrics().horizontalAdvance(text())+std::max(16,inset+8));
        return size;
    }
    QSize minimumSizeHint() const override {return sizeHint();}
};
class ContentSizedComboBox final : public QComboBox {
public:
    explicit ContentSizedComboBox(QWidget* parent):QComboBox(parent) {setSizeAdjustPolicy(QComboBox::AdjustToContents);}
    void updateContentWidth() {
        int textWidth=0;
        for(int i=0;i<count();++i)textWidth=std::max(textWidth,fontMetrics().horizontalAdvance(itemText(i)));
        QStyleOptionComboBox option;initStyleOption(&option);
        const int probeWidth=std::max(256,textWidth+64);
        option.rect=QRect(0,0,probeWidth,std::max(1,sizeHint().height()));
        const auto field=style()->subControlRect(QStyle::CC_ComboBox,&option,QStyle::SC_ComboBoxEditField,this);
        const int decoration=field.isValid()?std::max(0,probeWidth-field.width()):32;
        const int width=textWidth+decoration+8;
        setMinimumWidth(width);view()->setMinimumWidth(width);updateGeometry();
    }
protected:
    void changeEvent(QEvent* event) override {
        QComboBox::changeEvent(event);
        if(event->type()==QEvent::FontChange || event->type()==QEvent::StyleChange || event->type()==QEvent::ApplicationFontChange)
            QTimer::singleShot(0,this,[this]{updateContentWidth();});
    }
};
// Keep the form at its natural height after its contents wrap, without letting
// unused space separate it from the next control.
class CompactFormGroup final : public QWidget {
public:
    using QWidget::QWidget;
    std::function<void()> heightChanged;
protected:
    bool event(QEvent* event) override {
        const auto type=event->type();
        const bool handled=QWidget::event(event);
        if(type==QEvent::Resize || type==QEvent::LayoutRequest || type==QEvent::FontChange || type==QEvent::StyleChange || type==QEvent::Show)
            scheduleHeight();
        return handled;
    }
private:
    void scheduleHeight() {
        if(queued_)return;
        queued_=true;
        QTimer::singleShot(0,this,[this] {
            queued_=false;
            if(!layout() || width()<=0)return;
            int required=layout()->heightForWidth(width());
            if(required<0)required=layout()->sizeHint().height();
            required=std::max(required,layout()->minimumSize().height());
            if(required>=0 && (minimumHeight()!=required || maximumHeight()!=required)) {
                setFixedHeight(required);
                if(heightChanged)heightChanged();
            }
        });
    }
    bool queued_=false;
};
// Mirrors layout sizing without hiding or reparenting the live controls.
class FormSizeProxy final : public QWidget {
public:
    FormSizeProxy(QLayoutItem* source,QWidget* parent):QWidget(parent),source_(source) {
        if(auto* widget=source_->widget())setSizePolicy(widget->sizePolicy());
        else setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Preferred);
    }
    QSize sizeHint() const override {
        if(auto* widget=source_->widget()) {
            if(dynamic_cast<CompactFormGroup*>(widget))return widget->layout()->sizeHint();
            return widget->sizeHint().expandedTo(widget->minimumSize());
        }
        return source_->sizeHint();
    }
    QSize minimumSizeHint() const override {
        if(auto* widget=source_->widget()) {
            if(dynamic_cast<CompactFormGroup*>(widget))return widget->layout()->minimumSize();
            return widget->minimumSizeHint().expandedTo(widget->minimumSize());
        }
        return source_->minimumSize();
    }
    bool hasHeightForWidth() const override {
        if(auto* widget=source_->widget())return widget->hasHeightForWidth();
        return source_->hasHeightForWidth();
    }
    int heightForWidth(int width) const override {
        if(auto* widget=source_->widget();widget && dynamic_cast<CompactFormGroup*>(widget)) {
            const int height=widget->layout()->heightForWidth(width);
            return std::max(height<0?widget->layout()->sizeHint().height():height,widget->layout()->minimumSize().height());
        }
        int result=source_->widget()?source_->widget()->heightForWidth(width):source_->heightForWidth(width);
        if(result<0)result=sizeHint().height();
        if(auto* widget=source_->widget())result=std::max(result,widget->minimumHeight());
        return result;
    }
private:
    QLayoutItem* source_;
};
class MeasuredDemodGroup final : public QGroupBox {
public:
    using QGroupBox::QGroupBox;
    std::function<void()> refreshMeasurement;
    void scheduleMeasurement() {
        if(queued_)return;
        queued_=true;
        QTimer::singleShot(0,this,[this]{queued_=false;if(refreshMeasurement)refreshMeasurement();});
    }
protected:
    void resizeEvent(QResizeEvent* event) override {
        QGroupBox::resizeEvent(event);
        if(width()!=lastWidth_) {lastWidth_=width();scheduleMeasurement();}
    }
    void changeEvent(QEvent* event) override {
        QGroupBox::changeEvent(event);
        if(event->type()==QEvent::FontChange || event->type()==QEvent::StyleChange)scheduleMeasurement();
    }
private:
    bool queued_=false;int lastWidth_=-1;
};
// The popup's list retains its own arrow-key navigation; only a closed
// spectrum combo redirects arrows to the frequency step controls.
class SpectrumComboBox final : public QComboBox {
public:
    explicit SpectrumComboBox(QWidget* parent):QComboBox(parent) {}
    std::function<void(int)> stepRequested;
protected:
    void keyPressEvent(QKeyEvent* event) override {
        if(stepRequested && event->modifiers()==Qt::NoModifier && (event->key()==Qt::Key_Up || event->key()==Qt::Key_Down)) {
            stepRequested(event->key()==Qt::Key_Up?1:-1);event->accept();return;
        }
        QComboBox::keyPressEvent(event);
    }
};
// Preserve the native button frame, focus and accessibility while allowing
// translated labels to use multiple lines within a narrow control pane.
class WrappingButton final : public QPushButton {
public:
    WrappingButton(const QString& text,QWidget* parent):QPushButton(text,parent) {
        auto policy=sizePolicy();policy.setHorizontalPolicy(QSizePolicy::Preferred);policy.setHeightForWidth(true);setSizePolicy(policy);
    }
    void setWrappingText(const QString& text) {
        if(text==QPushButton::text())return;
        QPushButton::setText(text);updateMinimumHeight();updateGeometry();
    }
    QSize minimumSizeHint() const override {
        auto hint=QPushButton::sizeHint();hint.setWidth(std::min(hint.width(),70));return hint;
    }
    QSize sizeHint() const override {
        auto hint=QPushButton::sizeHint();hint.setWidth(std::min(hint.width(),200));
        hint.setHeight(heightForWidth(hint.width()));return hint;
    }
    int heightForWidth(int width) const override {
        QStyleOptionButton option;initStyleOption(&option);option.rect=QRect(0,0,std::max(1,width),100);
        const auto content=style()->subElementRect(QStyle::SE_PushButtonContents,&option,this);
        const int padding=std::max(0,width-content.width());
        QTextLayout layout(text(),font());
        const auto textHeight=layoutButtonText(layout,std::max(1,width-padding));
        const int verticalPadding=std::max(0,QPushButton::sizeHint().height()-fontMetrics().height());
        return std::max(QPushButton::sizeHint().height(),static_cast<int>(std::ceil(textHeight))+verticalPadding);
    }
protected:
    void resizeEvent(QResizeEvent* event) override {
        QPushButton::resizeEvent(event);
        updateMinimumHeight();
    }
    void changeEvent(QEvent* event) override {
        QPushButton::changeEvent(event);
        if(event->type()==QEvent::FontChange || event->type()==QEvent::StyleChange) updateMinimumHeight();
    }
    void paintEvent(QPaintEvent*) override {
        QStylePainter painter(this);QStyleOptionButton option;initStyleOption(&option);
        const auto label=option.text;option.text.clear();
        painter.drawControl(QStyle::CE_PushButton,option);
        auto content=style()->subElementRect(QStyle::SE_PushButtonContents,&option,this);
        if(option.state & (QStyle::State_Sunken|QStyle::State_On))
            content.translate(style()->pixelMetric(QStyle::PM_ButtonShiftHorizontal,&option,this),style()->pixelMetric(QStyle::PM_ButtonShiftVertical,&option,this));
        QTextLayout layout(label,font());
        const auto textHeight=layoutButtonText(layout,content.width());
        const auto group=option.state.testFlag(QStyle::State_Enabled)?QPalette::Active:QPalette::Disabled;
        painter.setPen(option.palette.color(group,QPalette::ButtonText));
        painter.setClipRect(content);
        layout.draw(&painter,QPointF(content.left(),content.top()+std::max<qreal>(0,(content.height()-textHeight)/2)));
    }
private:
    void updateMinimumHeight() {
        if(width()<=0)return;
        const int height=heightForWidth(width());
        if(minimumHeight()!=height)setMinimumHeight(height);
    }
};
// Keep the tuning row compact on wide screens without imposing its wide
// minimum size on narrow windows (or when the device dock is open).
class TuningHeader final : public QWidget {
public:
    TuningHeader(QWidget* controls, QWidget* status, QWidget* meter, QWidget* parent)
        : QWidget(parent), controls_(controls), status_(status), meter_(meter), grid_(new QGridLayout(this)) {
        grid_->setContentsMargins(0,0,0,0);
        grid_->setSizeConstraint(QLayout::SetNoConstraint);
        arrange(false);
    }
    QSize minimumSizeHint() const override {
        const auto a=minimum(controls_), b=minimum(status_), c=minimum(meter_);
        return {std::max(a.width(),b.width()+grid_->horizontalSpacing()+c.width()),
            wide_?std::max({a.height(),b.height(),c.height()}):a.height()+grid_->verticalSpacing()+std::max(b.height(),c.height())};
    }
    QSize sizeHint() const override {
        auto hint=minimumSizeHint();
        hint.setWidth(std::max(hint.width(),controls_->sizeHint().width()+2*grid_->horizontalSpacing()+status_->sizeHint().width()+meter_->minimumWidth()));
        return hint;
    }
protected:
    bool event(QEvent* event) override {
        const bool result=QWidget::event(event);
        if(event->type()==QEvent::Resize || event->type()==QEvent::LayoutRequest) {
            const bool wide=width()>=minimum(controls_).width()+2*grid_->horizontalSpacing()+minimum(status_).width()+minimum(meter_).width();
            if(wide!=wide_) arrange(wide);
        }
        return result;
    }
private:
    static QSize minimum(QWidget* w) { return w->minimumSizeHint().expandedTo(w->minimumSize()); }
    void arrange(bool wide) {
        grid_->removeWidget(controls_); grid_->removeWidget(status_); grid_->removeWidget(meter_);
        wide_=wide;
        grid_->addWidget(controls_,0,0,1,wide?1:3,wide?Qt::AlignRight:Qt::AlignLeft);
        grid_->addWidget(status_,wide?0:1,wide?1:0,Qt::AlignLeft);
        grid_->addWidget(meter_,wide?0:1,wide?2:1,1,wide?1:2);
        grid_->setColumnStretch(0,0);
        grid_->setColumnStretch(1,0);
        grid_->setColumnStretch(2,1);
        updateGeometry();
    }
    QWidget *controls_, *status_, *meter_;
    QGridLayout* grid_;
    bool wide_=false;
};
QString q(const std::string& value) { return QString::fromStdString(value); }
int bandwidthIndex(QComboBox* combo,int bandwidth,const QString& label) {
    const int existing=combo->findData(bandwidth);
    if(existing>=0)return existing;
    int index=0;
    while(index<combo->count() && combo->itemData(index).toInt()<bandwidth)++index;
    combo->insertItem(index,label,bandwidth);
    return index;
}
QString dspAgcKey(DemodMode mode) {
    switch(mode) {
    case DemodMode::AM: return QStringLiteral("dspAgc/am");
    case DemodMode::BroadcastFmMono: return QStringLiteral("dspAgc/wfmMono");
    case DemodMode::BroadcastFmStereo: return QStringLiteral("dspAgc/wfmStereo");
    case DemodMode::USB: return QStringLiteral("dspAgc/usb");
    case DemodMode::LSB: return QStringLiteral("dspAgc/lsb");
    case DemodMode::NBFM: return QStringLiteral("dspAgc/nbfm");
    case DemodMode::ECSS: return QStringLiteral("dspAgc/ecss");
    case DemodMode::CW: return QStringLiteral("dspAgc/cw");
    }
    return QStringLiteral("dspAgc/unknown");
}
DspAgcMode savedDspAgc(DemodMode mode) {
    bool ok=false;
    const int value=QSettings().value(dspAgcKey(mode),static_cast<int>(defaultDspAgc(mode))).toInt(&ok);
    return ok && validDspAgcMode(value)?static_cast<DspAgcMode>(value):defaultDspAgc(mode);
}

// AF software gain in dB relative to unity; the step below -60 dB is mute.
constexpr int mutedVolume=-61;
float afGain(int db) {
    return db<=mutedVolume ? 0.0f : static_cast<float>(std::pow(10.0,db/20.0));
}
QString afVolumeText(int db) {
    return db<=mutedVolume ? QStringLiteral("−∞ dB") : QString::number(db)+QStringLiteral(" dB");
}
// The driver always receives the underlying SI value, regardless of the unit shown.
double displayScale(const Setting& s) {
    return s.presentation == Presentation::Frequency || s.presentation == Presentation::SampleRate || s.presentation == Presentation::Bandwidth ? 1'000'000.0 : 1.0;
}
QString displayUnits(const Setting& s) {
    if (s.presentation == Presentation::Frequency || s.presentation == Presentation::Bandwidth) return QStringLiteral("MHz");
    if (s.presentation == Presentation::SampleRate) return QStringLiteral("MS/s");
    return q(s.units);
}
QString fixedDecimal(double n, int decimals = 9) {
    auto value = QString::number(n, 'f', decimals);
    while (value.endsWith('0')) value.chop(1);
    if (value.endsWith('.')) value.chop(1);
    return value == QStringLiteral("-0") ? QStringLiteral("0") : value;
}
QString displayValue(const std::string& raw, const Setting& s) {
    bool ok = false;
    const double v = QLocale::c().toDouble(q(raw), &ok);
    return ok && std::isfinite(v) ? fixedDecimal(v / displayScale(s)) : q(raw);
}
std::string rawValue(const QString& text, double scale) {
    bool ok = false;
    const double value = QLocale::c().toDouble(text, &ok) * scale;
    if (!ok || !std::isfinite(value)) return {};
    // Nine decimal places in MHz/MS/s correspond to three in Hz/S/s.
    return fixedDecimal(value, scale == 1'000'000.0 ? 3 : 9).toStdString();
}
QString description(const Setting& setting) {
    QString message = q(setting.description);
    const double scale = displayScale(setting);
    for (const auto& range : setting.ranges) {
        if (!message.isEmpty()) message += '\n';
        message += QStringLiteral("%1 – %2 %3").arg(fixedDecimal(range.minimum / scale), fixedDecimal(range.maximum / scale), displayUnits(setting));
        if (range.step > 0) message += QStringLiteral(" (step %1)").arg(fixedDecimal(range.step / scale));
    }
    return message;
}
std::vector<double> sliderValues(const Setting& s) {
    if (s.presentation != Presentation::Gain || s.ranges.empty()) return {};
    std::vector<double> values;
    for (const auto& r : s.ranges) {
        if (!std::isfinite(r.minimum) || !std::isfinite(r.maximum) || r.maximum < r.minimum) return {};
        if (r.minimum == r.maximum) { values.push_back(r.minimum); continue; }
        // A step of zero means that no step was advertised. 0.1 dB is a UI
        // resolution only; the driver may quantize and its read-back wins.
        const double step = r.step > 0 ? r.step : 0.1;
        const double count = std::floor((r.maximum - r.minimum) / step + 1e-8);
        if (!std::isfinite(count) || count > 10000.0) return {};
        for (int i = 0; i <= static_cast<int>(count); ++i) values.push_back(std::min(r.maximum, r.minimum + static_cast<double>(i) * step));
        if (r.step <= 0 && values.back() < r.maximum - 1e-8) values.push_back(r.maximum);
        if (values.size() > 10001) return {};
    }
    std::sort(values.begin(), values.end());
    values.erase(std::unique(values.begin(), values.end()), values.end());
    return values.size() > 1 ? values : std::vector<double>{};
}

}
MainWindow::MainWindow() {
    setWindowTitle(QStringLiteral("Quadrawave"));
#ifdef QUADRAWAVE_SIMULATION
    setWindowTitle(tr("Quadrawave — Simulation (no hardware)"));
#endif
    setWindowIcon(QIcon(QStringLiteral(":/icons/quadrawave.png")));
    const auto* screen=QGuiApplication::primaryScreen();
    const auto available=screen?screen->availableGeometry().size():QSize(1280,960);
    const int initialWidth=available.width()>=1280?1280:qRound(available.width()*.9);
    const int initialHeight=available.height()>=960?960:qRound(available.height()*.9);
    resize(initialWidth,initialHeight);
    auto* file = menuBar()->addMenu(tr("&File"));
    openSigmf_=file->addAction(tr("Open SigMF recording…"));
    openSigmf_->setObjectName(QStringLiteral("openSigmfAction"));
    connect(openSigmf_,&QAction::triggered,this,[this] {
        const auto path=QFileDialog::getOpenFileName(this,tr("Open SigMF recording"),recordingDirectory_,
            tr("SigMF recordings (*.sigmf-meta *.sigmf-data)"));
        if(!path.isEmpty()) send({Operation::OpenSigmf,0,{},path.toStdString()});
    });
    restartSigmf_=file->addAction(tr("Restart SigMF playback"));
    restartSigmf_->setObjectName(QStringLiteral("restartSigmfAction"));
    connect(restartSigmf_,&QAction::triggered,this,[this] { send({Operation::RestartPlayback,0,{},{}}); });
    resumeReceiver_=file->addAction(tr("Resume receiver"));
    resumeReceiver_->setObjectName(QStringLiteral("resumeReceiverAction"));
    connect(resumeReceiver_,&QAction::triggered,this,[this] { send({Operation::ResumeReceiver,0,{},{}}); });
    closeSigmf_=file->addAction(tr("Detach SigMF recording"));
    connect(closeSigmf_,&QAction::triggered,this,[this] { send({Operation::Close,0,{},{}}); });
    file->addSeparator();
    auto* exportMenu=file->addMenu(tr("Export"));
    auto* importMenu=file->addMenu(tr("Import"));
    for(const auto& [kind,label,id]:std::initializer_list<std::tuple<TransferKind,const char*,const char*>>{{TransferKind::Settings,QT_TR_NOOP("Settings…"),"Settings"},{TransferKind::Bookmarks,QT_TR_NOOP("Bookmarks…"),"Bookmarks"},{TransferKind::Bands,QT_TR_NOOP("Band plans…"),"Bands"}}) {
        auto* out=exportMenu->addAction(tr(label));out->setObjectName(QStringLiteral("export")+QLatin1String(id));
        auto* in=importMenu->addAction(tr(label));in->setObjectName(QStringLiteral("import")+QLatin1String(id));
        connect(out,&QAction::triggered,this,[this,kind]{exportData(kind);});connect(in,&QAction::triggered,this,[this,kind]{importData(kind);});
    }
    auto* sampleMenu=importMenu->addMenu(tr("Sample band plans"));
    sampleMenu->setObjectName(QStringLiteral("importSampleBandPlans"));
    for(int region:{1,2,3}) {
        auto* action=sampleMenu->addAction(tr("Region %1").arg(region));
        action->setObjectName(QStringLiteral("importSampleRegion%1").arg(region));
        connect(action,&QAction::triggered,this,[this,region] {
            importFile(TransferKind::Bands,QStringLiteral(":/sample-bandplan/quadrawave-bands-region-%1.json").arg(region));
        });
    }
    file->addSeparator();
    auto* reset=file->addAction(tr("Reset all settings…"));reset->setObjectName(QStringLiteral("resetAllAction"));
    connect(reset,&QAction::triggered,this,&MainWindow::resetAll);
    file->addSeparator();
    auto* quit = file->addAction(tr("&Quit"));
    connect(quit, &QAction::triggered, this, &QWidget::close);
    auto* viewMenu=menuBar()->addMenu(tr("&View"));
    auto* bookmarksMenu=menuBar()->addMenu(tr("&Bookmarks"));
    addBookmarkAction_=bookmarksMenu->addAction(tr("Bookmark current reception…"));
    addBookmarkAction_->setObjectName(QStringLiteral("addBookmarkAction"));
    manageBookmarksAction_=bookmarksMenu->addAction(tr("Manage bookmarks…"));
    manageBookmarksAction_->setObjectName(QStringLiteral("manageBookmarksAction"));
    connect(addBookmarkAction_,&QAction::triggered,this,&MainWindow::addCurrentBookmark);
    connect(manageBookmarksAction_,&QAction::triggered,this,&MainWindow::manageBookmarks);
    auto* central = new QWidget(this);
    auto* outer = new QVBoxLayout(central);
    auto* tuningGroup = new QGroupBox(tr("Tuning"), central);
    auto* tuningLayout = new QVBoxLayout(tuningGroup);
    auto* tuningControls = new QWidget(tuningGroup);
    tuningControls->setSizePolicy(QSizePolicy::Maximum,QSizePolicy::Preferred);
    auto* tuningRow = new QHBoxLayout(tuningControls);
    tuningRow->setContentsMargins(0,0,0,0);
    tuningRow->addWidget(new QLabel(tr("Receive frequency (Hz)"), tuningGroup));
    receiveFrequency_ = new FrequencyEdit(tuningGroup);
    receiveFrequency_->setToolTip(tr("Enter frequency in Hz, or scroll over a digit to tune by that digit."));
    receiveFrequency_->setObjectName(QStringLiteral("receiveFrequency"));
    receiveFrequency_->setAlignment(Qt::AlignRight);
    auto frequencyFont = receiveFrequency_->font();
    frequencyFont.setPointSize(26);
    frequencyFont.setBold(true);
    receiveFrequency_->setFont(frequencyFont);
    const auto sizeFrequencyField=[field=receiveFrequency_] {
        const auto largest=std::max<qint64>(9999999999LL,field->frequency().value_or(0));
        field->setFixedWidth(field->fontMetrics().horizontalAdvance(FrequencyEdit::grouped(largest))+20);
    };
    sizeFrequencyField();
    connect(receiveFrequency_,&QLineEdit::textChanged,receiveFrequency_,sizeFrequencyField);
    tuningRow->addWidget(receiveFrequency_);
    bandStepDown_=new QPushButton(QStringLiteral("−"),tuningGroup);bandStepDown_->setObjectName(QStringLiteral("bandStepDown"));bandStepDown_->setToolTip(tr("Step down in active band"));
    bandStepUp_=new QPushButton(QStringLiteral("+"),tuningGroup);bandStepUp_->setObjectName(QStringLiteral("bandStepUp"));bandStepUp_->setToolTip(tr("Step up in active band"));
    bandStepDown_->setFixedWidth(32);bandStepUp_->setFixedWidth(32);
    auto* stepButtons=new QVBoxLayout;
    stepButtons->setContentsMargins(0,0,0,0);stepButtons->setSpacing(0);
    stepButtons->addWidget(bandStepUp_);stepButtons->addWidget(bandStepDown_);
    tuningRow->addLayout(stepButtons);
    connect(bandStepDown_,&QPushButton::clicked,this,[this]{if(receiveFrequency_->stepRequested)receiveFrequency_->stepRequested(-1);});
    connect(bandStepUp_,&QPushButton::clicked,this,[this]{if(receiveFrequency_->stepRequested)receiveFrequency_->stepRequested(1);});
    tune_ = new QPushButton(tr("Tune"), tuningGroup); tune_->setObjectName(QStringLiteral("tuneButton"));
    centerOnReceive_ = new WrappingButton(tr("Apply IQ frequency offset"), tuningGroup); centerOnReceive_->setObjectName(QStringLiteral("centerOnReceiveButton"));
    auto* tuneButtons=new QVBoxLayout;
    tuneButtons->setContentsMargins(0,0,0,0);
    tuneButtons->addWidget(tune_);tuneButtons->addWidget(centerOnReceive_);
    tuningRow->addLayout(tuneButtons);
    tuningRow->setObjectName(QStringLiteral("tuningRow"));centerRowContents(tuningRow);
    auto* statusPanel = new QWidget(tuningGroup);
    statusPanel->setObjectName(QStringLiteral("tuningFrequencyStatus"));
    statusPanel->setSizePolicy(QSizePolicy::Maximum,QSizePolicy::Preferred);
    auto* statusLayout = new QVBoxLayout(statusPanel);
    statusLayout->setContentsMargins(0,0,0,0);
    auto* freqStatus = new QGridLayout;
    freqStatus->setContentsMargins(0,0,0,0);
    freqStatus->setVerticalSpacing(4);
    freqStatus->addWidget(new QLabel(tr("IQ center"), statusPanel),0,0);
    centerFrequency_ = new QLabel(tuningGroup); centerFrequency_->setObjectName(QStringLiteral("centerFrequency"));
    freqStatus->addWidget(centerFrequency_,0,1);
    auto* offsetCaption=new QLabel(tr("IQ frequency offset"),statusPanel);
    offsetCaption->setObjectName(QStringLiteral("frequencyOffsetLabel"));
    offsetCaption->setToolTip(tr("Receive frequency minus IQ center. Positive values place IQ center below receive frequency."));
    freqStatus->addWidget(offsetCaption,1,0);
    offset_ = new QLabel(tuningGroup); offset_->setObjectName(QStringLiteral("dspOffset"));
    offset_->setToolTip(offsetCaption->toolTip());
    freqStatus->addWidget(offset_,1,1);
    statusLayout->addStretch();statusLayout->addLayout(freqStatus);statusLayout->addStretch();
    sMeter_=new SMeterWidget(tuningGroup);
    sMeter_->setObjectName(QStringLiteral("sMeter"));
    // Keep the meter's title and value at the original size when UI text changes.
    auto meterFont=font();
    if(meterFont.pointSizeF()>0) meterFont.setPointSizeF(meterFont.pointSizeF());
    else if(meterFont.pixelSize()>0) meterFont.setPixelSize(meterFont.pixelSize());
    sMeter_->setFont(meterFont);
    auto* tuningHeader = new TuningHeader(tuningControls,statusPanel,sMeter_,tuningGroup);
    tuningHeader->setObjectName(QStringLiteral("tuningHeader"));
    tuningLayout->addWidget(tuningHeader);
    auto* offsetRow=new QHBoxLayout;
    offsetRow->addWidget(new QLabel(tr("IQ frequency offset"),tuningGroup));
    iqOffsetMode_=new QComboBox(tuningGroup);iqOffsetMode_->setObjectName(QStringLiteral("iqOffsetMode"));
    iqOffsetMode_->addItem(tr("Off"),static_cast<int>(OffsetMode::Off));iqOffsetMode_->addItem(tr("Auto"),static_cast<int>(OffsetMode::Auto));iqOffsetMode_->addItem(tr("Fixed"),static_cast<int>(OffsetMode::Fixed));
    const int savedOffsetMode=iqOffsetMode_->findData(QSettings().value(QStringLiteral("tuning/offsetMode"),0).toInt());iqOffsetMode_->setCurrentIndex(savedOffsetMode>=0?savedOffsetMode:0);
    iqOffsetFixed_=new QSpinBox(tuningGroup);iqOffsetFixed_->setObjectName(QStringLiteral("iqOffsetFixed"));iqOffsetFixed_->setRange(-10000000,10000000);iqOffsetFixed_->setSingleStep(1000);iqOffsetFixed_->setSuffix(tr(" Hz"));iqOffsetFixed_->setValue(QSettings().value(QStringLiteral("tuning/fixedOffsetHz"),100000).toInt());
    iqOffsetFixed_->setToolTip(tr("Receive frequency minus IQ center. Positive values place IQ center below receive frequency. A small fixed offset may leave the DC artifact inside the passband."));
    iqOffsetFixed_->setEnabled(iqOffsetMode_->currentData().toInt()==static_cast<int>(OffsetMode::Fixed));
    offsetRow->addWidget(iqOffsetMode_);offsetRow->addWidget(iqOffsetFixed_);offsetRow->addStretch();
    iqLevel_=new QLabel(tuningGroup);iqLevel_->setObjectName(QStringLiteral("iqInputLevel"));
    iqLevel_->setToolTip(tr("IQ input over the sampled bandwidth. RMS uses complex magnitude; peak is the largest absolute I or Q component, held for one second. 0 dBFS corresponds to a normalized amplitude of 1. Device scaling may vary; this is not a calibrated ADC measurement."));
    offsetRow->addWidget(iqLevel_);tuningLayout->addLayout(offsetRow);
    offsetRow->setObjectName(QStringLiteral("offsetRow"));centerRowContents(offsetRow);
    connect(iqOffsetMode_,&QComboBox::currentIndexChanged,this,[this]{QSettings().setValue(QStringLiteral("tuning/offsetMode"),iqOffsetMode_->currentData());iqOffsetFixed_->setEnabled(iqOffsetMode_->currentData().toInt()==static_cast<int>(OffsetMode::Fixed) && !busy_);refreshControls();});
    connect(iqOffsetFixed_,&QSpinBox::valueChanged,this,[this](int value){QSettings().setValue(QStringLiteral("tuning/fixedOffsetHz"),value);});
    tuningDetails_ = new QLabel(tuningGroup); tuningDetails_->setObjectName(QStringLiteral("tuningDetails")); tuningDetails_->setWordWrap(true);

    outer->addWidget(tuningGroup);
    auto* split = new QSplitter(Qt::Horizontal, central);
    split->setObjectName(QStringLiteral("receiverSplit"));
    auto* spectrumPanel = new QWidget(split);
    auto* spectrumLayout = new QVBoxLayout(spectrumPanel);
    spectrumLayout->setContentsMargins(0,0,0,0);
    auto* fftControls=new QHBoxLayout;
    auto* fftSize=new SpectrumComboBox(spectrumPanel);
    fftSize->setObjectName(QStringLiteral("fftSize"));
    for(std::size_t n=spectrumSize;n<=maxSpectrumSize;n*=2)
        fftSize->addItem(QString::number(static_cast<qulonglong>(n)),static_cast<int>(n));
    auto* fftWindow=new SpectrumComboBox(spectrumPanel);
    fftWindow->setObjectName(QStringLiteral("fftWindow"));
    fftWindow->addItem(tr("Rectangular"),static_cast<int>(SpectrumWindow::Rectangular));
    fftWindow->addItem(tr("Hann"),static_cast<int>(SpectrumWindow::Hann));
    fftWindow->addItem(tr("Hamming"),static_cast<int>(SpectrumWindow::Hamming));
    fftWindow->addItem(tr("Blackman"),static_cast<int>(SpectrumWindow::Blackman));
    fftWindow->addItem(tr("Blackman-Harris"),static_cast<int>(SpectrumWindow::BlackmanHarris));
    fftWindow->addItem(tr("Flat-top"),static_cast<int>(SpectrumWindow::FlatTop));
    auto* fftZoom=new SpectrumComboBox(spectrumPanel);
    fftZoom->setObjectName(QStringLiteral("fftZoom"));
    for(int factor=1;factor<=256;factor*=2)
        fftZoom->addItem(QStringLiteral("×%1").arg(factor),factor);
    fftZoom->addItem(tr("Entire band"),0);
    for(auto* combo:{fftSize,fftWindow,fftZoom}) combo->stepRequested=[this](int direction){if(receiveFrequency_->stepRequested)receiveFrequency_->stepRequested(direction);};
    QSettings fftSettings;
    const auto savedIndex=[&fftSettings](QComboBox* combo,const QString& key,int fallback) {
        int index=combo->findData(fftSettings.value(key,fallback).toInt());
        if(index<0) index=combo->findData(fallback);
        combo->setCurrentIndex(index);
    };
    savedIndex(fftSize,QStringLiteral("fft/size"),static_cast<int>(spectrumSize));
    savedIndex(fftWindow,QStringLiteral("fft/window"),static_cast<int>(SpectrumWindow::Hann));
    savedIndex(fftZoom,QStringLiteral("fft/zoom"),1);
    fftControls->addWidget(new QLabel(tr("FFT points"),spectrumPanel)); fftControls->addWidget(fftSize);
    fftControls->addWidget(new QLabel(tr("Window"),spectrumPanel)); fftControls->addWidget(fftWindow);
    fftControls->addWidget(new QLabel(tr("Zoom"),spectrumPanel)); fftControls->addWidget(fftZoom);
    auto* centerSpectrum=new WrappingButton(tr("Center on receive frequency"),spectrumPanel);
    centerSpectrum->setObjectName(QStringLiteral("centerSpectrumButton"));
    centerSpectrum->setMaximumWidth(140);
    centerSpectrum->setToolTip(tr("Center the spectrum and waterfall on the receive frequency"));
    fftControls->addWidget(centerSpectrum);
    bandCombo_=new QComboBox(spectrumPanel);bandCombo_->setObjectName(QStringLiteral("bandSelect"));
    bandCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);bandCombo_->setMinimumContentsLength(6);
    bandCombo_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    editBands_=new QPushButton(tr("Edit bands…"),spectrumPanel);editBands_->setObjectName(QStringLiteral("editBands"));
    fftControls->addWidget(new QLabel(tr("Band"),spectrumPanel));fftControls->addWidget(bandCombo_,1);fftControls->addWidget(editBands_);
    fftControls->setObjectName(QStringLiteral("fftControls"));centerRowContents(fftControls);
    spectrumLayout->addLayout(fftControls);
    auto* displaySplit=new QSplitter(Qt::Vertical,spectrumPanel);
    displaySplit->setObjectName(QStringLiteral("spectrumWaterfallSplit"));
    spectrumWidget_ = new SpectrumWidget(displaySplit);
    spectrumWidget_->setObjectName(QStringLiteral("spectrumWidget"));
    connect(centerSpectrum,&QPushButton::clicked,this,[this] {
        const auto result=spectrumWidget_->centerViewOnReceive();
        if(result==SpectrumWidget::CenterResult::Centered) return;
        QString message;
        if(result==SpectrumWidget::CenterResult::NoSignal)
            message=tr("The receive frequency or IQ spectrum is not available yet.");
        else if(result==SpectrumWidget::CenterResult::EntireBandView)
            message=tr("The entire-band view cannot be shifted. Select a zoom factor first.");
        else
            message=tr("The receive frequency cannot be centered at this zoom within the sampled IQ bandwidth. Increase the zoom or change the IQ frequency offset.");
        QMessageBox::information(this,tr("Center spectrum"),message);
    });
    bands_=loadBandPlans();rebuildBandCombo();
    connect(editBands_,&QPushButton::clicked,this,[this]{
        if(busy_) return;
        if(auto result=editBandPlans(this,bands_)) {
            if(!saveBandPlans(*result)) {QMessageBox::warning(this,tr("Band plans"),tr("Could not save band plans."));return;}
            bands_=std::move(*result);rebuildBandCombo();syncActiveBand();refreshControls();
        }
    });
    connect(bandCombo_,&QComboBox::activated,this,[this](int index){qsyBand(bandCombo_->itemData(index).toString());});
    displaySplit->addWidget(spectrumWidget_);
    auto* waterfallPanel=new QWidget(displaySplit);
    auto* waterfallLayout=new QVBoxLayout(waterfallPanel);
    waterfallLayout->setContentsMargins(0,0,0,0);
    auto* waterfallControls=new QHBoxLayout;
    auto* palette=new QComboBox(waterfallPanel);
    palette->setObjectName(QStringLiteral("waterfallPalette"));
    palette->addItem(tr("Classic"),static_cast<int>(WaterfallPalette::Classic));
    palette->addItem(tr("Thermal"),static_cast<int>(WaterfallPalette::Thermal));
    palette->addItem(tr("Grayscale"),static_cast<int>(WaterfallPalette::Grayscale));
    savedIndex(palette,QStringLiteral("waterfall/palette"),0);
    auto* waterfallLow=new QSpinBox(waterfallPanel); waterfallLow->setObjectName(QStringLiteral("waterfallLow"));
    auto* waterfallHigh=new QSpinBox(waterfallPanel); waterfallHigh->setObjectName(QStringLiteral("waterfallHigh"));
    waterfallLow->setRange(-150,9); waterfallHigh->setRange(-149,10);
    waterfallLow->setValue(std::clamp(fftSettings.value(QStringLiteral("waterfall/low"),-100).toInt(),-150,9));
    waterfallHigh->setValue(std::clamp(fftSettings.value(QStringLiteral("waterfall/high"),-35).toInt(),waterfallLow->value()+1,10));
    waterfallLow->setMaximum(waterfallHigh->value()-1); waterfallHigh->setMinimum(waterfallLow->value()+1);
    waterfallLow->setToolTip(tr("Waterfall minimum level (dBFS/bin)")); waterfallHigh->setToolTip(tr("Waterfall maximum level (dBFS/bin)"));
    auto* speed=new QComboBox(waterfallPanel); speed->setObjectName(QStringLiteral("waterfallSpeed"));
    for(int n:{5,10,15}) speed->addItem(QString::number(n),n);
    savedIndex(speed,QStringLiteral("waterfall/speed"),15);
    waterfallControls->addWidget(palette);
    waterfallControls->addWidget(new QLabel(tr("Min dB"),waterfallPanel)); waterfallControls->addWidget(waterfallLow);
    waterfallControls->addWidget(new QLabel(tr("Max dB"),waterfallPanel)); waterfallControls->addWidget(waterfallHigh);
    waterfallControls->addWidget(new QLabel(tr("Rows/s"),waterfallPanel)); waterfallControls->addWidget(speed);
    waterfallControls->addStretch();
    waterfallControls->setObjectName(QStringLiteral("waterfallControls"));centerRowContents(waterfallControls);
    waterfallLayout->addLayout(waterfallControls);
    auto* waterfall=new WaterfallWidget(spectrumWidget_,waterfallPanel);
    waterfall->setObjectName(QStringLiteral("waterfallWidget"));
    waterfallLayout->addWidget(waterfall,1);
    const auto waterfallSettings=[waterfall,palette,waterfallLow,waterfallHigh,speed] {
        waterfallLow->setMaximum(waterfallHigh->value()-1); waterfallHigh->setMinimum(waterfallLow->value()+1);
        waterfall->setLevels(waterfallLow->value(),waterfallHigh->value());
        waterfall->setPalette(static_cast<WaterfallPalette>(palette->currentData().toInt()));
        waterfall->setRowsPerSecond(speed->currentData().toInt());
        QSettings s; s.setValue(QStringLiteral("waterfall/low"),waterfallLow->value()); s.setValue(QStringLiteral("waterfall/high"),waterfallHigh->value());
        s.setValue(QStringLiteral("waterfall/palette"),palette->currentData()); s.setValue(QStringLiteral("waterfall/speed"),speed->currentData());
    };
    connect(waterfallLow,&QSpinBox::valueChanged,this,waterfallSettings); connect(waterfallHigh,&QSpinBox::valueChanged,this,waterfallSettings);
    connect(palette,&QComboBox::currentIndexChanged,this,waterfallSettings); connect(speed,&QComboBox::currentIndexChanged,this,waterfallSettings);
    waterfallSettings();
    displaySplit->addWidget(waterfallPanel);
    displaySplit->setChildrenCollapsible(false);
    // Give the space freed by the merged control row to the spectrum.
    displaySplit->setStretchFactor(0,1); displaySplit->setStretchFactor(1,0);
    const auto savedSplit=fftSettings.value(QStringLiteral("waterfall/splitter")).toByteArray();
    if(savedSplit.isEmpty() || !displaySplit->restoreState(savedSplit)) displaySplit->setSizes({220,std::max(200,initialHeight-392)});
    connect(displaySplit,&QSplitter::splitterMoved,this,[displaySplit] {QSettings().setValue(QStringLiteral("waterfall/splitter"),displaySplit->saveState());});
    spectrumLayout->addWidget(displaySplit,1);
    spectrumWidget_->setZoomFactor(fftZoom->currentData().toInt());
    connect(fftZoom,&QComboBox::currentIndexChanged,this,[this,fftZoom] {
        if(fftZoom->currentData().toInt()==0) {
            applyBandView();
            if(!spectrumWidget_->bandViewActive()) {const QSignalBlocker blocker(fftZoom);fftZoom->setCurrentIndex(fftZoom->findData(1));}
        } else spectrumWidget_->setZoomFactor(fftZoom->currentData().toInt());
    });
    connect(spectrumWidget_,&SpectrumWidget::zoomChanged,this,[fftZoom](int factor) {
        const QSignalBlocker blocker(fftZoom);
        fftZoom->setCurrentIndex(fftZoom->findData(factor));
        if(factor>0) QSettings().setValue(QStringLiteral("fft/zoom"),factor);
    });
    split->addWidget(spectrumPanel);
    auto* controlScroll = new QScrollArea(split);
    controlScroll->setObjectName(QStringLiteral("receiverControls"));
    controlScroll->setMinimumWidth(300);
    controlScroll->setWidgetResizable(true);
    controlScroll->setFrameShape(QFrame::NoFrame);
    auto* controls = new QWidget(controlScroll);
    auto* controlLayout = new QVBoxLayout(controls);
    controlLayout->setContentsMargins(0,0,0,0);
    controlScroll->setWidget(controls);
    split->addWidget(controlScroll);
    split->setCollapsible(0,false);
    split->setCollapsible(1,false);
    split->setStretchFactor(0,1);
    split->setStretchFactor(1,0);
    split->setSizes({std::max(1,initialWidth-320),300});
    outer->addWidget(split,1);
    connect(spectrumWidget_,&SpectrumWidget::frequencySelected,this,[this](double hz) {
        if(!receiveFrequency_->isEnabled()) return;
        const auto clicked=static_cast<qint64>(std::llround(hz));
        const auto chosen=std::find_if(bands_.begin(),bands_.end(),[&](const BandPlan& b){return b.id==explicitBandId_ && b.contains(clicked);});
        const auto* band=chosen!=bands_.end()?&*chosen:bandAt(bands_,clicked);
        if(band) if(const auto snapped=snapBandFrequency(*band,clicked)) hz=static_cast<double>(*snapped);
        receiveFrequency_->setFrequency(hz);
        submitTuning(); // Identical validation, hardware and DSP policy as typed tuning.
    });
    receiveFrequency_->stepRequested=[this](int direction) {
        const auto hz=receiveFrequency_->frequency();if(!hz || !receiveFrequency_->isEnabled())return;
        const auto chosen=std::find_if(bands_.begin(),bands_.end(),[&](const BandPlan& b){return b.id==activeBandId_ && b.contains(*hz);});
        const auto* band=chosen!=bands_.end()?&*chosen:bandAt(bands_,*hz);
        if(!band)return;
        if(const auto next=stepBandFrequency(*band,*hz,direction)) {receiveFrequency_->setFrequency(static_cast<double>(*next));submitTuning();}
    };
    connect(tune_, &QPushButton::clicked, this, &MainWindow::submitTuning);
    connect(receiveFrequency_, &QLineEdit::returnPressed, this, &MainWindow::submitTuning);
    connect(receiveFrequency_, &QLineEdit::textChanged, this, [this] { refreshControls(); });
    connect(centerOnReceive_, &QPushButton::clicked, this, [this] { send({Operation::CenterOnReceive, 0, {}, {}}); });
    auto* iqGroup = new QGroupBox(tr("IQ acquisition"), central);
    auto* iqLayout = new QVBoxLayout(iqGroup);
    iqStatus_ = new QLabel(tr("Stopped"), iqGroup);
    iqStatus_->setObjectName(QStringLiteral("iqStreamStatus"));
    iqStatus_->setWordWrap(true); iqStatus_->setTextFormat(Qt::PlainText);
    iqLayout->addWidget(iqStatus_);
    iqCounters_ = new QLabel(iqGroup);
    iqCounters_->setObjectName(QStringLiteral("iqCounters"));
    iqCounters_->setWordWrap(true);
    iqLayout->addWidget(iqCounters_);
    auto* diagnostics = new QDialog(this);
    diagnostics->setObjectName(QStringLiteral("diagnosticsWindow"));
    diagnostics->setWindowTitle(tr("Diagnostics"));
    diagnostics->resize(560,360);
    auto* diagnosticLayout = new QVBoxLayout(diagnostics);
    diagnosticLayout->addWidget(tuningDetails_);
    diagnosticLayout->addWidget(iqGroup);
    demodStatus_=new QLabel(tr("Demodulation stopped"),diagnostics);
    demodStatus_->setObjectName(QStringLiteral("demodStatus"));
    demodStatus_->setWordWrap(true);
    demodStatus_->setTextFormat(Qt::PlainText);
    diagnosticLayout->addWidget(demodStatus_);
    diagnosticLayout->addStretch();

    auto* waterfallAction=viewMenu->addAction(tr("Show waterfall"));
    waterfallAction->setObjectName(QStringLiteral("showWaterfall")); waterfallAction->setCheckable(true);
    const bool waterfallVisible=fftSettings.value(QStringLiteral("waterfall/visible"),true).toBool();
    waterfallAction->setChecked(waterfallVisible); waterfallPanel->setVisible(waterfallVisible); waterfall->setCollecting(waterfallVisible);
    connect(waterfallAction,&QAction::toggled,this,[waterfallPanel,waterfall](bool visible) {
        waterfallPanel->setVisible(visible); waterfall->setCollecting(visible); QSettings().setValue(QStringLiteral("waterfall/visible"),visible);
    });
    auto* diagnosticsAction=viewMenu->addAction(tr("Diagnostics…"));
    diagnosticsAction->setObjectName(QStringLiteral("showDiagnostics"));
    connect(diagnosticsAction,&QAction::triggered,this,[diagnostics] {
        if(diagnostics->isMinimized()) diagnostics->showNormal();
        else diagnostics->show();
        diagnostics->raise();diagnostics->activateWindow();
    });
    auto* fontMenu=viewMenu->addMenu(tr("Font size"));
    auto* fontActions=new QActionGroup(this);
    fontActions->setExclusive(true);
    const auto baseFont=font();
    const auto applyFont=[this,baseFont](int reduction) {
        auto adjusted=baseFont;
        if(reduction>0) {
            if(adjusted.pointSizeF()>0) adjusted.setPointSizeF(std::max(1.0,adjusted.pointSizeF()-reduction));
            else if(adjusted.pixelSize()>0) adjusted.setPixelSize(std::max(1,adjusted.pixelSize()-reduction));
        }
        setFont(adjusted);
    };
    QSettings fontSettings;
    const int savedFontStep=fontSettings.value(QStringLiteral("view/fontSizeStep"),fontSettings.value(QStringLiteral("view/smallFont"),false).toBool()?1:0).toInt();
    const int fontStep=std::clamp(savedFontStep,0,2);
    for(const auto& [label,step,name]:std::initializer_list<std::tuple<QString,int,const char*>>{
        {tr("Standard"),0,"fontSizeStandard"},{tr("Small"),1,"fontSizeSmall"},{tr("Extra small"),2,"fontSizeExtraSmall"}}) {
        auto* action=fontMenu->addAction(label);
        action->setObjectName(QString::fromLatin1(name));
        action->setCheckable(true);fontActions->addAction(action);action->setChecked(step==fontStep);
        connect(action,&QAction::triggered,this,[applyFont,step]{applyFont(step);QSettings settings;settings.setValue(QStringLiteral("view/fontSizeStep"),step);settings.setValue(QStringLiteral("view/smallFont"),step>0);});
    }
    applyFont(fontStep);
    viewMenu->addSeparator();
    setS9_=viewMenu->addAction(tr("Set S9 reference…"));
    setS9_->setObjectName(QStringLiteral("setS9Reference"));
    clearS9_=viewMenu->addAction(tr("Clear S9 reference"));
    clearS9_->setObjectName(QStringLiteral("clearS9Reference"));
    connect(setS9_,&QAction::triggered,this,[this] {
        if(!sMeter_->reading()) return;
        const auto revision=meterReferenceRevision_;
        bool ok=false;
        const double reference=QInputDialog::getDouble(this,tr("S9 reference"),
            tr("Measured dBFS for a known S9 input (fixed receiver gain):"),
            std::clamp(sMeter_->reference().value_or(*sMeter_->reading()),-150.,0.),-150,0,1,&ok);
        if(ok && opened_ && !busy_ && revision==meterReferenceRevision_) sMeter_->setReference(reference);
        refreshControls();
    });
    connect(clearS9_,&QAction::triggered,this,[this] {sMeter_->setReference({}); refreshControls();});
    auto* amGroup = new MeasuredDemodGroup(tr("Demodulation"), controls);
    amGroup->setObjectName(QStringLiteral("demodGroup"));
    amGroup->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Maximum);
    auto* amLayout = new QFormLayout(amGroup);
    amLayout->setObjectName(QStringLiteral("demodForm"));
    amLayout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    amLayout->setVerticalSpacing(3);
    // Each control gets its own form so its label width does not affect other rows.
    const auto addDemodField=[amGroup,amLayout](QWidget* label,QWidget* field) {
        auto* group=new CompactFormGroup(amGroup);
        auto policy=QSizePolicy(QSizePolicy::Preferred,QSizePolicy::Preferred);
        policy.setHeightForWidth(true);group->setSizePolicy(policy);
        auto* form=new QFormLayout(group);
        form->setContentsMargins(0,0,0,0);form->setVerticalSpacing(3);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(amLayout->fieldGrowthPolicy());
        form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        form->addRow(label,field);centerFormFields(form);
        group->heightChanged=[amGroup]{amGroup->scheduleMeasurement();};
        amLayout->addRow(group);
    };
    const auto addDemodRow=[amGroup,addDemodField](const QString& text,QWidget* field) {
        addDemodField(new QLabel(text,amGroup),field);
    };
    modeButtons_=new QButtonGroup(amGroup);
    auto* modeRows=new QGridLayout;
    int modeIndex=0;
    int modeButtonWidth=0;
    for(const auto& [mode,label,name]:std::initializer_list<std::tuple<DemodMode,QString,const char*>>{
        {DemodMode::AM,tr("AM"),"modeAm"},{DemodMode::ECSS,tr("ECSS"),"modeEcss"},
        {DemodMode::CW,QStringLiteral("CW"),"modeCw"},{DemodMode::USB,tr("SSB"),"modeSsb"},{DemodMode::NBFM,tr("NFM"),"modeNfm"},
        {DemodMode::BroadcastFmMono,tr("WFM"),"modeWfm"}}) {
        auto* button=new QPushButton(label,amGroup);
        button->setCheckable(true);
        button->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        modeButtonWidth=std::max(modeButtonWidth,button->sizeHint().width());
        button->setObjectName(QString::fromLatin1(name));
        modeButtons_->addButton(button,static_cast<int>(mode));
        modeRows->addWidget(button,modeIndex/3,modeIndex%3);
        ++modeIndex;
    }
    for(int column=0;column<3;++column) {
        modeRows->setColumnMinimumWidth(column,modeButtonWidth);
        modeRows->setColumnStretch(column,1);
    }
    modeButtons_->button(static_cast<int>(DemodMode::AM))->setChecked(true);
    amLayout->addRow(modeRows);
    wfmVariant_=new QComboBox(amGroup);
    wfmVariant_->setObjectName(QStringLiteral("wfmVariant"));
    wfmVariant_->addItem(tr("Mono"),static_cast<int>(DemodMode::BroadcastFmMono));
    wfmVariant_->addItem(tr("Stereo"),static_cast<int>(DemodMode::BroadcastFmStereo));
    addDemodRow(tr("FM audio"),wfmVariant_);
    ssbVariant_=new QComboBox(amGroup);
    ssbVariant_->setObjectName(QStringLiteral("ssbVariant"));
    ssbVariant_->addItem(tr("USB"),static_cast<int>(DemodMode::USB));
    ssbVariant_->addItem(tr("LSB"),static_cast<int>(DemodMode::LSB));
    ssbVariant_->hide();
    ssbSidebandRow_=new QWidget(amGroup);ssbSidebandRow_->setObjectName(QStringLiteral("ssbSidebandRow"));
    auto* ssbButtonsLayout=new QHBoxLayout(ssbSidebandRow_);ssbButtonsLayout->setContentsMargins(0,0,0,0);ssbButtonsLayout->setSpacing(4);
    auto* ssbButtons=new QButtonGroup(ssbSidebandRow_);
    for(const auto mode:{DemodMode::LSB,DemodMode::USB}) {
        const int i=ssbVariant_->findData(static_cast<int>(mode));
        auto* button=new SidebandButton(ssbVariant_->itemText(i),ssbSidebandRow_);button->setCheckable(true);
        button->setObjectName(mode==DemodMode::USB?QStringLiteral("ssbUsbButton"):QStringLiteral("ssbLsbButton"));
        ssbButtons->addButton(button,i);ssbButtonsLayout->addWidget(button,1);
    }
    ssbButtons->button(ssbVariant_->currentIndex())->setChecked(true);
    connect(ssbVariant_,&QComboBox::currentIndexChanged,this,[ssbButtons](int index){if(auto* button=ssbButtons->button(index))button->setChecked(true);});
    addDemodRow(tr("Sideband"),ssbSidebandRow_);
    ssbLowCut_=new QSpinBox(amGroup);ssbLowCut_->setObjectName(QStringLiteral("ssbLowCut"));
    ssbLowCut_->setRange(50,1000);ssbLowCut_->setSingleStep(50);ssbLowCut_->setSuffix(tr(" Hz"));ssbLowCut_->setValue(static_cast<int>(ssbLowCutHz));
    ssbLowCut_->setKeyboardTracking(false);
    addDemodRow(tr("Low cut frequency"),ssbLowCut_);
    ssbHighCut_=new QSpinBox(amGroup);ssbHighCut_->setObjectName(QStringLiteral("ssbHighCut"));
    {const auto [minimum,maximum]=demodBandwidthRange(DemodMode::USB);ssbHighCut_->setRange(ssbLowCut_->minimum()+minimum,ssbLowCut_->maximum()+maximum);}
    ssbHighCut_->setSingleStep(50);ssbHighCut_->setSuffix(tr(" Hz"));ssbHighCut_->setValue(static_cast<int>(ssbLowCutHz)+defaultSsbBandwidthHz);
    ssbHighCut_->setKeyboardTracking(false);
    addDemodRow(tr("High cut frequency"),ssbHighCut_);
    cwBandwidth_=new QSpinBox(amGroup);cwBandwidth_->setObjectName(QStringLiteral("cwBandwidth"));
    {const auto [minimum,maximum]=demodBandwidthRange(DemodMode::CW);cwBandwidth_->setRange(minimum,maximum);}
    cwBandwidth_->setSingleStep(50);cwBandwidth_->setSuffix(tr(" Hz"));cwBandwidth_->setValue(500);
    cwBandwidth_->setKeyboardTracking(false);
    addDemodRow(tr("CW bandwidth"),cwBandwidth_);
    cwPitch_=new QSpinBox(amGroup);cwPitch_->setObjectName(QStringLiteral("cwPitch"));cwPitch_->setRange(cwPitchMinimum,cwPitchMaximum);cwPitch_->setSingleStep(10);cwPitch_->setSuffix(tr(" Hz"));cwPitch_->setValue(std::clamp(QSettings().value(QStringLiteral("demod/cwPitch"),800).toInt(),cwPitchMinimum,cwPitchMaximum));
    addDemodRow(tr("CW sidetone"),cwPitch_);
    connect(cwPitch_,qOverload<int>(&QSpinBox::valueChanged),this,[this](int value){QSettings().setValue(QStringLiteral("demod/cwPitch"),value);if(worker_)worker_->setCwPitch(value);});
    demodLayout_=amLayout;
    fmDeemphasis_=new QComboBox(amGroup);
    fmDeemphasis_->setObjectName(QStringLiteral("fmDeemphasis"));
    fmDeemphasis_->addItem(tr("50 µs"),50); fmDeemphasis_->addItem(tr("75 µs"),75);
    addDemodRow(tr("FM de-emphasis"),fmDeemphasis_);
    connect(fmDeemphasis_,&QComboBox::activated,this,[this] {
        if(demodRunning_ && isFm(configuredMode_)) {
            Command command{Operation::SetFmDeemphasis,0,{},{}};
            command.deemphasisUs=fmDeemphasis_->currentData().toDouble();
            send(std::move(command));
        }
    });
    ecssSideband_=new QComboBox(amGroup);
    ecssSideband_->setObjectName(QStringLiteral("ecssSideband"));
    ecssSideband_->addItem(QStringLiteral("DSB"),static_cast<int>(EcssSideband::Both));
    ecssSideband_->addItem(QStringLiteral("USB"),static_cast<int>(EcssSideband::Upper));
    ecssSideband_->addItem(QStringLiteral("LSB"),static_cast<int>(EcssSideband::Lower));
    ecssSideband_->hide();
    ecssSidebandGroup_=new QWidget(amGroup);ecssSidebandGroup_->setObjectName(QStringLiteral("ecssSidebandGroup"));
    ecssSidebandGroup_->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    auto* ecssSidebandLayout=new QFormLayout(ecssSidebandGroup_);
    ecssSidebandLayout->setContentsMargins(0,0,0,0);ecssSidebandLayout->setVerticalSpacing(3);
    ecssSidebandLayout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    ecssSidebandLayout->setLabelAlignment(Qt::AlignVCenter);
    ecssSidebandRow_=new QWidget(ecssSidebandGroup_);ecssSidebandRow_->setObjectName(QStringLiteral("ecssSidebandRow"));
    ecssSidebandRow_->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    auto* ecssButtonsLayout=new QHBoxLayout(ecssSidebandRow_);ecssButtonsLayout->setContentsMargins(0,0,0,0);ecssButtonsLayout->setSpacing(4);
    auto* ecssButtons=new QButtonGroup(ecssSidebandRow_);
    for(const auto sideband:{EcssSideband::Lower,EcssSideband::Upper,EcssSideband::Both}) {
        const int i=ecssSideband_->findData(static_cast<int>(sideband));
        auto* button=new SidebandButton(ecssSideband_->itemText(i),ecssSidebandRow_);button->setCheckable(true);
        button->setObjectName(QStringLiteral("ecss%1Button").arg(ecssSideband_->itemText(i)));
        ecssButtons->addButton(button,i);ecssButtonsLayout->addWidget(button,1);
    }
    ecssButtons->button(ecssSideband_->currentIndex())->setChecked(true);
    ecssSidebandLayout->addRow(tr("Sideband"),ecssSidebandRow_);centerFormFields(ecssSidebandLayout);
    amLayout->addRow(ecssSidebandGroup_);
    connect(ecssButtons,&QButtonGroup::idClicked,this,[this](int index) {
        ecssSideband_->setCurrentIndex(index);
        if(demodRunning_ && configuredMode_==DemodMode::ECSS) {
            Command command{Operation::SetEcssSideband,0,{},{}};
            command.ecssSideband=static_cast<EcssSideband>(ecssSideband_->currentData().toInt());
            send(std::move(command));
        }
    });
    connect(ecssSideband_,&QComboBox::currentIndexChanged,this,[this,ecssButtons](int index) {
        if(auto* button=ecssButtons->button(index))button->setChecked(true);
        if(amBandwidth_ && !demodRunning_) updateSpectrumPassband();
    });
    auto* bandwidthGroup=new CompactFormGroup(amGroup);bandwidthGroup->setObjectName(QStringLiteral("demodBandwidthGroup"));
    auto bandwidthPolicy=QSizePolicy(QSizePolicy::Preferred,QSizePolicy::Preferred);
    bandwidthPolicy.setHeightForWidth(true);bandwidthGroup->setSizePolicy(bandwidthPolicy);
    auto* bandwidthLayout=new QFormLayout(bandwidthGroup);bandwidthLayout->setObjectName(QStringLiteral("demodBandwidthForm"));
    bandwidthLayout->setContentsMargins(0,0,0,0);bandwidthLayout->setVerticalSpacing(3);
    bandwidthLayout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    bandwidthLayout->setFieldGrowthPolicy(amLayout->fieldGrowthPolicy());
    amBandwidth_ = new QComboBox(bandwidthGroup);
    amBandwidth_->setObjectName(QStringLiteral("amBandwidth"));
    for(int bw : demodBandwidthPresets(DemodMode::AM))
        amBandwidth_->addItem(tr("%1 kHz").arg(bw/1000),bw);
    amBandwidth_->setCurrentIndex(amBandwidth_->findData(defaultAmBandwidthHz));
    bandwidthLabel_=new QLabel(tr("RF bandwidth"),bandwidthGroup);
    bandwidthLayout->addRow(bandwidthLabel_,amBandwidth_);centerFormFields(bandwidthLayout);
    amLayout->addRow(bandwidthGroup);
    const auto changeMode=[this](DemodMode mode) {
        if(mode==configuredMode_) return;
        setConfiguredMode(mode);
        if(demodRunning_) submitDemod();
    };
    connect(modeButtons_,&QButtonGroup::idClicked,this,[this,changeMode](int id) {
        auto mode=static_cast<DemodMode>(id);
        if(isFm(mode)) mode=static_cast<DemodMode>(wfmVariant_->currentData().toInt());
        if(isSsb(mode)) mode=static_cast<DemodMode>(ssbVariant_->currentData().toInt());
        changeMode(mode);
    });
    connect(wfmVariant_,&QComboBox::activated,this,[this,changeMode] {
        changeMode(static_cast<DemodMode>(wfmVariant_->currentData().toInt()));
    });
    connect(ssbButtons,&QButtonGroup::idClicked,this,[this,changeMode](int index) {
        ssbVariant_->setCurrentIndex(index);
        changeMode(static_cast<DemodMode>(ssbVariant_->currentData().toInt()));
    });
    auto* audioGroup=new QGroupBox(tr("AF output"),controls);
    audioGroup->setObjectName(QStringLiteral("audioGroup"));
    audioGroup->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Maximum);
    auto* audioLayout=new QFormLayout(audioGroup);
    audioLayout->setObjectName(QStringLiteral("audioForm"));
    audioLayout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    audioSink_ = new QComboBox(audioGroup);
    audioSink_->setObjectName(QStringLiteral("audioSink"));
    audioSink_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    audioSink_->setMinimumContentsLength(18);
    audioSink_->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    scanAudio_ = new WrappingButton(tr("Rescan audio outputs"),audioGroup);
    scanAudio_->setObjectName(QStringLiteral("rescanAudioOutputs"));
    audioLayout->addRow(audioSink_);
    audioLayout->addRow(scanAudio_);
    refreshAudioSinks();
    auto* afFilterDialog=new QDialog(this);afFilterDialog->setObjectName(QStringLiteral("afFilterDialog"));
    afFilterDialog->setWindowTitle(tr("AF filter settings"));afFilterDialog->resize(500,200);
    auto* afFilterLayout=new QFormLayout(afFilterDialog);
    afFilterLayout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    afFilterMode_=new QLabel(afFilterDialog);afFilterMode_->setObjectName(QStringLiteral("afFilterMode"));afFilterLayout->addRow(afFilterMode_);
    afFilterEnabled_=new QCheckBox(tr("Enable AF filter"),afFilterDialog);afFilterEnabled_->setObjectName(QStringLiteral("afFilterEnabled"));
    afFilterType_=new QComboBox(afFilterDialog);afFilterType_->setObjectName(QStringLiteral("afFilterType"));
    afFilterType_->addItem(tr("Butterworth (2nd order)"),static_cast<int>(AfFilterType::Butterworth2));
    afFilterType_->addItem(tr("Inverse Chebyshev (8th order)"),static_cast<int>(AfFilterType::InverseChebyshev8));
    afFilterType_->setToolTip(tr("Each cutoff is the -3 dB point of its individual filter. The inverse Chebyshev stopband attenuation is 60 dB."));
    afFilterLow_=new QSpinBox(afFilterDialog);afFilterLow_->setObjectName(QStringLiteral("afFilterLow"));afFilterLow_->setRange(20,19000);afFilterLow_->setSuffix(tr(" Hz"));
    afFilterHigh_=new QSpinBox(afFilterDialog);afFilterHigh_->setObjectName(QStringLiteral("afFilterHigh"));afFilterHigh_->setRange(21,20000);afFilterHigh_->setSuffix(tr(" Hz"));
    const auto addAfSlider=[this,afFilterDialog,afFilterLayout](const QString& label,const char* name,QSpinBox* value,int minimum,int maximum) {
        auto* row=new QWidget(afFilterDialog);auto* layout=new QHBoxLayout(row);layout->setContentsMargins(0,0,0,0);
        auto* slider=new QSlider(Qt::Horizontal,row);slider->setObjectName(QString::fromLatin1(name));slider->setAccessibleName(label);
        slider->setRange(0,afSliderSteps);slider->setSingleStep(1);slider->setPageStep(50);
        layout->addWidget(slider,1);layout->addWidget(value);afFilterLayout->addRow(label,row);
        connect(slider,&QSlider::valueChanged,this,[slider,value,minimum,maximum](int position) {
            value->setValue(afSliderFrequency(position,minimum,maximum));
            const QSignalBlocker block(slider);slider->setValue(afSliderPosition(value->value(),minimum,maximum));
        });
        connect(value,qOverload<int>(&QSpinBox::valueChanged),this,[slider,minimum,maximum](int hz) {
            const QSignalBlocker block(slider);slider->setValue(afSliderPosition(hz,minimum,maximum));
        });
        return slider;
    };
    afFilterLayout->addRow(afFilterEnabled_);
    afFilterLayout->addRow(tr("Filter type"),afFilterType_);
    afFilterLowSlider_=addAfSlider(tr("Low cut frequency"),"afFilterLowSlider",afFilterLow_,20,19000);
    afFilterHighSlider_=addAfSlider(tr("High cut frequency"),"afFilterHighSlider",afFilterHigh_,21,20000);
    auto* afFilterAction=new QAction(tr("AF filter settings"),this);afFilterAction->setObjectName(QStringLiteral("afFilterAction"));
    file->insertAction(openSigmf_,afFilterAction);
    new WindowVisibilityToggle(afFilterAction,afFilterDialog,QKeySequence(QStringLiteral("Ctrl+L")));
    connect(afFilterEnabled_,&QCheckBox::toggled,this,[this]{saveAfFilterSettings();});
    connect(afFilterType_,&QComboBox::currentIndexChanged,this,[this]{saveAfFilterSettings();});
    connect(afFilterLow_,qOverload<int>(&QSpinBox::valueChanged),this,[this](int value){afFilterHigh_->setMinimum(value+1);saveAfFilterSettings();});
    connect(afFilterHigh_,qOverload<int>(&QSpinBox::valueChanged),this,[this]{saveAfFilterSettings();});
    loadAfFilterSettings();
    connect(scanAudio_,&QPushButton::clicked,this,&MainWindow::refreshAudioSinks);
    connect(audioSink_, &QComboBox::activated, this, [this] {
        QSettings settings; settings.setValue(QStringLiteral("audio/sink"),audioSink_->currentData());
        if(demodRunning_) send({Operation::SetAfSink,0,{},audioSink_->currentData().toString().toStdString()});
    });
    connect(amBandwidth_, &QComboBox::activated, this,[this] {
        if(demodRunning_) {
            Command command{Operation::SetDemodBandwidth,0,{},{}};
            command.bandwidthHz=amBandwidth_->currentData().toDouble();
            command.ssbLowCut=ssbLowCut_->value();
            send(std::move(command));
        }
    });
    demodBandwidthTimer_=new QTimer(this);demodBandwidthTimer_->setObjectName(QStringLiteral("demodBandwidthApplyTimer"));demodBandwidthTimer_->setSingleShot(true);demodBandwidthTimer_->setInterval(250);
    connect(demodBandwidthTimer_,&QTimer::timeout,this,&MainWindow::applyPendingDemodBandwidth);
    connect(cwBandwidth_,qOverload<int>(&QSpinBox::valueChanged),this,[this]{
        if(configuredMode_!=DemodMode::CW)return;
        const int width=cwBandwidth_->value();
        {const QSignalBlocker block(amBandwidth_);amBandwidth_->setCurrentIndex(bandwidthIndex(amBandwidth_,width,tr("%1 kHz").arg(fixedDecimal(width/1000.0))));}
        scheduleDemodBandwidth();
    });
    connect(ssbLowCut_,qOverload<int>(&QSpinBox::valueChanged),this,[this](int low){
        if(!isSsb(configuredMode_))return;
        const auto [minimum,maximum]=demodBandwidthRange(DemodMode::USB);
        const int high=std::clamp(ssbHighCut_->value(),low+minimum,low+maximum);
        updateSsbCutWidth(high-low);
        scheduleDemodBandwidth();
    });
    connect(ssbHighCut_,qOverload<int>(&QSpinBox::valueChanged),this,[this](int high){
        if(isSsb(configuredMode_)) {updateSsbCutWidth(high-ssbLowCut_->value());scheduleDemodBandwidth();}
    });
    const auto applyTypedBandwidth=[this](QSpinBox* spin,bool cw) {
        auto* edit=spin->findChild<QLineEdit*>();
        auto* timer=new QTimer(spin);timer->setSingleShot(true);timer->setInterval(300);
        connect(edit,&QLineEdit::textEdited,this,[this,timer]{demodBandwidthTextEditing_=true;timer->start();});
        connect(timer,&QTimer::timeout,this,[this,spin,edit,cw] {
            if((cw?configuredMode_==DemodMode::CW:isSsb(configuredMode_)) && edit->hasAcceptableInput()) {
                demodBandwidthTextEditing_=false;spin->interpretText();
            }
        });
        connect(spin,&QSpinBox::editingFinished,this,[this,timer]{timer->stop();demodBandwidthTextEditing_=false;});
    };
    applyTypedBandwidth(ssbLowCut_,false);applyTypedBandwidth(ssbHighCut_,false);applyTypedBandwidth(cwBandwidth_,true);
    connect(spectrumWidget_,&SpectrumWidget::passbandEdited,this,[this](int bandwidth,int lowCut){
        if(busy_)return;
        demodBandwidthTimer_->stop();pendingDemodBandwidth_.reset();
        {const QSignalBlocker a(amBandwidth_),b(ssbLowCut_);const int i=bandwidthIndex(amBandwidth_,bandwidth,tr("%1 kHz").arg(fixedDecimal(bandwidth/1000.0)));amBandwidth_->setCurrentIndex(i);ssbLowCut_->setValue(lowCut);}
        if(configuredMode_==DemodMode::CW){const QSignalBlocker block(cwBandwidth_);cwBandwidth_->setValue(bandwidth);}
        syncSsbCutControls();
        if(demodRunning_) {Command command{Operation::SetDemodBandwidth,0,{},{}};command.bandwidthHz=bandwidth;command.ssbLowCut=lowCut;send(std::move(command));}
        else updateSpectrumPassband();
    });
    connect(amBandwidth_,&QComboBox::currentIndexChanged,this,[this] {
        syncSsbCutControls();
        if(!demodRunning_) updateSpectrumPassband();
    });
    dspAgc_=new QComboBox(amGroup);
    dspAgc_->setObjectName(QStringLiteral("dspAgc"));
    dspAgc_->addItem(tr("Off"),static_cast<int>(DspAgcMode::Off));
    dspAgc_->addItem(tr("Fast"),static_cast<int>(DspAgcMode::Fast));
    dspAgc_->addItem(tr("Middle"),static_cast<int>(DspAgcMode::Middle));
    dspAgc_->addItem(tr("Slow"),static_cast<int>(DspAgcMode::Slow));
    dspAgc_->setCurrentIndex(dspAgc_->findData(static_cast<int>(savedDspAgc(configuredMode_))));
    dspAgc_->setToolTip(tr("AM and ECSS use carrier-controlled audio gain; other modes use audio-level AGC. Independent of hardware AGC and AF volume."));
    addDemodRow(tr("AGC"),dspAgc_);
    connect(dspAgc_,&QComboBox::currentIndexChanged,this,[this] {
        const auto mode=static_cast<DspAgcMode>(dspAgc_->currentData().toInt());
        QSettings().setValue(dspAgcKey(configuredMode_),static_cast<int>(mode));
        if(worker_) worker_->setDspAgc(configuredMode_,mode);
    });
    volume_ = new QSlider(Qt::Horizontal,audioGroup);
    volume_->setObjectName(QStringLiteral("afVolume"));
    volume_->setRange(mutedVolume,0); volume_->setValue(-12);
    auto* volumeValue = new QLabel(afVolumeText(volume_->value()),audioGroup);
    volumeValue->setObjectName(QStringLiteral("afVolumeValue"));
    volumeValue->setMinimumWidth(76);
    volumeValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto* volumeRow = new QHBoxLayout;
    volumeRow->addWidget(volume_,1);
    volumeRow->addWidget(volumeValue);
    volumeRow->setObjectName(QStringLiteral("volumeRow"));centerRowContents(volumeRow);
    audioLayout->addRow(tr("AF volume"),volumeRow);
    volume_->setToolTip(tr("AF gain relative to unity (0 dB); leftmost position mutes audio."));
    squelch_=new QSlider(Qt::Horizontal,amGroup);
    squelch_->setObjectName(QStringLiteral("squelch"));
    squelch_->setRange(0,100);
    auto* sqlValue=new QLabel(tr("Off"),amGroup);
    sqlValue->setObjectName(QStringLiteral("squelchValue"));
    auto* sqlRow=new QHBoxLayout;
    sqlRow->addWidget(squelch_,1); sqlRow->addWidget(sqlValue);
    sqlRow->setObjectName(QStringLiteral("squelchRowLayout"));centerRowContents(sqlRow);
    squelchRow_=new QWidget(amGroup);squelchRow_->setObjectName(QStringLiteral("squelchRow"));
    sqlRow->setContentsMargins(0,0,0,0);
    squelchRow_->setLayout(sqlRow);
    addDemodRow(tr("Squelch"),squelchRow_);
    connect(squelch_,&QSlider::valueChanged,this,[this,sqlValue](int value) {
        sqlValue->setText(value==0?tr("Off"):QStringLiteral("%1 dBFS").arg(value-100));
        if(worker_) worker_->setSquelch(value/100.0);
    });
    auto* amButtonRow=new QWidget(amGroup);
    auto* amButtons = new QHBoxLayout(amButtonRow);amButtons->setContentsMargins(0,0,0,0);amButtons->setSpacing(4);
    startDemod_ = new WrappingButton(tr("Start"),amGroup);
    startDemod_->setObjectName(QStringLiteral("startDemodButton"));
    startDemod_->setAccessibleName(tr("Start demodulation"));
    stopDemod_ = new WrappingButton(tr("Stop"),amGroup);
    stopDemod_->setObjectName(QStringLiteral("stopDemodButton"));
    stopDemod_->setAccessibleName(tr("Stop demodulation"));
    amButtons->addWidget(startDemod_,1);amButtons->addWidget(stopDemod_,1);centerRowContents(amButtons);
    demodSummary_=new QLabel(tr("Demodulation stopped"),amGroup);
    demodSummary_->setObjectName(QStringLiteral("demodSummary"));
    demodSummary_->setWordWrap(true);
    demodSummary_->setTextFormat(Qt::PlainText);
    demodSummary_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    demodSummary_->setMinimumHeight(2*demodSummary_->fontMetrics().lineSpacing());
    auto* demodActionLabel=new QLabel(QCoreApplication::translate("DemodControls","Demodulation"),amGroup);
    demodActionLabel->setObjectName(QStringLiteral("demodActionLabel"));
    addDemodField(demodActionLabel,amButtonRow);
    amLayout->addRow(demodSummary_);
    centerFormFields(amLayout);centerFormFields(audioLayout);
    // Measure size hints in a hidden mirror; the active controls are untouched.
    auto* wfmMirror=new QGroupBox(tr("Demodulation"),controls);
    wfmMirror->setObjectName(QStringLiteral("demodWfmSizeMirror"));wfmMirror->hide();
    auto* mirrorLayout=new QFormLayout(wfmMirror);
    mirrorLayout->setRowWrapPolicy(amLayout->rowWrapPolicy());
    mirrorLayout->setFieldGrowthPolicy(amLayout->fieldGrowthPolicy());
    mirrorLayout->setLabelAlignment(amLayout->labelAlignment());
    mirrorLayout->setHorizontalSpacing(amLayout->horizontalSpacing());mirrorLayout->setVerticalSpacing(amLayout->verticalSpacing());
    mirrorLayout->setContentsMargins(amLayout->contentsMargins());
    std::vector<std::pair<QWidget*,const QWidget*>> sizingRows;
    for(int row=0;row<amLayout->rowCount();++row) {
        auto* field=amLayout->itemAt(row,QFormLayout::FieldRole);
        if(!field)field=amLayout->itemAt(row,QFormLayout::SpanningRole);
        if(!field)continue;
        auto* fieldProxy=new FormSizeProxy(field,wfmMirror);
        if(auto* label=amLayout->itemAt(row,QFormLayout::LabelRole))mirrorLayout->addRow(new FormSizeProxy(label,wfmMirror),fieldProxy);
        else mirrorLayout->addRow(fieldProxy);
        sizingRows.emplace_back(fieldProxy,field->widget());
    }
    amGroup->refreshMeasurement=[amGroup,wfmMirror,mirrorLayout,sizingRows,bandwidthGroup,this] {
        demodSummary_->setMinimumHeight(2*demodSummary_->fontMetrics().lineSpacing());
        wfmMirror->setFont(amGroup->font());
        const int width=std::max(1,amGroup->width());int desired=0;
        for(const auto mode:{DemodMode::AM,DemodMode::ECSS,DemodMode::USB,DemodMode::CW,DemodMode::NBFM,DemodMode::BroadcastFmStereo}) {
            for(const auto& [proxy,widget]:sizingRows) {
                bool visible=true;
                if(widget==wfmVariant_->parentWidget() || widget==fmDeemphasis_->parentWidget())visible=isFm(mode);
                else if(widget==ssbSidebandRow_->parentWidget() || widget==ssbLowCut_->parentWidget() || widget==ssbHighCut_->parentWidget())visible=isSsb(mode);
                else if(widget==cwBandwidth_->parentWidget() || widget==cwPitch_->parentWidget())visible=mode==DemodMode::CW;
                else if(widget==ecssSidebandGroup_)visible=mode==DemodMode::ECSS;
                else if(widget==squelchRow_->parentWidget())visible=mode==DemodMode::NBFM;
                else if(widget==bandwidthGroup)visible=!isSsb(mode) && mode!=DemodMode::CW;
                mirrorLayout->setRowVisible(proxy,visible);
            }
            mirrorLayout->invalidate();wfmMirror->updateGeometry();
            const int decoration=std::max(0,wfmMirror->sizeHint().height()-mirrorLayout->sizeHint().height());
            const int formHeight=mirrorLayout->hasHeightForWidth()?mirrorLayout->heightForWidth(width):mirrorLayout->sizeHint().height();
            desired=std::max(desired,std::max(wfmMirror->sizeHint().height(),formHeight+decoration));
        }
        if(desired>0 && desired!=amGroup->minimumHeight())amGroup->setMinimumHeight(desired);
    };
    bandwidthGroup->heightChanged=[amGroup]{amGroup->scheduleMeasurement();};
    amGroup->scheduleMeasurement();
    controlLayout->addWidget(amGroup);
    controlLayout->addWidget(audioGroup);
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
    const bool initialFftVisible=QSettings().value(QStringLiteral("demodFft/visible"),available.height()>=1000).toBool();
    demodFftToggle->setChecked(initialFftVisible);fftVisible(initialFftVisible);
    connect(demodFftDc,&QCheckBox::toggled,this,[this](bool enabled) {
        QSettings().setValue(QStringLiteral("demodFft/removeDc"),enabled);if(worker_)worker_->setDemodSpectrumDcRemoval(enabled);
    });
    bookmarkWindow_=new QDialog(this);
    bookmarkWindow_->setObjectName(QStringLiteral("bookmarkWindow"));
    bookmarkWindow_->setWindowTitle(tr("Bookmarks"));
    bookmarkWindow_->resize(480,400);
    auto* bookmarkLayout=new QVBoxLayout(bookmarkWindow_);
    bookmarkList_=new QTreeWidget(bookmarkWindow_);bookmarkList_->setObjectName(QStringLiteral("bookmarkList"));
    configureBookmarkColumns(bookmarkList_,tr("Name"),tr("Frequency (Hz)"));
    bookmarkLayout->addWidget(bookmarkList_);
    editBookmarkButton_=new WrappingButton(tr("Edit selected bookmark…"),bookmarkWindow_);editBookmarkButton_->setObjectName(QStringLiteral("editSelectedBookmark"));bookmarkLayout->addWidget(editBookmarkButton_);
    connect(editBookmarkButton_,&QPushButton::clicked,this,[this]{auto* item=bookmarkList_->currentItem();if(item && item->parent())editBookmark(item->data(0,Qt::UserRole).toInt());});
    connect(bookmarkList_,&QTreeWidget::currentItemChanged,this,[this]{if(worker_)refreshControls();});
    bookmarkList_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(bookmarkList_,&QWidget::customContextMenuRequested,this,[this](const QPoint& pos){auto* item=bookmarkList_->itemAt(pos);if(!item||!item->parent()||busy_)return;const int index=item->data(0,Qt::UserRole).toInt();QMenu menu(bookmarkList_);auto* edit=menu.addAction(tr("Edit bookmark…"));auto* remove=menu.addAction(tr("Delete bookmark…"));auto* chosen=menu.exec(bookmarkList_->viewport()->mapToGlobal(pos));if(chosen==edit)editBookmark(index);else if(chosen==remove)deleteBookmark(index);});
    auto* showBookmarks=bookmarksMenu->addAction(tr("Bookmark list"));
    showBookmarks->setObjectName(QStringLiteral("showBookmarkList"));
    new WindowVisibilityToggle(showBookmarks,bookmarkWindow_,QKeySequence(QStringLiteral("Ctrl+B")));
    auto* showSpectrumBookmarks=bookmarksMenu->addAction(tr("Show bookmarks on spectrum"));
    showSpectrumBookmarks->setObjectName(QStringLiteral("showSpectrumBookmarks"));showSpectrumBookmarks->setCheckable(true);
    showSpectrumBookmarks->setChecked(QSettings().value(QStringLiteral("bookmarks/spectrumVisible"),true).toBool());
    spectrumWidget_->setBookmarksVisible(showSpectrumBookmarks->isChecked());
    connect(showSpectrumBookmarks,&QAction::toggled,this,[this](bool visible){spectrumWidget_->setBookmarksVisible(visible);QSettings().setValue(QStringLiteral("bookmarks/spectrumVisible"),visible);});
    connect(spectrumWidget_,&SpectrumWidget::bookmarkSelected,this,[this](int index){const auto store=loadBookmarks();if(index>=0 && index<store.entries.size() && !busy_ && opened_)recallBookmark(store.entries[index]);});
    connect(bookmarkList_,&QTreeWidget::itemClicked,this,[this](QTreeWidgetItem* item,int){
        if(!item || !item->parent() || busy_ || !opened_) return;
        const int index=item->data(0,Qt::UserRole).toInt();const auto store=loadBookmarks();
        if(index>=0 && index<store.entries.size()) recallBookmark(store.entries[index]);
    });
    refreshBookmarkList();
    connect(startDemod_,&QPushButton::clicked,this,&MainWindow::submitDemod);
    connect(stopDemod_,&QPushButton::clicked,this,[this] { send({Operation::StopDemod,0,{},{}}); });
    connect(volume_, &QSlider::valueChanged,this,[this,volumeValue](int value) {
        volumeValue->setText(afVolumeText(value));
        if(worker_) worker_->setVolume(afGain(value));
    });
    setupRecordingControls(spectrumPanel,spectrumLayout);
    controlLayout->addStretch(0);
    // Device settings are an independent, non-modal dock (not a second receiver).
    mainError_ = new QLabel(central);
    mainError_->setObjectName(QStringLiteral("mainDeviceError"));
    mainError_->setWordWrap(true); mainError_->setTextFormat(Qt::PlainText);
    mainError_->setTextInteractionFlags(Qt::TextSelectableByMouse); mainError_->hide();
    outer->addWidget(mainError_);
    setCentralWidget(central);

    setupDeviceSettings(file);
    rigControl_=new RigControl([this](const RigRequest& request){ return rigRequest(request); },this);
    auto* rigMenu=menuBar()->addMenu(tr("&Remote control"));
    auto* rigAction=rigMenu->addAction(tr("Enable Hamlib control (localhost)"));
    rigAction->setObjectName(QStringLiteral("rigControlAction"));
    rigAction->setCheckable(true);
    auto* rigPortAction=rigMenu->addAction(tr("Hamlib port: %1…").arg(QSettings().value(QStringLiteral("rigctl/port"),4532).toUInt()));
    rigPortAction->setObjectName(QStringLiteral("rigPortAction"));
    rigPortAction->setToolTip(tr("Stop Hamlib control before changing the listening port."));
    connect(rigPortAction,&QAction::triggered,this,[this,rigPortAction] {
        auto* dialog=new QInputDialog(this);
        dialog->setObjectName(QStringLiteral("rigPortDialog"));
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowModality(Qt::WindowModal);
        dialog->setWindowTitle(tr("Hamlib listening port"));
        dialog->setLabelText(tr("TCP port (localhost only)"));
        dialog->setInputMode(QInputDialog::IntInput);
        dialog->setIntRange(1,65535);
        dialog->setIntValue(std::clamp(QSettings().value(QStringLiteral("rigctl/port"),4532).toInt(),1,65535));
        connect(dialog,&QInputDialog::intValueSelected,this,[rigPortAction](int port) {
            QSettings().setValue(QStringLiteral("rigctl/port"),port);
            rigPortAction->setText(tr("Hamlib port: %1…").arg(port));
        });
        dialog->open();
    });
    connect(rigAction,&QAction::toggled,this,[this,rigAction,rigPortAction](bool enabled) {
        if(!enabled) { QSettings().setValue(QStringLiteral("rigctl/enabled"),false);rigControl_->stop(); rigPortAction->setEnabled(true); return; }
        QSettings settings;
        const auto port=settings.value(QStringLiteral("rigctl/port"),4532).toUInt();
        if(port>65535 || !rigControl_->start(static_cast<quint16>(port))) {
            const QSignalBlocker blocker(rigAction); rigAction->setChecked(false);
            mainError_->setText(tr("Hamlib control could not listen: %1").arg(rigControl_->errorString()));
            mainError_->show();
            rigPortAction->setEnabled(true);
        } else {
            QSettings().setValue(QStringLiteral("rigctl/enabled"),true);
            rigPortAction->setEnabled(false);
            mainError_->hide();
            statusBar()->showMessage(tr("Hamlib control: 127.0.0.1:%1").arg(rigControl_->port()));
        }
    });
    if(QSettings().value(QStringLiteral("rigctl/enabled"),false).toBool())
        QTimer::singleShot(0,this,[rigAction]{rigAction->setChecked(true);});
    setupLanguageMenu();
    auto* helpMenu=menuBar()->addMenu(tr("&Help"));
    helpMenu->setObjectName(QStringLiteral("helpMenu"));
    auto* aboutAction=helpMenu->addAction(tr("About Quadrawave"));
    aboutAction->setObjectName(QStringLiteral("aboutQuadrawaveAction"));
    connect(aboutAction,&QAction::triggered,this,[this] {
        auto* box=new QMessageBox(QMessageBox::Information,tr("About Quadrawave"),{},QMessageBox::Ok,this);
        box->setObjectName(QStringLiteral("aboutQuadrawaveDialog"));
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->setTextFormat(Qt::RichText);
        box->setText(QStringLiteral("<h3>Quadrawave</h3><p>%1<br>%2</p><p>%3<br>%4</p><p><a href=\"https://github.com/jg8nid/quadrawave\">https://github.com/jg8nid/quadrawave</a></p>")
            .arg(tr("Version %1").arg(QCoreApplication::applicationVersion()).toHtmlEscaped(),
                 tr("Software-defined radio receiver.").toHtmlEscaped(),
                 QStringLiteral("Copyright © 2026 Mitsuyasu Ichimura (JG8NID)"),
                 tr("Licensed under GNU GPL version 3 or later.").toHtmlEscaped()));
        box->open();
    });
    auto* aboutQtAction=helpMenu->addAction(tr("About Qt"));
    aboutQtAction->setObjectName(QStringLiteral("aboutQtAction"));
    connect(aboutQtAction,&QAction::triggered,this,[this]{QMessageBox::aboutQt(this,tr("About Qt"));});
    deviceStatus_ = new QLabel(tr("No receiver attached"), this);
    deviceStatus_->setObjectName(QStringLiteral("deviceConnectionStatus"));
    deviceStatus_->setTextFormat(Qt::PlainText);
    statusBar()->addPermanentWidget(deviceStatus_, 1);
    streamSummary_=new QLabel(this);
    streamSummary_->setTextFormat(Qt::PlainText);
    statusBar()->addPermanentWidget(streamSummary_);
    worker_ = std::make_unique<DeviceWorker>([this](Reply reply) {
        // Queue a copyable value to the GUI event loop; never access widgets here.
        QMetaObject::invokeMethod(this, [this, reply = std::move(reply)]() mutable { receive(std::move(reply)); }, Qt::QueuedConnection);
    });
    worker_->setAfFilter({afFilterEnabled_->isChecked(),afFilterLow_->value(),afFilterHigh_->value(),static_cast<AfFilterType>(afFilterType_->currentData().toInt())});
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
    const auto updateFft=[this,fftSize,fftWindow] {
        const SpectrumConfig config{static_cast<std::size_t>(fftSize->currentData().toInt()),
                                     static_cast<SpectrumWindow>(fftWindow->currentData().toInt())};
        worker_->setSpectrumConfig(config);
        spectrumWidget_->setFrame({});
        QSettings settings;
        settings.setValue(QStringLiteral("fft/size"),static_cast<int>(config.size));
        settings.setValue(QStringLiteral("fft/window"),static_cast<int>(config.window));
    };
    connect(fftSize,&QComboBox::currentIndexChanged,this,updateFft);
    connect(fftWindow,&QComboBox::currentIndexChanged,this,updateFft);
    updateFft();
    for(std::size_t index=0;index<demodModeCount;++index) {
        const auto mode=static_cast<DemodMode>(index);
        worker_->setDspAgc(mode,savedDspAgc(mode));
    }
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &MainWindow::renderStreamStatus);
    timer->start(250);
    auto* meterTimer=new QTimer(this);
    connect(meterTimer,&QTimer::timeout,this,[this] {
        const auto state=worker_->streamStatus();
        sMeter_->setReading(!busy_ && state.active && state.demodRequested && state.demod.active && state.demod.error.empty()
            ?state.demod.signalPowerDbfs:std::nullopt);
        setS9_->setEnabled(!busy_ && sMeter_->reading().has_value());
        clearS9_->setEnabled(sMeter_->reference().has_value());
    });
    meterTimer->start(100);
    auto* spectrumTimer=new QTimer(this);
    connect(spectrumTimer,&QTimer::timeout,this,[this,fftSize,fftWindow] {
        auto frame=worker_->spectrumFrame();
        const SpectrumConfig requested{static_cast<std::size_t>(fftSize->currentData().toInt()),static_cast<SpectrumWindow>(fftWindow->currentData().toInt())};
        if(!opened_ || !tuningState_ || !tuningState_->centerHz ||
           (frame && (frame->centerHz!=*tuningState_->centerHz ||
            !deviceSnapshot_ || deviceSnapshot_->tuning.sampleRateHz!=frame->sampleRateHz || frame->config!=requested))) frame.reset();
        spectrumWidget_->setFrame(std::move(frame));
    });
    spectrumTimer->setTimerType(Qt::PreciseTimer);
    spectrumTimer->start(16);
    renderStreamStatus();
    renderSettings(std::nullopt);
    renderTuning(std::nullopt);
    {
        QSettings settings;
        const auto savedMode=settings.value(QStringLiteral("demod/mode"),static_cast<int>(DemodMode::AM)).toInt();
        if(savedMode>=0 && savedMode<static_cast<int>(demodModeCount)) setConfiguredMode(static_cast<DemodMode>(savedMode));
        const auto widthSetting=[&](const char* key,int fallback,DemodMode mode){const auto [low,high]=demodBandwidthRange(mode);return std::clamp(settings.value(QLatin1String(key),fallback).toInt(),low,high);};
        lastAmBandwidth_=widthSetting("demod/amBandwidth",lastAmBandwidth_,DemodMode::AM);
        lastEcssBandwidth_=widthSetting("demod/ecssBandwidth",lastEcssBandwidth_,DemodMode::ECSS);
        lastSsbBandwidth_=widthSetting("demod/ssbBandwidth",lastSsbBandwidth_,DemodMode::USB);
        lastNbfmBandwidth_=widthSetting("demod/nbfmBandwidth",lastNbfmBandwidth_,DemodMode::NBFM);
        lastFmBandwidth_=widthSetting("demod/fmBandwidth",lastFmBandwidth_,DemodMode::BroadcastFmMono);
        lastCwBandwidth_=widthSetting("demod/cwBandwidth",lastCwBandwidth_,DemodMode::CW);
        const int width=settings.value(QStringLiteral("demod/bandwidth"),amBandwidth_->currentData()).toInt();
        if(validDemodBandwidth(configuredMode_,width))selectDemod(configuredMode_,width);
        const int side=ecssSideband_->findData(settings.value(QStringLiteral("demod/ecssSideband"),0));if(side>=0)ecssSideband_->setCurrentIndex(side);
        {const QSignalBlocker block(ssbLowCut_);ssbLowCut_->setValue(std::clamp(settings.value(QStringLiteral("demod/ssbLowCut"),settings.contains(QStringLiteral("demod/ssbBandwidth"))?300:static_cast<int>(ssbLowCutHz)).toInt(),50,1000));}
        syncSsbCutControls();
        const int deemphasis=fmDeemphasis_->findData(settings.value(QStringLiteral("demod/deemphasis"),50));if(deemphasis>=0)fmDeemphasis_->setCurrentIndex(deemphasis);
        volume_->setValue(std::clamp(settings.value(QStringLiteral("audio/volume"),-12).toInt(),mutedVolume,0));
        squelch_->setValue(std::clamp(settings.value(QStringLiteral("demod/squelch"),0).toInt(),0,100));
        worker_->setVolume(afGain(volume_->value()));worker_->setSquelch(squelch_->value()/100.0);worker_->setCwPitch(cwPitch_->value());
    }
    notice_->setText(tr("Select Scan to discover available receivers. No IQ stream is started."));
    refreshControls();
    statusBar()->showMessage(tr("Ready"));
    autoAttachId_=QSettings().value(QStringLiteral("startup/lastReceiverId")).toString();
    if(!autoAttachId_.isEmpty()) send({Operation::Scan,0,{},{}});
}
void MainWindow::loadAfFilterSettings() {
    const auto key=QStringLiteral("afFilter/%1/").arg(static_cast<int>(configuredMode_));QSettings settings;
    QString modeName;
    switch(configuredMode_) {
    case DemodMode::AM:modeName=QStringLiteral("AM");break;
    case DemodMode::ECSS:modeName=QStringLiteral("ECSS");break;
    case DemodMode::USB:modeName=QStringLiteral("USB");break;
    case DemodMode::LSB:modeName=QStringLiteral("LSB");break;
    case DemodMode::CW:modeName=QStringLiteral("CW");break;
    case DemodMode::NBFM:modeName=QStringLiteral("NFM");break;
    case DemodMode::BroadcastFmMono:modeName=QStringLiteral("WFM · ")+tr("Mono");break;
    case DemodMode::BroadcastFmStereo:modeName=QStringLiteral("WFM · ")+tr("Stereo");break;
    }
    afFilterMode_->setText(tr("Mode: %1").arg(modeName));
    const int defaultLow=configuredMode_==DemodMode::NBFM?300:50;
    const int defaultHigh=isFm(configuredMode_)?15000:configuredMode_==DemodMode::AM || configuredMode_==DemodMode::ECSS?4500:3000;
    const QSignalBlocker a(afFilterEnabled_),b(afFilterLow_),c(afFilterHigh_),d(afFilterType_);
    const int low=std::clamp(settings.value(key+QStringLiteral("low"),defaultLow).toInt(),20,19000);
    const int high=std::clamp(settings.value(key+QStringLiteral("high"),defaultHigh).toInt(),low+1,20000);
    afFilterLow_->setValue(low);afFilterHigh_->setMinimum(low+1);afFilterHigh_->setValue(high);
    {const QSignalBlocker lowBlock(afFilterLowSlider_),highBlock(afFilterHighSlider_);
     afFilterLowSlider_->setValue(afSliderPosition(low,20,19000));afFilterHighSlider_->setValue(afSliderPosition(high,21,20000));}
    afFilterEnabled_->setChecked(settings.value(key+QStringLiteral("enabled"),false).toBool());
    const int type=afFilterType_->findData(settings.value(key+QStringLiteral("type"),static_cast<int>(AfFilterType::Butterworth2)).toInt());
    afFilterType_->setCurrentIndex(type>=0?type:0);
    if(worker_)worker_->setAfFilter({afFilterEnabled_->isChecked(),low,high,static_cast<AfFilterType>(afFilterType_->currentData().toInt())});
}
void MainWindow::saveAfFilterSettings() {
    const auto key=QStringLiteral("afFilter/%1/").arg(static_cast<int>(configuredMode_));QSettings settings;
    settings.setValue(key+QStringLiteral("enabled"),afFilterEnabled_->isChecked());
    settings.setValue(key+QStringLiteral("low"),afFilterLow_->value());settings.setValue(key+QStringLiteral("high"),afFilterHigh_->value());
    settings.setValue(key+QStringLiteral("type"),afFilterType_->currentData());
    if(worker_)worker_->setAfFilter({afFilterEnabled_->isChecked(),afFilterLow_->value(),afFilterHigh_->value(),static_cast<AfFilterType>(afFilterType_->currentData().toInt())});
}
void MainWindow::refreshAudioSinks() {
    QSettings settings;
    const bool hasBackend=platformAfAvailable();
    const auto previous = audioSink_->currentIndex()>=0 ? audioSink_->currentData().toString()
        : settings.value(QStringLiteral("audio/sink"),hasBackend?QStringLiteral("default"):QStringLiteral("null")).toString();
    audioSink_->clear();
    if(hasBackend) audioSink_->addItem(tr("System default"),QStringLiteral("default"));
    audioSink_->addItem(tr("Null (discard audio)"),QStringLiteral("null"));
    for(const auto& device:enumerateAfDevices()) audioSink_->addItem(q(device.name),q(device.id));
    if(!hasBackend) { audioSink_->setCurrentIndex(audioSink_->findData(QStringLiteral("null"))); return; }
    int index=audioSink_->findData(previous);
    if(index<0) { audioSink_->addItem(tr("%1 (unavailable)").arg(previous),previous); index=audioSink_->count()-1; }
    audioSink_->setCurrentIndex(index);
}
void MainWindow::setupLanguageMenu() {
    QSettings startupSettings;
    const auto initial = readUiLanguage(startupSettings);
    auto* menu = menuBar()->addMenu(tr("&Language"));
    menu->setObjectName(QStringLiteral("languageMenu"));
    auto* group = new QActionGroup(menu);
    group->setExclusive(true);
    const auto addLanguage = [&](const QString& code, const QString& name) {
        auto* action = menu->addAction(name);
        action->setObjectName(QStringLiteral("language:") + code);
        action->setData(code);
        action->setCheckable(true);
        group->addAction(action);
        action->setChecked(initial == code);
        return action;
    };
    addLanguage(QStringLiteral("system"), tr("System default"));
    addLanguage(QStringLiteral("en"), QStringLiteral("English"));
    const auto catalogs = catalogLanguages(translationsDirectory());
    if (!catalogs.isEmpty()) menu->addSeparator();
    for (const auto& code : catalogs) addLanguage(code, languageDisplayName(code));
    if (initial != QStringLiteral("system") && initial != QStringLiteral("en") && !catalogs.contains(initial)) {
        auto* missing = addLanguage(initial, tr("%1 (catalog unavailable; English fallback)").arg(initial));
        missing->setEnabled(false);
    }
    connect(group, &QActionGroup::triggered, this, [this, group, initial, selected = initial](QAction* action) mutable {
        const auto next = action->data().toString();
        if (next == selected) return;
        QSettings settings;
        if (!writeUiLanguage(settings, next)) {
            for (auto* option : group->actions())
                if (option->data().toString() == selected) option->setChecked(true);
            QMessageBox::warning(this, tr("Language"), tr("Could not save the display language preference."));
            return;
        }
        selected = next;
        const bool restored = next == initial;
        auto* notice = new QMessageBox(restored?QMessageBox::Information:QMessageBox::Question,
            restored ? tr("Language") : tr("Restart required"),
            restored ? tr("The original language preference has been restored. No restart is needed.")
                     : tr("Restart Quadrawave now to change the display language? Active demodulation and recording will stop."),
            restored?QMessageBox::Ok:QMessageBox::StandardButtons(QMessageBox::Yes | QMessageBox::No), this);
        if(!restored) {
            notice->setDefaultButton(QMessageBox::Yes);
            notice->button(QMessageBox::Yes)->setText(tr("Restart now"));
            notice->button(QMessageBox::No)->setText(tr("Later"));
            connect(notice,&QMessageBox::finished,this,[this](int result) {
                if(result==QMessageBox::Yes) emit restartRequested();
            });
        }
        notice->setObjectName(QStringLiteral("languageNotice"));
        notice->setAttribute(Qt::WA_DeleteOnClose);
        notice->open();
    });
}

MainWindow::~MainWindow() {
    if(!importedSettings_ && !pendingReset_)saveCurrentSettings();
    rigControl_->stop();
    worker_.reset(); // Finish recording and release hardware before a language restart.
    if(importedSettings_ && !restoreSettings(*importedSettings_))
        QMessageBox::critical(nullptr,tr("Import"),tr("Could not save the imported settings."));
    if(pendingReset_ && !resetSettings(pendingReset_->bookmarks,pendingReset_->bands))
        QMessageBox::critical(nullptr,tr("Reset all settings"),tr("Could not reset the settings. Some data may not have been reset."));
}
void MainWindow::saveCurrentSettings() {
    QSettings settings;
    const auto currentWidth=amBandwidth_->currentData().toInt();
    if(isFm(configuredMode_))lastFmBandwidth_=currentWidth;
    else if(isSsb(configuredMode_))lastSsbBandwidth_=currentWidth;
    else if(configuredMode_==DemodMode::NBFM)lastNbfmBandwidth_=currentWidth;
    else if(configuredMode_==DemodMode::ECSS)lastEcssBandwidth_=currentWidth;
    else if(configuredMode_==DemodMode::CW)lastCwBandwidth_=currentWidth;
    else lastAmBandwidth_=currentWidth;
    settings.setValue(QStringLiteral("demod/amBandwidth"),lastAmBandwidth_);
    settings.setValue(QStringLiteral("demod/ecssBandwidth"),lastEcssBandwidth_);
    settings.setValue(QStringLiteral("demod/ssbBandwidth"),lastSsbBandwidth_);
    settings.setValue(QStringLiteral("demod/nbfmBandwidth"),lastNbfmBandwidth_);
    settings.setValue(QStringLiteral("demod/fmBandwidth"),lastFmBandwidth_);
    settings.setValue(QStringLiteral("demod/cwBandwidth"),lastCwBandwidth_);
    settings.setValue(QStringLiteral("demod/cwPitch"),cwPitch_->value());
    settings.setValue(QStringLiteral("demod/mode"),static_cast<int>(configuredMode_));
    settings.setValue(QStringLiteral("demod/bandwidth"),amBandwidth_->currentData());
    settings.setValue(QStringLiteral("demod/ecssSideband"),ecssSideband_->currentData());
    settings.setValue(QStringLiteral("demod/ssbLowCut"),ssbLowCut_->value());
    settings.setValue(QStringLiteral("demod/deemphasis"),fmDeemphasis_->currentData());
    settings.setValue(QStringLiteral("demod/squelch"),squelch_->value());
    settings.setValue(QStringLiteral("audio/volume"),volume_->value());
    if(opened_ && deviceSnapshot_ && !deviceSnapshot_->playback && !attachedProfileId_.isEmpty())
        settings.setValue(QStringLiteral("startup/lastReceiverId"),attachedProfileId_);
    else settings.remove(QStringLiteral("startup/lastReceiverId"));
    settings.sync();
}
void MainWindow::send(Command command) {
    if (busy_) return;
    if(command.operation==Operation::OpenSigmf && deviceSnapshot_ && !deviceSnapshot_->playback &&
       !saveDeviceProfile(*deviceSnapshot_,attachedProfileId_.toStdString(),tuningState_?tuningState_->receiveHz:std::nullopt)) {
        mainError_->setText(tr("Could not save the receiver settings profile."));mainError_->show();return;
    }
    if(command.operation==Operation::Tune || command.operation==Operation::CenterOnReceive || command.operation==Operation::Open || command.operation==Operation::ResumeReceiver ||
       command.operation==Operation::StartDemod || command.operation==Operation::SetDemodBandwidth || command.operation==Operation::SetEcssSideband) {
        command.offsetMode=static_cast<OffsetMode>(iqOffsetMode_->currentData().toInt());command.fixedOffsetHz=iqOffsetFixed_->value();
        if(command.operation==Operation::Tune && pendingBookmarkTune_) {
            const auto& b=*pendingBookmarkTune_;
            command.bookmarkTune=true;command.mode=b.mode;command.bandwidthHz=b.bandwidth;command.ssbLowCut=b.ssbLowCut;
            command.ecssSideband=static_cast<EcssSideband>(b.sideband);command.deemphasisUs=b.deemphasis;
        } else if(command.operation!=Operation::StartDemod && command.operation!=Operation::SetDemodBandwidth && command.operation!=Operation::SetEcssSideband) {
            command.mode=configuredMode_;command.bandwidthHz=amBandwidth_->currentData().toDouble();command.ssbLowCut=ssbLowCut_->value();
            command.ecssSideband=static_cast<EcssSideband>(ecssSideband_->currentData().toInt());
        }
        if(command.operation==Operation::SetDemodBandwidth) {command.mode=configuredMode_;command.ecssSideband=static_cast<EcssSideband>(ecssSideband_->currentData().toInt());command.ssbLowCut=ssbLowCut_->value();}
    }
    if(command.operation==Operation::Write) {
        auto* focused=qobject_cast<QSlider*>(QApplication::focusWidget());
        const QString restore=focused && scroll_->isAncestorOf(focused) && focused->objectName()==q(command.id)
            ?focused->objectName():QString{};
        scroll_->setProperty("pendingGainSliderFocus",restore);
    }
    // ADC-relative reference is not valid after hardware settings change.
    if(command.operation==Operation::Open ||
       command.operation==Operation::Close || command.operation==Operation::SelectChannel ||
       command.operation==Operation::Write) { sMeter_->setReference({}); ++meterReferenceRevision_; }
    sMeter_->setReading({});
    pendingOperation_=command.operation;
    if(command.operation==Operation::StartRecording || command.operation==Operation::StartAudioRecording) {
        auto& details=command.operation==Operation::StartAudioRecording?audioDetails_:iqDetails_;
        details.started=QDateTime::currentDateTime();details.timer.start();details.elapsedMs=0;details.running=false;details.startFailed=false;details.error.clear();
        details.format=command.operation==Operation::StartAudioRecording?audioRecordingFormat_->currentText():recordingFormat_->currentText();
    }
    busy_ = true; refreshControls();
    mainError_->hide();
    statusBar()->showMessage(tr("Working…"));
    worker_->submit(std::move(command));
}
void MainWindow::refreshControls() {
    if(!demodRunning_) updateSpectrumPassband();
    setS9_->setEnabled(!busy_ && sMeter_->reading().has_value());
    clearS9_->setEnabled(sMeter_->reference().has_value());
    const bool playback=deviceSnapshot_ && deviceSnapshot_->playback;
    const bool recordingBusy = recordingPhase_ == RecordingPhase::Recording || recordingPhase_ == RecordingPhase::Finalizing;
    const bool audioRecordingBusy=audioRecordingPhase_==RecordingPhase::Recording || audioRecordingPhase_==RecordingPhase::Finalizing;
    openSigmf_->setEnabled(!busy_ && !playback && !recordingBusy && !audioRecordingBusy);
    restartSigmf_->setEnabled(!busy_ && playback);
    resumeReceiver_->setEnabled(!busy_ && (playback || !opened_) && canResumeReceiver_ && !audioRecordingBusy);
    closeSigmf_->setEnabled(!busy_ && playback);
    scan_->setEnabled(!busy_ && !opened_);
    devices_->setEnabled(!busy_ && !opened_);
    open_->setEnabled(!busy_ && !opened_ && devices_->currentIndex() >= 0);
    close_->setEnabled(!busy_ && opened_);
    if (scroll_->widget()) scroll_->widget()->setEnabled(!busy_);
    chooseRecordingDir_->setEnabled(!busy_ && !recordingBusy);
    recordingFormat_->setEnabled(!busy_ && !recordingBusy);
    startRecording_->setEnabled(!busy_ && streaming_ && !playback && !recordingBusy && !recordingDirectory_.isEmpty());
    stopRecording_->setEnabled(!busy_ && recordingPhase_ == RecordingPhase::Recording);
    chooseAudioRecordingDir_->setEnabled(!busy_ && !audioRecordingBusy);
    audioRecordingFormat_->setEnabled(!busy_ && !audioRecordingBusy);
    startAudioRecording_->setEnabled(!busy_ && !audioRecordingBusy && !audioRecordingDirectory_.isEmpty() && worker_ && worker_->streamStatus().demod.active);
    stopAudioRecording_->setEnabled(!busy_ && audioRecordingPhase_==RecordingPhase::Recording);
    for (auto* control : stoppedOnlyControls_) control->setEnabled(!recordingBusy && !control->property("settingReadOnly").toBool());
    startDemod_->setEnabled(!busy_ && (streaming_ || (playback && playbackEnded_)) && !demodRunning_);
    stopDemod_->setEnabled(!busy_ && demodRunning_);
    audioSink_->setEnabled(!busy_);
    scanAudio_->setEnabled(!busy_);
    amBandwidth_->setEnabled(!busy_);
    for(auto* button:modeButtons_->buttons()) button->setEnabled(!busy_);
    demodLayout_->setRowVisible(wfmVariant_->parentWidget(),isFm(configuredMode_));
    demodLayout_->setRowVisible(ssbSidebandRow_->parentWidget(),isSsb(configuredMode_));
    demodLayout_->setRowVisible(ssbLowCut_->parentWidget(),isSsb(configuredMode_));
    demodLayout_->setRowVisible(ssbHighCut_->parentWidget(),isSsb(configuredMode_));
    demodLayout_->setRowVisible(amBandwidth_->parentWidget(),!isSsb(configuredMode_) && configuredMode_!=DemodMode::CW);
    demodLayout_->setRowVisible(cwBandwidth_->parentWidget(),configuredMode_==DemodMode::CW);
    demodLayout_->setRowVisible(cwPitch_->parentWidget(),configuredMode_==DemodMode::CW);
    demodLayout_->setRowVisible(fmDeemphasis_->parentWidget(),isFm(configuredMode_));
    demodLayout_->setRowVisible(ecssSidebandGroup_,configuredMode_==DemodMode::ECSS);
    demodLayout_->setRowVisible(squelchRow_->parentWidget(),configuredMode_==DemodMode::NBFM);
    wfmVariant_->setEnabled(!busy_);
    ssbSidebandRow_->setEnabled(!busy_);
    const bool bandwidthEditable=!busy_ || pendingOperation_==Operation::SetDemodBandwidth;
    ssbLowCut_->setEnabled(bandwidthEditable);
    ssbHighCut_->setEnabled(bandwidthEditable);
    cwBandwidth_->setEnabled(bandwidthEditable);cwPitch_->setEnabled(!busy_);
    spectrumWidget_->setPassbandEditingEnabled(!busy_ && opened_);
    ecssSidebandRow_->setEnabled(!busy_ && configuredMode_==DemodMode::ECSS);
    bandwidthLabel_->setText(configuredMode_==DemodMode::ECSS?tr("RF bandwidth (DSB equivalent)"):tr("RF bandwidth"));
    fmDeemphasis_->setEnabled(!busy_ && isFm(configuredMode_));
    volume_->setEnabled(!busy_);
    if(dspAgc_) dspAgc_->setEnabled(!busy_);
    if(squelch_) squelch_->setEnabled(!busy_ && configuredMode_==DemodMode::NBFM);

    const bool tuneAvailable = opened_ && !busy_ && tuningState_ && (tuningState_->centerHz || tuningState_->centerTunable);
    const auto stepHz=receiveFrequency_->frequency();
    const auto active=std::find_if(bands_.begin(),bands_.end(),[&](const BandPlan& b){return b.id==activeBandId_ && stepHz && b.contains(*stepHz);});
    const auto* stepBand=active!=bands_.end()?&*active:stepHz?bandAt(bands_,*stepHz):nullptr;
    bandStepDown_->setEnabled(tuneAvailable && stepBand && stepHz && stepBandFrequency(*stepBand,*stepHz,-1).has_value());
    bandStepUp_->setEnabled(tuneAvailable && stepBand && stepHz && stepBandFrequency(*stepBand,*stepHz,1).has_value());
    addBookmarkAction_->setEnabled(tuneAvailable && tuningState_->receiveHz.has_value());
    manageBookmarksAction_->setEnabled(!busy_);
    const auto* selectedBookmark=bookmarkList_->currentItem();
    editBookmarkButton_->setEnabled(!busy_ && selectedBookmark && selectedBookmark->parent());
    bandCombo_->setEnabled(tuneAvailable && !bands_.isEmpty()); editBands_->setEnabled(!busy_);
    receiveFrequency_->setEnabled(tuneAvailable);
    tune_->setEnabled(tuneAvailable && receiveFrequency_->hasAcceptableInput());
    iqOffsetMode_->setEnabled(!busy_);iqOffsetFixed_->setEnabled(!busy_ && iqOffsetMode_->currentData().toInt()==static_cast<int>(OffsetMode::Fixed));
    static_cast<WrappingButton*>(centerOnReceive_)->setWrappingText(iqOffsetMode_->currentData().toInt()==static_cast<int>(OffsetMode::Off)?tr("Clear frequency offset"):tr("Apply IQ frequency offset"));
    centerOnReceive_->setEnabled(tuneAvailable && !recordingBusy && tuningState_->centerTunable && tuningState_->receiveHz && tuningState_->centerHz &&
        (iqOffsetMode_->currentData().toInt()!=static_cast<int>(OffsetMode::Off) || *tuningState_->receiveHz != *tuningState_->centerHz));
}
void MainWindow::updateSpectrumPassband(const DemodStatus* applied) {
    if(applied) spectrumWidget_->setReceivePassband(applied->mode,applied->bandwidthHz,applied->ecssSideband,applied->ssbLowCut);
    else spectrumWidget_->setReceivePassband(configuredMode_,amBandwidth_->currentData().toDouble(),
        static_cast<EcssSideband>(ecssSideband_->currentData().toInt()),ssbLowCut_?ssbLowCut_->value():ssbLowCutHz);
}
void MainWindow::syncSsbCutControls() {
    if(!ssbHighCut_ || !ssbLowCut_ || !amBandwidth_ || !isSsb(configuredMode_))return;
    const int low=ssbLowCut_->value();
    const QSignalBlocker block(ssbHighCut_);
    const auto [minimum,maximum]=demodBandwidthRange(DemodMode::USB);
    ssbHighCut_->setRange(low+minimum,low+maximum);
    ssbHighCut_->setValue(low+amBandwidth_->currentData().toInt());
}
void MainWindow::updateSsbCutWidth(int width) {
    const auto [minimum,maximum]=demodBandwidthRange(DemodMode::USB);
    width=std::clamp(width,minimum,maximum);
    {const QSignalBlocker block(amBandwidth_);amBandwidth_->setCurrentIndex(bandwidthIndex(amBandwidth_,width,tr("%1 kHz").arg(fixedDecimal(width/1000.0))));}
    syncSsbCutControls();
    if(!demodRunning_)updateSpectrumPassband();
}
void MainWindow::scheduleDemodBandwidth() {
    if(!demodRunning_ && !busy_) {updateSpectrumPassband();return;}
    pendingDemodBandwidth_=PendingDemodBandwidth{configuredMode_,amBandwidth_->currentData().toInt(),ssbLowCut_->value()};
    demodBandwidthTimer_->start();
}
void MainWindow::applyPendingDemodBandwidth() {
    if(!pendingDemodBandwidth_ || busy_)return;
    const auto pending=std::exchange(pendingDemodBandwidth_,std::nullopt);
    if(!demodRunning_ || pending->mode!=configuredMode_)return;
    Command command{Operation::SetDemodBandwidth,0,{},{}};
    command.bandwidthHz=pending->width;command.ssbLowCut=pending->lowCut;
    send(std::move(command));
}
Command MainWindow::demodCommand(DemodMode mode,double bandwidth) const {
    Command command{Operation::StartDemod,0,{},audioSink_->currentData().toString().toStdString()};
    command.bandwidthHz=bandwidth; command.mode=mode;
    command.volume=afGain(volume_->value());
    command.deemphasisUs=fmDeemphasis_->currentData().toDouble();
    command.ecssSideband=static_cast<EcssSideband>(ecssSideband_->currentData().toInt());
    command.ssbLowCut=ssbLowCut_->value();
    return command;
}
void MainWindow::submitDemod() {
    QSettings settings; settings.setValue(QStringLiteral("audio/sink"),audioSink_->currentData());
    send(demodCommand(configuredMode_,amBandwidth_->currentData().toDouble()));
}
void MainWindow::setConfiguredMode(DemodMode mode) {
    const auto family=isFm(mode)?DemodMode::BroadcastFmMono:isSsb(mode)?DemodMode::USB:mode;
    modeButtons_->button(static_cast<int>(family))->setChecked(true);
    if(isFm(mode)) wfmVariant_->setCurrentIndex(wfmVariant_->findData(static_cast<int>(mode)));
    if(isSsb(mode)) ssbVariant_->setCurrentIndex(ssbVariant_->findData(static_cast<int>(mode)));
    if(mode==configuredMode_) return;
    if(demodBandwidthTimer_)demodBandwidthTimer_->stop();
    pendingDemodBandwidth_.reset();
    demodBandwidthTextEditing_=false;
    if(isFm(configuredMode_)) lastFmBandwidth_=amBandwidth_->currentData().toInt();
    else if(isSsb(configuredMode_)) lastSsbBandwidth_=amBandwidth_->currentData().toInt();
    else if(configuredMode_==DemodMode::NBFM) lastNbfmBandwidth_=amBandwidth_->currentData().toInt();
    else if(configuredMode_==DemodMode::ECSS) lastEcssBandwidth_=amBandwidth_->currentData().toInt();
    else if(configuredMode_==DemodMode::CW) lastCwBandwidth_=amBandwidth_->currentData().toInt();
    else lastAmBandwidth_=amBandwidth_->currentData().toInt();
    configuredMode_=mode;
    if(afFilterEnabled_)loadAfFilterSettings();
    if(dspAgc_) {
        const QSignalBlocker agcBlock(dspAgc_);
        dspAgc_->setCurrentIndex(dspAgc_->findData(static_cast<int>(savedDspAgc(configuredMode_))));
    }
    const QSignalBlocker block(amBandwidth_);
    amBandwidth_->clear();
    const auto restoreWidth=[this](int width) {
        const int index=bandwidthIndex(amBandwidth_,width,tr("%1 kHz").arg(fixedDecimal(width/1000.0)));
        amBandwidth_->setCurrentIndex(index);
    };
    if(isFm(configuredMode_)) {
        for(int bw:demodBandwidthPresets(configuredMode_)) amBandwidth_->addItem(tr("%1 kHz").arg(bw/1000),bw);
        restoreWidth(lastFmBandwidth_);
    } else if(configuredMode_==DemodMode::NBFM) {
        for(int bw:demodBandwidthPresets(configuredMode_)) amBandwidth_->addItem(tr("%1 kHz").arg(fixedDecimal(bw/1000.0)),bw);
        restoreWidth(lastNbfmBandwidth_);
    } else if(isSsb(configuredMode_)) {
        for(int bw:demodBandwidthPresets(configuredMode_)) amBandwidth_->addItem(tr("%1 kHz").arg(fixedDecimal(bw/1000.0)),bw);
        restoreWidth(lastSsbBandwidth_);
    } else if(configuredMode_==DemodMode::CW) {
        for(int bw:demodBandwidthPresets(configuredMode_))amBandwidth_->addItem(tr("%1 Hz").arg(bw),bw);
        restoreWidth(lastCwBandwidth_);{const QSignalBlocker cwBlock(cwBandwidth_);cwBandwidth_->setValue(lastCwBandwidth_);}
    } else {
        for(int bw:demodBandwidthPresets(configuredMode_)) amBandwidth_->addItem(tr("%1 kHz").arg(bw/1000),bw);
        restoreWidth(configuredMode_==DemodMode::ECSS?lastEcssBandwidth_:lastAmBandwidth_);
    }
    syncSsbCutControls();
    refreshControls();
}

void MainWindow::selectDemod(DemodMode mode,int bandwidth) {
    setConfiguredMode(mode);
    const int index=bandwidthIndex(amBandwidth_,bandwidth,tr("%1 kHz").arg(fixedDecimal(bandwidth/1000.0)));
    amBandwidth_->setCurrentIndex(index);
    if(mode==DemodMode::CW){const QSignalBlocker block(cwBandwidth_);cwBandwidth_->setValue(bandwidth);}
    syncSsbCutControls();
}
void MainWindow::addCurrentBookmark() {
    if(busy_ || !tuningState_ || !tuningState_->receiveHz) return;
    Bookmark current;current.frequency=std::llround(*tuningState_->receiveHz);
    current.mode=configuredMode_;current.bandwidth=amBandwidth_->currentData().toInt();
    current.sideband=ecssSideband_->currentData().toInt();current.deemphasis=fmDeemphasis_->currentData().toInt();
    current.agc=dspAgc_->currentData().toInt();current.squelch=squelch_->value();
    current.ssbLowCut=ssbLowCut_->value();
    current.cwPitch=cwPitch_->value();
    current.name=QString::number(current.frequency)+QStringLiteral(" Hz");
    auto store=loadBookmarks();
    if(auto item=addBookmarkDialog(this,current,store.categories)) {
        store.entries.append(*item);
        if(!saveBookmarks(store)) QMessageBox::warning(this,tr("Bookmarks"),tr("Could not save bookmarks."));
        else refreshBookmarkList();
    }
}
void MainWindow::manageBookmarks() {
    if(busy_) return;
    auto store=loadBookmarks();
    const auto item=manageBookmarksDialog(this,store);
    refreshBookmarkList();
    if(item) recallBookmark(*item);
}
void MainWindow::resetAll() {
    if(busy_) {QMessageBox::information(this,tr("Reset all settings"),tr("Please wait until the current operation finishes."));return;}
    QDialog dialog(this);dialog.setObjectName(QStringLiteral("resetAllDialog"));dialog.setWindowTitle(tr("Reset all settings"));
    QVBoxLayout layout(&dialog);
    auto* message=new QLabel(tr("Reset application and device settings and restart Quadrawave? Active reception and recordings will stop. This cannot be undone; export a backup first if needed. Recorded files and exported backups will not be deleted."),&dialog);
    message->setWordWrap(true);layout.addWidget(message);
    auto* bookmarks=new QCheckBox(tr("Also delete bookmarks"),&dialog);bookmarks->setObjectName(QStringLiteral("resetBookmarks"));layout.addWidget(bookmarks);
    auto* bands=new QCheckBox(tr("Also delete band plans"),&dialog);bands->setObjectName(QStringLiteral("resetBands"));layout.addWidget(bands);
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Reset and restart"));
    buttons->button(QDialogButtonBox::Ok)->setDefault(false);
    buttons->button(QDialogButtonBox::Cancel)->setDefault(true);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    layout.addWidget(buttons);
    if(dialog.exec()!=QDialog::Accepted)return;
    pendingReset_=ResetOptions{bookmarks->isChecked(),bands->isChecked()};
    emit restartRequested();
}
void MainWindow::exportData(TransferKind kind) {
    const auto name=kind==TransferKind::Settings?QStringLiteral("quadrawave-settings.json"):kind==TransferKind::Bookmarks?QStringLiteral("quadrawave-bookmarks.json"):QStringLiteral("quadrawave-bands.json");
    const auto path=QFileDialog::getSaveFileName(this,tr("Export"),name,tr("JSON files (*.json)"));if(path.isEmpty())return;
    if(kind==TransferKind::Settings)saveCurrentSettings();
    if(!writeTransferFile(path,makeTransferDocument(kind)))QMessageBox::warning(this,tr("Export"),tr("Could not write the file."));
}
void MainWindow::importData(TransferKind kind) {
    if(busy_) {QMessageBox::information(this,tr("Import"),tr("Please wait until the current operation finishes."));return;}
    const auto path=QFileDialog::getOpenFileName(this,tr("Import"),{},tr("JSON files (*.json)"));if(path.isEmpty())return;
    importFile(kind,path);
}
void MainWindow::importFile(TransferKind kind,const QString& path) {
    if(busy_) {QMessageBox::information(this,tr("Import"),tr("Please wait until the current operation finishes."));return;}
    TransferData imported;if(!readTransferFile(path,kind,imported)){QMessageBox::warning(this,tr("Import"),tr("The file is unreadable, invalid, or not the selected data type. No changes were made."));return;}
    if(kind==TransferKind::Settings) {
        if(QMessageBox::question(this,tr("Import settings"),tr("Replace the current settings and restart Quadrawave? Active reception and recordings will stop. The previous receiver will not be connected automatically."),QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        importedSettings_=std::move(imported.settings);emit restartRequested();return;
    }
    QMessageBox choice(QMessageBox::Question,tr("Import"),tr("Add the imported items or replace the existing items?\nWhen adding, identical bookmarks and band plans with an existing ID are skipped."),QMessageBox::NoButton,this);
    choice.setObjectName(QStringLiteral("importChoice"));
    auto* add=choice.addButton(tr("Add"),QMessageBox::AcceptRole);auto* replace=choice.addButton(tr("Replace"),QMessageBox::DestructiveRole);choice.addButton(QMessageBox::Cancel);choice.exec();
    const auto* selected=choice.clickedButton();if(selected!=add && selected!=replace)return;
    if(kind==TransferKind::Bookmarks) {
        const auto result=selected==add?mergeBookmarks(loadBookmarks(),imported.bookmarks):imported.bookmarks;
        if(!saveBookmarks(result)){QMessageBox::warning(this,tr("Import"),tr("Could not save the imported data."));return;}refreshBookmarkList();
    } else {
        const auto result=selected==add?mergeBands(loadBandPlans(),imported.bands):imported.bands;
        if(!saveBandPlans(result)){QMessageBox::warning(this,tr("Import"),tr("Could not save the imported data."));return;}
        bands_=result;rebuildBandCombo();syncActiveBand();refreshControls();
    }
}
void MainWindow::editBookmark(int index) {
    if(busy_)return;
    auto store=loadBookmarks();if(index<0 || index>=store.entries.size())return;
    const auto original=store.entries[index];
    const auto changed=addBookmarkDialog(this,original,store.categories);if(!changed)return;
    auto latest=loadBookmarks();
    if(index>=latest.entries.size() || !(latest.entries[index]==original)) {
        QMessageBox::warning(this,tr("Bookmarks"),tr("The bookmark changed while it was being edited. Please try again."));refreshBookmarkList();return;
    }
    latest.entries[index]=*changed;
    if(!changed->category.isEmpty()&&!latest.categories.contains(changed->category))latest.categories.append(changed->category);
    if(!saveBookmarks(latest)) {QMessageBox::warning(this,tr("Bookmarks"),tr("Could not save bookmarks."));return;}
    refreshBookmarkList();
}
void MainWindow::deleteBookmark(int index) {
    if(busy_)return;
    const auto store=loadBookmarks();if(index<0 || index>=store.entries.size())return;
    const auto original=store.entries[index];
    if(QMessageBox::question(this,tr("Bookmarks"),tr("Delete the bookmark “%1” (%2 Hz)?").arg(original.name).arg(original.frequency),QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
    auto latest=loadBookmarks();
    if(index>=latest.entries.size() || !(latest.entries[index]==original)) {
        QMessageBox::warning(this,tr("Bookmarks"),tr("The bookmark changed before it could be deleted. Please try again."));refreshBookmarkList();return;
    }
    latest.entries.removeAt(index);
    if(!saveBookmarks(latest)) {QMessageBox::warning(this,tr("Bookmarks"),tr("Could not save bookmarks."));return;}
    refreshBookmarkList();
}
void MainWindow::refreshBookmarkList() {
    if(!bookmarkList_) return;
    const auto store=loadBookmarks();bookmarkList_->clear();
    spectrumWidget_->setBookmarks(store.entries);
    struct Group { QString category; QVector<int> indexes; };
    QVector<Group> groups;
    for(const auto& category:bookmarkCategories(store)) {
        auto indexes=bookmarkIndexes(store,category);
        if(category.isEmpty()&&indexes.isEmpty()) continue;
        groups.append({category,std::move(indexes)});
    }
    for(const auto& [category,indexes]:groups) {
        auto* group=new QTreeWidgetItem(bookmarkList_,{category.isEmpty()?tr("Uncategorized"):category});
        for(const int i:indexes) {
            const auto& b=store.entries[i];auto* item=new QTreeWidgetItem(group,{b.name,QString::number(b.frequency)});
            item->setTextAlignment(1,Qt::AlignRight|Qt::AlignVCenter);
            item->setData(0,Qt::UserRole,i);item->setToolTip(0,bookmarkDetails(b));item->setToolTip(1,bookmarkDetails(b));
        }
        group->setExpanded(true);
    }
}
void MainWindow::recallBookmark(const Bookmark& bookmark) {
    if(busy_ || !opened_ || !receiveFrequency_->isEnabled()) {
        QMessageBox::warning(this,tr("Bookmarks"),tr("Attach a receiver before recalling a bookmark."));return;
    }
    pendingBookmarkTune_=bookmark;
    receiveFrequency_->setFrequency(static_cast<double>(bookmark.frequency));
    submitTuning();
}
void MainWindow::applyBookmarkSettings(const Bookmark& b) {
    if(b.mode==DemodMode::CW)cwPitch_->setValue(b.cwPitch);
    {const QSignalBlocker block(ssbLowCut_);ssbLowCut_->setValue(b.ssbLowCut);}
    selectDemod(b.mode,b.bandwidth);
    ecssSideband_->setCurrentIndex(ecssSideband_->findData(b.sideband));
    fmDeemphasis_->setCurrentIndex(fmDeemphasis_->findData(b.deemphasis));
    dspAgc_->setCurrentIndex(dspAgc_->findData(b.agc));
    squelch_->setValue(b.squelch);
    refreshControls();
}
void MainWindow::rebuildBandCombo() {
    const QSignalBlocker block(bandCombo_);
    bandCombo_->clear();bandCombo_->addItem(tr("No band"),QString{});
    // Sort only the presentation; definition order breaks overlap priority ties.
    auto ordered=bands_;
    std::stable_sort(ordered.begin(),ordered.end(),[](const BandPlan& a,const BandPlan& b){
        return std::tie(a.lowHz,a.highHz)<std::tie(b.lowHz,b.highHz);
    });
    for(const auto& b:ordered) bandCombo_->addItem(b.name,b.id);
    bandCombo_->setCurrentIndex(std::max(0,bandCombo_->findData(activeBandId_)));
    spectrumWidget_->setBandPlans(bands_);
}
void MainWindow::applyBandView() {
    const auto found=std::find_if(bands_.begin(),bands_.end(),[this](const BandPlan& b){return b.id==activeBandId_;});
    if(found==bands_.end()) {spectrumWidget_->setBandView({});return;}
    spectrumWidget_->setBandView(std::pair{static_cast<double>(found->lowHz),static_cast<double>(found->highHz)});
}
void MainWindow::syncActiveBand() {
    const auto hz=tuningState_?tuningState_->receiveHz:std::nullopt;
    const auto rounded=hz && std::isfinite(*hz) && *hz>=0 && *hz<=static_cast<double>(maxBandHz)?std::optional<qint64>(std::llround(*hz)):std::nullopt;
    const auto current=std::find_if(bands_.begin(),bands_.end(),[&](const BandPlan& b){return b.id==explicitBandId_ && rounded && b.contains(*rounded);});
    if(current==bands_.end()) explicitBandId_.clear();
    const BandPlan* chosen=current!=bands_.end()?&*current:rounded?bandAt(bands_,*rounded):nullptr;
    activeBandId_=chosen?chosen->id:QString{};
    if(chosen && rounded) {
        auto found=std::find_if(bands_.begin(),bands_.end(),[this](const BandPlan& b){return b.id==activeBandId_;});
        if(found!=bands_.end() && found->lastHz!=rounded) {found->lastHz=rounded;saveBandPlans(bands_);}
    }
    {const QSignalBlocker block(bandCombo_);bandCombo_->setCurrentIndex(std::max(0,bandCombo_->findData(activeBandId_)));}
    if(spectrumWidget_->bandViewActive()) applyBandView();
}
void MainWindow::qsyBand(const QString& id) {
    const auto found=std::find_if(bands_.begin(),bands_.end(),[&](const BandPlan& b){return b.id==id;});
    if(busy_ || !receiveFrequency_->isEnabled() || found==bands_.end()) {syncActiveBand();return;}
    pendingBandQsy_=*found;
    receiveFrequency_->setFrequency(static_cast<double>(found->targetHz()));
    submitTuning();
}
void MainWindow::applyBandMode(const BandPlan& band) {
    if(!band.mode) return;
    const auto mode=*band.mode;
    int width=amBandwidth_->currentData().toInt();
    if(mode!=configuredMode_) width=isFm(mode)?lastFmBandwidth_:isSsb(mode)?lastSsbBandwidth_:mode==DemodMode::NBFM?lastNbfmBandwidth_:mode==DemodMode::ECSS?lastEcssBandwidth_:mode==DemodMode::CW?lastCwBandwidth_:lastAmBandwidth_;
    width=band.bandwidthHz.value_or(width);
    if(mode==configuredMode_ && width==amBandwidth_->currentData().toInt()) return;
    if(demodRunning_) send(demodCommand(mode,width));
    else selectDemod(mode,width);
}
void MainWindow::submitTuning() {
    if (!tune_->isEnabled()) return;
    const auto hz=receiveFrequency_->frequency();
    if(!hz) return;
    send({Operation::Tune, 0, {}, {}, static_cast<double>(*hz)});
}
void MainWindow::renderTuning(const std::optional<TuningState>& state) {
    if(!state || !tuningState_ || state->centerHz!=tuningState_->centerHz) {
        spectrumWidget_->setFrame({});
        sMeter_->setReference({});
        ++meterReferenceRevision_;
    }
    tuningState_ = state;
    receiveFrequency_->setFrequency(state?state->receiveHz:std::nullopt);
    spectrumWidget_->setReceiveFrequency(state?state->receiveHz:std::nullopt);
    syncActiveBand();
    centerFrequency_->setText(state && state->centerHz ? fixedDecimal(*state->centerHz / 1e6) + QStringLiteral(" MHz") : QStringLiteral("—"));
    if (state && state->offsetHz) {
        const auto value = *state->offsetHz / 1000.0;
        offset_->setText((value > 0 ? QStringLiteral("+") : QString{}) + fixedDecimal(value) + QStringLiteral(" kHz"));
    } else offset_->setText(QStringLiteral("—"));
    if (!state) { tuningDetails_->setText(tr("Attach a receiver to tune.")); return; }
    QString details = state->centerTunable ? tr("Tunable IQ center") : tr("Fixed or unreported tuning range");
    if (state->centerHz && state->usableHalfWidthHz) {
        details += tr(" · Estimated usable IQ band: %1 – %2 MHz").arg(fixedDecimal((*state->centerHz - *state->usableHalfWidthHz) / 1e6), fixedDecimal((*state->centerHz + *state->usableHalfWidthHz) / 1e6));
    } else details += tr(" · IQ band unknown");
    switch (state->action) {
    case TuningAction::InBand: details += tr(" · In-band tuning (no device retune)"); break;
    case TuningAction::Retuned: details += tr(" · Device retuned"); break;
    case TuningAction::Synchronized: break;
    }
    tuningDetails_->setText(details);
}
void MainWindow::receive(Reply reply) {
    const auto operation=pendingOperation_;
    const auto bandQsy=std::exchange(pendingBandQsy_,std::nullopt);
    const auto bookmarkTune=std::exchange(pendingBookmarkTune_,std::nullopt);
    canResumeReceiver_=reply.canResumeReceiver;
    if(operation && (*operation==Operation::OpenSigmf || *operation==Operation::ResumeReceiver) && reply.error.empty()) {
        sMeter_->setReference({});++meterReferenceRevision_;
    }
    if(bandQsy && reply.error.empty()) explicitBandId_=bandQsy->id;
    // Persist read-back values on the GUI side, not in the IQ driver loop.
    if (reply.device && reply.saveProfile) {
        const auto autoEnabled=[](const Snapshot& s){return std::any_of(s.settings.begin(),s.settings.end(),[](const Setting& v){return v.id=="agc" && (v.value=="true" || v.value=="1");});};
        bool saved=true;
        if(deviceSnapshot_ && attachedProfileId_==q(reply.profileId) && deviceSnapshot_->channel==reply.device->channel && !autoEnabled(*deviceSnapshot_) && autoEnabled(*reply.device))
            saved=saveDeviceProfile(*deviceSnapshot_,reply.profileId,tuningState_?tuningState_->receiveHz:std::nullopt);
        if(saved) saved=saveDeviceProfile(*reply.device,reply.profileId,reply.tuning?reply.tuning->receiveHz:std::nullopt);
        if(!saved) reply.error = tr("Could not save the receiver settings profile.").toStdString();
    }
    const int selected = devices_->currentIndex();
    devices_->clear();
    for (const auto& device : reply.devices) devices_->addItem(q(device.label));
    if (selected >= 0 && selected < devices_->count()) devices_->setCurrentIndex(selected);
    const bool newerBandwidth=demodBandwidthTextEditing_ || (pendingDemodBandwidth_ && pendingDemodBandwidth_->mode==configuredMode_);
    if(reply.ssbLowCut && !newerBandwidth) {const QSignalBlocker block(ssbLowCut_);ssbLowCut_->setValue(static_cast<int>(*reply.ssbLowCut));}
    if(reply.ecssSideband)ecssSideband_->setCurrentIndex(ecssSideband_->findData(static_cast<int>(*reply.ecssSideband)));
    if(reply.demodMode && reply.demodBandwidthHz && !newerBandwidth)selectDemod(*reply.demodMode,static_cast<int>(*reply.demodBandwidthHz));
    if(reply.fmDeemphasisUs) {
        const int index=fmDeemphasis_->findData(static_cast<int>(*reply.fmDeemphasisUs));
        if(index>=0) fmDeemphasis_->setCurrentIndex(index);
    }
    if(reply.afSink) {
        const int index=audioSink_->findData(q(*reply.afSink));
        if(index>=0) audioSink_->setCurrentIndex(index);
    }
    deviceSnapshot_=reply.device;
    opened_ = reply.device.has_value();
    attachedProfileId_=opened_?q(reply.profileId):QString{};
    renderSettings(reply.device);
    renderTuning(reply.tuning);
    busy_ = false;pendingOperation_.reset();
    if(!reply.error.empty() && operation && (*operation==Operation::StartRecording || *operation==Operation::StopRecording || *operation==Operation::StartAudioRecording || *operation==Operation::StopAudioRecording)) {
        const bool audio=*operation==Operation::StartAudioRecording || *operation==Operation::StopAudioRecording;
        if(*operation==Operation::StartRecording || *operation==Operation::StartAudioRecording) (audio?audioDetails_:iqDetails_).startFailed=true;
        showRecordingError(audio,translateBackendMessage(q(reply.error)));
    }
    renderStreamStatus(); refreshControls();
    if(operation && *operation==Operation::Write) {
        const QString name=scroll_->property("pendingGainSliderFocus").toString();
        scroll_->setProperty("pendingGainSliderFocus",QVariant());
        const auto* focus=QApplication::focusWidget();
        const bool noOtherFocus=!focus || focus==deviceDock_ || focus==scroll_ || focus==scroll_->viewport();
        if(!name.isEmpty() && deviceDock_->isVisible() && deviceDock_->isActiveWindow() && noOtherFocus) {
            if(auto* slider=scroll_->findChild<QSlider*>(name);slider && slider->isEnabled())slider->setFocus(Qt::OtherFocusReason);
        }
    }
    QString message;
    if (!reply.error.empty()) message = tr("Error: %1").arg(translateBackendMessage(q(reply.error)));
    if (opened_) {
        if (!message.isEmpty()) message += '\n';
        message += reply.device->playback ? tr("Attached: %1. Recorded IQ center and sample rate are fixed.").arg(q(reply.device->deviceName))
            : tr("Attached: %1. Settings are applied automatically and read back from the driver.").arg(q(reply.device->deviceName));
        for (const auto& warning : reply.device->warnings) message += '\n' + translateBackendMessage(q(warning));
    } else if (message.isEmpty()) {
        message = reply.devices.empty() ? tr("No receivers found. Check installed SoapySDR modules and device access.") : tr("Select a receiver and click Attach.");
    }
    notice_->setText(message);
    // Device errors and connection state remain visible when the dock is hidden.
    mainError_->setText(reply.error.empty() ? QString{} : tr("Device error: %1").arg(translateBackendMessage(q(reply.error))));
    mainError_->setVisible(!reply.error.empty());
    if(reply.error.empty() && reply.device) for(const auto& warning:reply.device->warnings)
        if(warning.starts_with("IQ offset not applied:")) {mainError_->setText(translateBackendMessage(q(warning)));mainError_->show();break;}
    QString connection = opened_ ? q(reply.device->deviceName) : tr("No receiver attached");
    if (opened_ && reply.device->tuning.sampleRateHz && std::isfinite(*reply.device->tuning.sampleRateHz) && *reply.device->tuning.sampleRateHz > 0) {
        connection += QStringLiteral(" · ") + fixedDecimal(*reply.device->tuning.sampleRateHz / 1e6) + QStringLiteral(" MS/s");
    }
    deviceStatus_->setText(connection);
    statusBar()->showMessage(reply.error.empty() ? tr("Ready") : tr("Device operation failed"));
    if(rigControl_) rigControl_->complete(reply.error.empty()?0:-1);
    if(bookmarkTune && reply.error.empty() && opened_) applyBookmarkSettings(*bookmarkTune);
    if(bandQsy && reply.error.empty() && opened_) applyBandMode(*bandQsy);
    if(!autoAttachId_.isEmpty()) {
        const auto wanted=std::exchange(autoAttachId_,QString{});
        if(reply.error.empty() && !opened_) {
            const auto matches=[&](const DeviceInfo& device) { return q(device.profileId)==wanted; };
            if(std::count_if(reply.devices.begin(),reply.devices.end(),matches)==1) {
                const auto index=std::distance(reply.devices.begin(),std::find_if(reply.devices.begin(),reply.devices.end(),matches));
                devices_->setCurrentIndex(static_cast<int>(index));
                send({Operation::Open,static_cast<std::size_t>(index),{},{}});
                return;
            }
            mainError_->setText(tr("The previous receiver was not found. Attach a receiver manually."));
            mainError_->show();
        }
    }
    // Only a successful physical attach starts demodulation, never playback,
    // stream restarts, tuning, or a later change of this preference.
    if(operation && (*operation==Operation::Open || *operation==Operation::ResumeReceiver) && reply.error.empty() && opened_ &&
       reply.device && !reply.device->playback && autoStartDemod_->isChecked()) {
        const bool restoreFailed=std::any_of(reply.device->warnings.begin(),reply.device->warnings.end(),[](const std::string& warning) {
            return warning.starts_with("Restore ") || warning.starts_with("Saved IQ center") || warning.starts_with("IQ offset not applied:");
        });
        if(restoreFailed) {
            mainError_->setText(tr("Automatic demodulation was not started because receiver settings could not be fully restored."));
            mainError_->show();
        } else if(streaming_ && !demodRunning_) submitDemod();
    }
    if(!busy_ && pendingDemodBandwidth_ && !demodBandwidthTimer_->isActive())applyPendingDemodBandwidth();
}
void MainWindow::renderStreamStatus() {
    if (!worker_) return;
    const auto state = worker_->streamStatus();
    const auto dbfs=[](double value) {
        return value>0 && std::isfinite(value)?QString::number(20*std::log10(value),'f',1):QStringLiteral("−∞");
    };
    const bool levelReady=state.active && state.iqLevelAvailable;
    iqLevel_->setText(tr("IQ RMS %1 · Peak %2 dBFS")
        .arg(levelReady?dbfs(state.rms):QStringLiteral("—"),levelReady?dbfs(state.iqPeak):QStringLiteral("—")));
    streaming_ = state.active;
    playbackEnded_=state.playbackEnded;
    renderRecordingStatus(state);
    demodRunning_=state.demodRequested && state.demod.error.empty();
    updateSpectrumPassband(demodRunning_ && state.demod.active?&state.demod:nullptr);
    if(!state.demod.error.empty()) demodStatus_->setText(tr("Demodulation error: %1").arg(translateBackendMessage(q(state.demod.error))));
    else if(state.demod.active) {
        QString message;
        if(state.demod.mode==DemodMode::AM) message=tr("AM · 48 kHz mono");
        else if(state.demod.mode==DemodMode::CW) message=tr("CW · 48 kHz mono");
        else if(state.demod.mode==DemodMode::ECSS) message=tr("ECSS · %1 · %2 · PLL offset %3 Hz")
            .arg(state.demod.ecssSideband==EcssSideband::Both?QStringLiteral("DSB"):state.demod.ecssSideband==EcssSideband::Upper?QStringLiteral("USB"):QStringLiteral("LSB"))
            .arg(state.demod.carrierLocked?tr("Carrier locked"):state.demod.carrierHoldover?tr("Carrier lock lost · free-running"):tr("Carrier search · muted"))
            .arg(state.demod.carrierOffsetHz,0,'f',1);
        else if(state.demod.mode==DemodMode::NBFM) message=tr("NFM · 48 kHz mono · %1 · %2 dBFS")
            .arg(state.demod.squelchOpen?tr("Squelch open"):tr("Squelch closed"))
            .arg(state.demod.channelPowerDbfs,0,'f',1);
        else if(state.demod.mode==DemodMode::USB) message=tr("USB · 48 kHz mono");
        else if(state.demod.mode==DemodMode::LSB) message=tr("LSB · 48 kHz mono");
        else if(state.demod.mode==DemodMode::BroadcastFmMono) message=tr("WFM · 48 kHz mono");
        else if(state.demod.pilotLocked) message=tr("WFM · 48 kHz stereo · 19 kHz pilot detected");
        else message=tr("WFM · 19 kHz pilot not detected · mono fallback");
        QString summary;
        if(state.demod.mode==DemodMode::ECSS)
            summary=(state.demod.carrierLocked?tr("Carrier locked"):state.demod.carrierHoldover?tr("Carrier lock lost · free-running"):tr("Carrier search · muted"))
                +QStringLiteral("\n")+tr("PLL offset %1 Hz").arg(state.demod.carrierOffsetHz,0,'f',1);
        else if(state.demod.mode==DemodMode::NBFM)
            summary=(state.demod.squelchOpen?tr("Squelch open"):tr("Squelch closed"))
                +QStringLiteral("\n")+QStringLiteral("%1 dBFS").arg(state.demod.channelPowerDbfs,0,'f',1);
        else if(state.demod.mode==DemodMode::BroadcastFmStereo)
            summary=state.demod.pilotLocked?tr("Stereo")+QStringLiteral("\n")+tr("19 kHz pilot detected")
                :tr("19 kHz pilot not detected")+QStringLiteral("\n")+tr("Mono fallback");
        demodSummary_->setText(summary);
        if(isFm(state.demod.mode)) message+=tr(" · De-emphasis %1 µs").arg(state.demod.fmDeemphasisUs);
        message+=tr(" · %1 frames · AF RMS %2 · drops %3")
            .arg(static_cast<qulonglong>(state.demod.frames)).arg(state.demod.rms,0,'f',3)
            .arg(static_cast<qulonglong>(state.demod.dropped));
        if(state.demod.dspAgcMode!=DspAgcMode::Off)
            message+=tr(" · DSP AGC %1 dB").arg(state.demod.dspAgcGainDb,0,'f',1);
        if(state.demod.sroActive) message+=tr(" · SRO %1 ppm · AF queue %2 ms · underruns %3")
            .arg(state.demod.sroPpm,0,'f',1).arg(state.demod.afQueueMs,0,'f',1).arg(static_cast<qulonglong>(state.demod.afUnderruns));
        else if(state.demod.sink!=nullSink && state.demod.audioError.empty() && !state.demod.audioSwitching)
            message+=tr(" · AF buffering · queue %1 ms · underruns %2")
                .arg(state.demod.afQueueMs,0,'f',1).arg(static_cast<qulonglong>(state.demod.afUnderruns));
        if(!state.demod.audioError.empty()) {
            const auto error=tr(" · AF output error: %1").arg(q(state.demod.audioError));
            message+=error; const auto detail=tr("AF output error: %1").arg(q(state.demod.audioError));
            demodSummary_->setText(demodSummary_->text().isEmpty()?detail:demodSummary_->text()+QStringLiteral("\n")+detail);
        } else if(state.demod.audioSwitching) {
            const auto switching=tr(" · Switching AF output…");
            message+=switching; const auto detail=tr("Switching AF output…");
            demodSummary_->setText(demodSummary_->text().isEmpty()?detail:demodSummary_->text()+QStringLiteral("\n")+detail);
        }
        demodStatus_->setText(message);
    }
    else if(demodRunning_) demodStatus_->setText(tr("Starting demodulation…"));
    else demodStatus_->setText(tr("Demodulation stopped"));
    if(!state.demod.active || !state.demod.error.empty()) demodSummary_->setText(demodStatus_->text());
    // Keep the status row reserved so the controls below do not jump.
    if (!state.error.empty()) iqStatus_->setText(tr("Stream error: %1").arg(translateBackendMessage(q(state.error))));
    else if (state.playbackEnded) iqStatus_->setText(tr("SigMF playback finished — restart from the File menu"));
    else if (state.active && deviceSnapshot_ && deviceSnapshot_->playback) {
        const auto rate=deviceSnapshot_->tuning.sampleRateHz.value_or(1.);
        iqStatus_->setText(tr("Playing SigMF · %1 / %2 s").arg(static_cast<double>(state.received)/rate,0,'f',1)
            .arg(static_cast<double>(deviceSnapshot_->playbackSamples)/rate,0,'f',1));
    }
    else if (state.active) iqStatus_->setText(tr("Receiving CF32 IQ — automatic while receiver is attached"));
    else iqStatus_->setText(tr("Stopped"));
    streamSummary_->setText(!state.error.empty() || state.playbackEnded || (deviceSnapshot_ && deviceSnapshot_->playback)
        ? iqStatus_->text() : state.active ? tr("IQ receiving") : tr("Stopped"));
    streamSummary_->setToolTip(iqStatus_->text());
    iqCounters_->setText(tr("Received: %1 · Consumed: %2 · IQ RMS: %3\n"
                           "Rate (recent): %4 MS/s · Average: %5 MS/s · Elapsed: %6 s\n"
                           "Queue drops (samples): %7 · Hardware overflows: %8 · Corruptions: %9\n"
                           "Timeouts: %10 · Zero reads: %11")
        .arg(QLocale().toString(static_cast<qulonglong>(state.received)))
        .arg(QLocale().toString(static_cast<qulonglong>(state.consumed)))
        .arg(state.rms, 0, 'f', 4)
        .arg(state.measuredRate / 1e6, 0, 'f', 3)
        .arg(state.averageRate / 1e6, 0, 'f', 6)
        .arg(state.elapsedSeconds, 0, 'f', 3)
        .arg(QLocale().toString(static_cast<qulonglong>(state.queueDropped)))
        .arg(QLocale().toString(static_cast<qulonglong>(state.overflows)))
        .arg(QLocale().toString(static_cast<qulonglong>(state.corruptions)))
        .arg(QLocale().toString(static_cast<qulonglong>(state.timeouts)))
        .arg(QLocale().toString(static_cast<qulonglong>(state.zeroReads))));
    refreshControls();
}
void MainWindow::renderSettings(const std::optional<Snapshot>& snapshot) {
    const int previousScroll = scroll_->verticalScrollBar()->value();
    stoppedOnlyControls_.clear();
    delete scroll_->takeWidget();
    auto* content = new QWidget;
    auto* layout = new QVBoxLayout(content);
    if (!snapshot) {
        auto* empty = new QLabel(tr("No receiver attached"), content); empty->setAlignment(Qt::AlignCenter); layout->addWidget(empty, 1);
    } else if(snapshot->playback) {
        auto* label=new QLabel(tr("SigMF playback receiver — read-only settings"),content);
        label->setWordWrap(true); layout->addWidget(label); layout->addStretch(1);
    } else {
        auto* channelRow = new QHBoxLayout;
        channelRow->addWidget(new QLabel(tr("RX channel"), content));
        auto* channel = new QComboBox(content); channel->setObjectName(QStringLiteral("channelSelector"));
        for (std::size_t i = 0; i < snapshot->channelCount; ++i) channel->addItem(QString::number(static_cast<qulonglong>(i)));
        channel->setCurrentIndex(static_cast<int>(snapshot->channel));
        stoppedOnlyControls_.push_back(channel);
        channelRow->addWidget(channel, 1); layout->addLayout(channelRow);
        connect(channel, &QComboBox::activated, this, [this](int i) { if (i >= 0) send({Operation::SelectChannel, static_cast<std::size_t>(i), {}, {}}); });
        std::map<std::string, QFormLayout*> groups;
        for (const auto& setting : snapshot->settings) {
            auto it = groups.find(setting.group);
            if (it == groups.end()) {
                auto* group = new QGroupBox(setting.group == "Application options" ? tr("Application options") : q(setting.group), content);
                auto* form = new QFormLayout(group); form->setRowWrapPolicy(QFormLayout::WrapLongRows); layout->addWidget(group);
                it = groups.emplace(setting.group, form).first;
            }
            auto* wrapper = new QWidget(content);
            wrapper->setProperty("settingReadOnly",!setting.editable);
            wrapper->setEnabled(setting.editable);
            if (setting.changePolicy == ChangePolicy::StoppedOnly) stoppedOnlyControls_.push_back(wrapper);
            auto* field = new QHBoxLayout(wrapper); field->setContentsMargins(0, 0, 0, 0);
            auto submit = [this, wrapper, setting](const std::string& value) {
                if (!wrapper->isEnabled() || busy_ || value == setting.value) return;
                send({Operation::Write, 0, setting.id, value});
            };
            auto sliderOptions = sliderValues(setting);
            const bool wideSlider = !sliderOptions.empty();
            if (wideSlider) {
                auto values = std::make_shared<const std::vector<double>>(std::move(sliderOptions));
                auto selected = std::make_shared<std::string>(setting.value);
                auto* slider = new QSlider(Qt::Horizontal, wrapper);
                slider->setObjectName(q(setting.id));
                slider->setRange(0, static_cast<int>(values->size() - 1));
                bool currentOk = false;
                const double current = QLocale::c().toDouble(q(setting.value), &currentOk);
                const auto nearest = std::min_element(values->begin(), values->end(), [current](double a, double b) { return std::abs(a - current) < std::abs(b - current); });
                slider->setValue(static_cast<int>(std::distance(values->begin(), nearest)));
                auto* valueLabel = new QLabel(displayValue(setting.value, setting) + QStringLiteral(" dB"), wrapper);
                valueLabel->setObjectName(QStringLiteral("value:") + q(setting.id));
                valueLabel->setMinimumWidth(88);
                valueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
                field->addWidget(slider, 1);
                field->addWidget(valueLabel);
                auto* debounce = new QTimer(wrapper);
                debounce->setSingleShot(true); debounce->setInterval(120);
                connect(debounce, &QTimer::timeout, wrapper, [slider, selected, submit] {
                    if (!slider->isSliderDown()) submit(*selected);
                });
                connect(slider, &QSlider::sliderReleased, wrapper, [debounce, selected, submit] {
                    debounce->stop(); submit(*selected);
                });
                connect(slider, &QSlider::valueChanged, wrapper, [values, selected, valueLabel, debounce, slider](int index) {
                    const double v = values->at(static_cast<std::size_t>(index));
                    // The visible decimal is also the submitted value (no spurious FP tails).
                    const auto text = fixedDecimal(v);
                    *selected = text.toStdString();
                    valueLabel->setText(text + QStringLiteral(" dB"));
                    if (!slider->isSliderDown()) debounce->start();
                });

            } else if (setting.type == SettingType::Boolean && (setting.value == "true" || setting.value == "false" || setting.value == "1" || setting.value == "0")) {
                auto* checkbox = new QCheckBox(wrapper); checkbox->setObjectName(q(setting.id));
                checkbox->setChecked(setting.value == "true" || setting.value == "1");
                field->addWidget(checkbox, 1);
                connect(checkbox, &QCheckBox::toggled, wrapper, [submit](bool checked) { submit(checked ? "true" : "false"); });
            } else if (setting.type == SettingType::Choice || setting.type == SettingType::Boolean || (setting.presentation == Presentation::SampleRate && !setting.choices.empty())) {
                auto* combo = new QComboBox(wrapper); combo->setObjectName(q(setting.id));
                const bool custom = setting.presentation == Presentation::SampleRate && setting.type == SettingType::Real;
                const bool scaled = displayScale(setting) != 1.0;
                if (setting.type == SettingType::Boolean) {
                    combo->addItem(tr("Off"), QStringLiteral("false")); combo->addItem(tr("On"), QStringLiteral("true"));
                } else for (const auto& c : setting.choices) combo->addItem(scaled ? displayValue(c.value, setting) : q(c.label.empty() ? c.value : c.label), q(c.value));
                int current = combo->findData(q(setting.value));
                if (current < 0 && scaled) {
                    // Different string representations of the same number should match.
                    bool ok = false;
                    const double currentNumber = QLocale::c().toDouble(q(setting.value), &ok);
                    if (ok) for (int i = 0; i < combo->count(); ++i) {
                        bool optionOk = false;
                        const double option = QLocale::c().toDouble(combo->itemData(i).toString(), &optionOk);
                        if (optionOk && option == currentNumber) { current = i; break; }
                    }
                }
                if (custom) {
                    combo->setEditable(true);
                    combo->setInsertPolicy(QComboBox::NoInsert);
                    auto* validator = new QDoubleValidator(0.0, std::numeric_limits<double>::max(), 9, combo);
                    validator->setLocale(QLocale::c()); validator->setNotation(QDoubleValidator::StandardNotation);
                    combo->setValidator(validator);
                    if (current < 0) { combo->setCurrentIndex(-1); combo->setEditText(displayValue(setting.value, setting)); }
                    else combo->setCurrentIndex(current);
                } else if (current < 0) {
                    combo->insertItem(0, tr("Current: %1 (select a supported value)").arg(scaled ? displayValue(setting.value, setting) : q(setting.value)));
                    combo->setCurrentIndex(0);
                } else combo->setCurrentIndex(current);
                field->addWidget(combo, 1);
                auto getValue = [combo, custom, setting] {
                    const int index = combo->currentIndex();
                    if (index >= 0 && combo->currentText() == combo->itemText(index) && combo->currentData().isValid()) return combo->currentData().toString().toStdString();
                    return custom ? rawValue(combo->currentText(), displayScale(setting)) : std::string{};
                };
                auto commit = [combo, custom, getValue, submit] {
                    if(custom && !combo->lineEdit()->hasAcceptableInput()) return;
                    const auto value=getValue();
                    if(!value.empty()) submit(value);
                };
                connect(combo, &QComboBox::activated, wrapper, commit);
                if(custom) connect(combo->lineEdit(), &QLineEdit::editingFinished, wrapper, commit);
            } else {
                const bool scaled = displayScale(setting) != 1.0;
                const auto initial = scaled ? displayValue(setting.value, setting) : q(setting.value);
                auto* edit = new QLineEdit(initial, wrapper); edit->setObjectName(q(setting.id)); field->addWidget(edit, 1);
                if (scaled) {
                    auto* validator = new QDoubleValidator(-std::numeric_limits<double>::max(), std::numeric_limits<double>::max(), 9, edit);
                    validator->setLocale(QLocale::c()); validator->setNotation(QDoubleValidator::StandardNotation);
                    edit->setValidator(validator);
                }
                connect(edit, &QLineEdit::editingFinished, wrapper, [edit, setting, initial, scaled, submit] {
                    if(!edit->hasAcceptableInput() || edit->text()==initial) return;
                    const auto value=scaled ? rawValue(edit->text(), displayScale(setting)) : edit->text().toStdString();
                    if(!scaled || !value.empty()) submit(value);
                });
            }
            auto tooltip = description(setting);
            if (setting.id == "app:allowHfTuning")
                tooltip = tr("Allow RTL-SDR tuning below the driver-reported range. The device and driver must support HF reception.");
            if (setting.id == "app:autoDirectSampling")
                tooltip = tr("Use the selected direct-sampling input below the switch frequency and normal sampling at or above it. Verify the receiver's HF input wiring; V4 and V4Lc do not need this setting.");
            if (setting.id == "app:directSamplingThreshold")
                tooltip = tr("Below this receive frequency, use the selected direct-sampling input when automatic switching is enabled.");
            if (setting.id == "app:directSamplingInput")
                tooltip = tr("Choose the I or Q input connected to the receiver's HF path. RTL-SDR Blog V3 uses Q.");
            if (!setting.editable) tooltip=tr("Controlled by automatic direct sampling. Disable it to change this setting manually.");
            if (!tooltip.isEmpty()) tooltip += '\n';
            tooltip += setting.changePolicy == ChangePolicy::Live ? tr("Adjustable during IQ acquisition.") : tr("Automatically restarts IQ acquisition; unavailable while recording.");
            wrapper->setToolTip(tooltip);
            const auto units = displayUnits(setting);
            const auto label=(setting.id == "app:allowHfTuning" ? tr("Allow HF tuning below reported range") : setting.id=="app:autoDirectSampling" ? tr("Automatic direct sampling (SoapyRTLSDR)") : setting.id=="app:directSamplingThreshold" ? tr("Direct sampling switch frequency") : setting.id=="app:directSamplingInput" ? tr("Automatic direct sampling input") : q(setting.label)) + (units.isEmpty() ? QString{} : QStringLiteral(" (%1)").arg(units));
            if(wideSlider) { it->second->addRow(new QLabel(label,content)); it->second->addRow(wrapper); }
            else it->second->addRow(label,wrapper);
        }
        layout->addStretch(1);
    }
    scroll_->setWidget(content);
    scroll_->verticalScrollBar()->setValue(previousScroll);
}
}
