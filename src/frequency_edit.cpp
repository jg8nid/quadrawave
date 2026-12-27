// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "frequency_edit.hpp"
#include <QRegularExpressionValidator>
#include <QFontDatabase>
#include <QWheelEvent>
#include <QKeyEvent>
#include <algorithm>
#include <cmath>

namespace qw {
namespace {
constexpr qint64 maxHz=999999999999999LL; // Integer exactly representable in double.
bool digit(QChar c) { return c>=QLatin1Char('0') && c<=QLatin1Char('9'); }
}
FrequencyEdit::FrequencyEdit(QWidget* parent):QLineEdit(parent) {
    setAlignment(Qt::AlignRight);
    auto fixed=QFontDatabase::systemFont(QFontDatabase::FixedFont);
    fixed.setStyleHint(QFont::Monospace);
    setFont(fixed);
    setValidator(new QRegularExpressionValidator(
        QRegularExpression(QStringLiteral("(?:[0-9][ \\x{2009}\\x{202F}]*){1,15}")),this));
    wheelCommit_.setSingleShot(true);
    wheelCommit_.setInterval(75);
    connect(&wheelCommit_,&QTimer::timeout,this,[this]{ if(isEnabled() && hasAcceptableInput()) emit returnPressed(); });
    connect(this,&QLineEdit::textEdited,this,[this]{wheelCommit_.stop(); wheelRemainder_=0;});
}
QString FrequencyEdit::grouped(qint64 hz) {
    QString s=QString::number(hz);
    // Normally show one GHz digit plus three groups (10 digits total).
    // Retain the larger input range for devices or recordings above 10 GHz.
    s=s.rightJustified(10,QLatin1Char('0'));
    for(qsizetype i=s.size()-3;i>0;i-=3) s.insert(i,QChar(0x202f));
    return s;
}
std::optional<qint64> FrequencyEdit::frequency() const {
    if(!hasAcceptableInput()) return {};
    QString s;
    for(const auto c:text()) if(digit(c)) s+=c;
    bool ok=false;
    const auto hz=s.toLongLong(&ok);
    if(!ok||hz<0||hz>maxHz) return {};
    return hz;
}
void FrequencyEdit::setFrequency(std::optional<double> hz) {
    wheelCommit_.stop();
    wheelRemainder_=0;
    const QString next=hz && std::isfinite(*hz) && *hz>=0 && *hz<=static_cast<double>(maxHz)
        ?grouped(std::llround(*hz)):QString{};
    if(text()!=next) setText(next);
}
void FrequencyEdit::wheelEvent(QWheelEvent* event) {
    const auto hz=frequency();
    if(!isEnabled()||!hz||event->angleDelta().y()==0) { event->ignore(); return; }
    const auto s=text();
    // cursorPositionAt returns the nearest insertion boundary. Shift by
    // half a digit so the whole digit, not only its left half, selects it.
    const auto pos=event->position().toPoint()-QPoint(fontMetrics().horizontalAdvance(QLatin1Char('0'))/2,0);
    auto index=std::min<qsizetype>(cursorPositionAt(pos),s.size()-1);
    while(index>0 && !digit(s[index])) --index;
    qint64 step=1;
    for(auto i=index+1;i<s.size();++i) if(digit(s[i])) step*=10;
    if(step!=wheelStep_) { wheelStep_=step; wheelRemainder_=0; }
    wheelRemainder_+=event->angleDelta().y();
    const int ticks=wheelRemainder_/120;
    wheelRemainder_%=120;
    event->accept();
    if(!ticks) return;
    // Clamp before multiplication to avoid overflow from unusual wheel deltas.
    const auto limit=ticks>0?(maxHz-*hz)/step:*hz/step;
    const auto n=std::min<qint64>(std::abs(static_cast<qint64>(ticks)),limit);
    const auto next=*hz+(ticks>0?n:-n)*step;
    if(next==*hz) return;
    setText(grouped(next));
    if(!wheelCommit_.isActive()) wheelCommit_.start();
}
void FrequencyEdit::keyPressEvent(QKeyEvent* event) {
    if(stepRequested && event->modifiers()==Qt::NoModifier && (event->key()==Qt::Key_Up || event->key()==Qt::Key_Down)) {
        wheelCommit_.stop();wheelRemainder_=0;stepRequested(event->key()==Qt::Key_Up?1:-1);event->accept();return;
    }
    QLineEdit::keyPressEvent(event);
}
}
