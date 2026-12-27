// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QLayout>
#include <QStyle>
#include <QWidget>
#include <algorithm>

namespace qw {
// A row of native controls that continues on another line when its contents
// no longer fit. The parent layout can ask for the height at any width.
class AdaptiveFlowLayout final : public QLayout {
public:
    explicit AdaptiveFlowLayout(QWidget* parent=nullptr):QLayout(parent) {}
    ~AdaptiveFlowLayout() override {while(auto* item=takeAt(0))delete item;}
    void addItem(QLayoutItem* item) override {items_.append(item);}
    int count() const override {return static_cast<int>(items_.size());}
    QLayoutItem* itemAt(int index) const override {return items_.value(index);}
    QLayoutItem* takeAt(int index) override {return index>=0 && index<items_.size()?items_.takeAt(index):nullptr;}
    Qt::Orientations expandingDirections() const override {return {};}
    bool hasHeightForWidth() const override {return true;}
    int heightForWidth(int width) const override {return arrange(QRect(0,0,width,0),false);}
    void setGeometry(const QRect& rect) override {QLayout::setGeometry(rect);arrange(rect,true);}
    QSize minimumSize() const override {
        QSize result;
        for(auto* item:items_)if(!item->isEmpty())result=result.expandedTo(item->minimumSize());
        const auto m=contentsMargins();return result+QSize(m.left()+m.right(),m.top()+m.bottom());
    }
    QSize sizeHint() const override {
        QSize result;int visible=0;
        for(auto* item:items_)if(!item->isEmpty()) {
            const auto size=item->sizeHint().expandedTo(item->minimumSize());
            result.rwidth()+=size.width();result.setHeight(std::max(result.height(),size.height()));++visible;
        }
        const auto m=contentsMargins();result.rwidth()+=std::max(0,visible-1)*gap(true)+m.left()+m.right();
        result.rheight()+=m.top()+m.bottom();return result;
    }
private:
    int gap(bool horizontal) const {
        if(spacing()>=0)return spacing();
        const auto* widget=parentWidget();
        return widget?std::max(0,widget->style()->pixelMetric(horizontal?QStyle::PM_LayoutHorizontalSpacing:QStyle::PM_LayoutVerticalSpacing,nullptr,widget)):0;
    }
    int arrange(const QRect& rect,bool apply) const {
        const auto margins=contentsMargins();
        const QRect available=rect.adjusted(margins.left(),margins.top(),-margins.right(),-margins.bottom());
        const int hgap=gap(true),vgap=gap(false);int x=available.x(),y=available.y(),lineHeight=0;
        for(auto* item:items_) {
            if(item->isEmpty())continue;
            const auto hint=item->sizeHint().expandedTo(item->minimumSize());
            const int width=std::min(hint.width(),std::max(0,available.width()));
            const int height=item->hasHeightForWidth()?std::max(item->minimumSize().height(),item->heightForWidth(width)):hint.height();
            if(lineHeight>0 && x+width>available.x()+available.width()) {x=available.x();y+=lineHeight+vgap;lineHeight=0;}
            if(apply)item->setGeometry(QRect(QPoint(x,y),QSize(width,height)));
            x+=width+hgap;lineHeight=std::max(lineHeight,height);
        }
        return y-rect.y()+lineHeight+margins.bottom();
    }
    QList<QLayoutItem*> items_;
};
}
