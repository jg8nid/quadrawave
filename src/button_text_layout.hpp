#pragma once
#include <QTextLayout>
#include <QTextOption>
#include <algorithm>

namespace qw {
// Prefer natural line breaks; split an individual word only when it cannot fit.
inline qreal layoutButtonText(QTextLayout& layout, qreal width) {
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    option.setAlignment(Qt::AlignHCenter);
    layout.setTextOption(option);
    layout.beginLayout();
    qreal height=0;
    while(true) {
        auto line=layout.createLine();
        if(!line.isValid()) break;
        line.setLineWidth(std::max<qreal>(1,width));
        line.setPosition(QPointF(0,height));
        height+=line.height();
    }
    layout.endLayout();
    return height;
}
}
