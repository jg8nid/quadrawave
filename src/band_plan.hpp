// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "iq_stream.hpp"
#include <QColor>
#include <QString>
#include <QVector>
#include <optional>

class QWidget;
namespace qw {
inline constexpr qint64 maxBandHz=999999999999999LL;
struct BandPlan {
    QString id,name;
    qint64 lowHz=0,highHz=0,stepHz=1000,originHz=0;
    std::optional<qint64> initialHz,lastHz;
    std::optional<DemodMode> mode;
    std::optional<int> bandwidthHz;
    QColor color=QColor("#397c9c");
    int priority=0;
    bool contains(qint64 hz) const noexcept {return hz>=lowHz && hz<=highHz;}
    bool valid() const;
    qint64 targetHz() const;
};
using BandPlans=QVector<BandPlan>;
const BandPlan* bandAt(const BandPlans& bands,qint64 hz);
std::optional<qint64> snapBandFrequency(const BandPlan& band,qint64 hz);
std::optional<qint64> stepBandFrequency(const BandPlan& band,qint64 hz,int direction);
BandPlans loadBandPlans();
bool saveBandPlans(const BandPlans& bands);
std::optional<BandPlans> editBandPlans(QWidget* parent,const BandPlans& bands);
}
