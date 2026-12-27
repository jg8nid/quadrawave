// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QEvent>
#include <QTextDocument>
#include <QTextEdit>
#include <algorithm>
#include <cmath>

namespace qw {
// Recording paths may contain very long, unbroken names. Wrap them without
// inserting characters into the selectable text or expanding the side pane.
class WrappingDisplay final : public QTextEdit {
public:
    explicit WrappingDisplay(const QString& text,QWidget* parent):QTextEdit(parent) {
        setReadOnly(true);setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        document()->setDocumentMargin(0);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        setStyleSheet(QStringLiteral("QTextEdit { background: transparent; }"));
        setTextInteractionFlags(Qt::TextSelectableByMouse|Qt::TextSelectableByKeyboard);
        connect(document(),&QTextDocument::contentsChanged,this,[this]{adjustHeight();});
        setPlainText(text);adjustHeight();
    }
protected:
    void resizeEvent(QResizeEvent* event) override {QTextEdit::resizeEvent(event);adjustHeight();}
    void changeEvent(QEvent* event) override {
        QTextEdit::changeEvent(event);
        if(event->type()==QEvent::FontChange || event->type()==QEvent::StyleChange)adjustHeight();
    }
private:
    void adjustHeight() {
        if(viewport()->width()<=0)return;
        document()->setTextWidth(viewport()->width());
        const int height=std::max(fontMetrics().height(),static_cast<int>(std::ceil(document()->size().height())))+2*frameWidth();
        if(height!=minimumHeight() || height!=maximumHeight())setFixedHeight(height);
    }
};
inline void setDisplayText(QTextEdit* display,const QString& text) {
    if(display->toPlainText()!=text)display->setPlainText(text);
}
}
