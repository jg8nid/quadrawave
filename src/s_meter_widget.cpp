// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "s_meter_widget.hpp"
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace qw {
SMeterWidget::SMeterWidget(QWidget* parent):QWidget(parent) {
    setMinimumSize(260,std::max(112,fontMetrics().height()*2+82));
    // The dial scales with the available height; extra width only adds blank
    // space beside it. Keep the face close to its natural 320-pixel width.
    setMaximumWidth(340);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    setToolTip(tr("Channel IQ power before detection and DSP AGC. Relative S9 requires a known reference signal and fixed receiver gain."));
    needleAnimation_.setDuration(100);
    needleAnimation_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&needleAnimation_,&QVariantAnimation::valueChanged,this,[this](const QVariant& v) {
        needlePosition_=v.toDouble(); update();
    });
}
double SMeterWidget::targetPosition() const {
    if(!reading_) return 0;
    const double low=reference_?*reference_-54:-120;
    const double high=reference_?*reference_+60:0;
    return std::clamp((*reading_-low)/(high-low),0.,1.);
}
void SMeterWidget::setReading(std::optional<double> dbfs) {
    if(dbfs && !std::isfinite(*dbfs)) dbfs.reset();
    if(dbfs==reading_) return;
    reading_=dbfs;
    needleAnimation_.stop();
    if(reading_) {
        needleAnimation_.setStartValue(needlePosition_);
        needleAnimation_.setEndValue(targetPosition());
        needleAnimation_.start();
    } else needlePosition_=0;
    update();
}
void SMeterWidget::setReference(std::optional<double> s9Dbfs) {
    if(s9Dbfs && (!std::isfinite(*s9Dbfs) || *s9Dbfs<-150 || *s9Dbfs>0)) s9Dbfs.reset();
    if(s9Dbfs==reference_) return;
    reference_=s9Dbfs;
    needleAnimation_.stop();
    needlePosition_=targetPosition();
    update();
}
void SMeterWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto fm=p.fontMetrics();
    const double low=reference_?*reference_-54:-120;
    const double high=reference_?*reference_+60:0;
    const double warning=reference_?*reference_:-20;
    const auto fraction=[&](double db) {return std::clamp((db-low)/(high-low),0.,1.);};
    const auto title=reference_?tr("S meter (relative)"):tr("S meter (uncalibrated)");
    QString value=reading_?tr("%1 dBFS").arg(*reading_,0,'f',1):QStringLiteral("—");
    if(reference_ && reading_) {
        const double relative=*reading_-*reference_;
        const auto s=relative>0?QStringLiteral("S9+%1 dB").arg(relative,0,'f',0):
            QStringLiteral("S%1").arg(std::clamp(9+relative/6,0.,9.),0,'f',1);
        value=s+QStringLiteral(" · ")+value;
    }
    const int valueWidth=fm.horizontalAdvance(value);
    const auto foreground=palette().color(QPalette::WindowText);
    p.setPen(foreground);
    p.drawText(QRect(0,0,std::max(0,width()-valueWidth-8),fm.height()),Qt::AlignLeft|Qt::AlignVCenter,
        fm.elidedText(title,Qt::ElideRight,std::max(0,width()-valueWidth-8)));
    p.drawText(QRect(0,0,width(),fm.height()),Qt::AlignRight|Qt::AlignVCenter,value);

    // A shallow moving-coil dial with its virtual pivot below the face,
    // as on traditional compact HF receivers. Fit the same aspect ratio
    // at every screen DPI and do not distort the angular scale.
    const QRectF face(1,fm.height()+4,width()-2,height()-fm.height()-5);
    p.setPen(palette().color(QPalette::Mid));
    p.setBrush(palette().color(QPalette::Base));
    p.drawRoundedRect(face,5,5);
    p.save();
    p.setClipRect(face.adjusted(2,2,-2,-2));
    const double scale=std::min((face.width()-8)/320.,(face.height()-4)/90.);
    p.translate(face.center().x()-160*scale,face.center().y()-45*scale);
    p.scale(scale,scale);
    const QPointF pivot(160,242);
    constexpr double radius=220;
    constexpr double angle=32*std::numbers::pi/180;
    const auto point=[&](double f,double r) {
        const double a=(2*f-1)*angle;
        return pivot+QPointF(r*std::sin(a),-r*std::cos(a));
    };
    const QColor accent=palette().color(QPalette::Base).lightness()<128?QColor(255,137,91):QColor(176,47,29);
    const auto arc=[&](double start,double end,const QColor& color) {
        QPainterPath path(point(start,radius));
        for(int i=1;i<=80;++i) path.lineTo(point(start+(end-start)*i/80.,radius));
        p.setPen(QPen(color,1.5,Qt::SolidLine,Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
    };
    const auto dialText=palette().color(QPalette::Text);
    arc(0,fraction(warning),dialText);
    arc(fraction(warning),1,accent);
    auto dialFont=font();
    dialFont.setPixelSize(12);
    p.setFont(dialFont);
    const auto tick=[&](double db,const QString& label={}) {
        const auto f=fraction(db);
        const auto color=db>warning?accent:dialText;
        p.setPen(QPen(color,label.isEmpty()?0.8:1.3));
        p.drawLine(point(f,radius),point(f,radius+(label.isEmpty()?4:7)));
        if(!label.isEmpty()) {
            const auto pos=point(f,radius+17);
            p.drawText(QRectF(pos.x()-22,pos.y()-8,44,16),Qt::AlignCenter,label);
        }
    };
    if(reference_) {
        for(int s=0;s<=9;++s) tick(*reference_+(s-9)*6,s%2==1?QString::number(s):QString{});
        for(int db=10;db<=60;db+=10) tick(*reference_+db,db%20==0?QStringLiteral("+%1").arg(db):QString{});
    } else {
        for(int db=-120;db<=0;db+=10) tick(db,db%20==0?QString::number(db):QString{});
    }
    // The needle is deliberately clipped at the lower edge of the face;
    // its unseen pivot produces a true angular sweep, not a moving bar.
    p.setPen(QPen(accent,2.2,Qt::SolidLine,Qt::RoundCap));
    p.drawLine(pivot,point(needlePosition_,radius-3));
    p.restore();
}
}
