// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QAbstractItemView>
#include <QComboBox>
#include <QEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStyleOptionButton>
#include <QStyleOptionComboBox>
#include <QTimer>
#include <algorithm>
#include <functional>

namespace qw {
inline void centerRowContents(QHBoxLayout* row) {
    for(int i=0;i<row->count();++i) {
        auto* item=row->itemAt(i);
        if(item->spacerItem())continue;
        item->setAlignment((item->alignment() & ~Qt::Alignment(Qt::AlignVertical_Mask)) | Qt::AlignVCenter);
    }
    row->invalidate();
}
inline void centerFormFields(QFormLayout* form) {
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
} // namespace qw
