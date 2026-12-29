// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "button_text_layout.hpp"
#include <QEvent>
#include <QPushButton>
#include <QStyleOptionButton>
#include <QStylePainter>
#include <algorithm>
#include <cmath>

namespace qw {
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
} // namespace qw
