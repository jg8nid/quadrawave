// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "device_worker.hpp"
#include <QComboBox>
#include <QSettings>
#include <cmath>

namespace qw {
inline int bandwidthIndex(QComboBox* combo,int bandwidth,const QString& label) {
    const int existing=combo->findData(bandwidth);
    if(existing>=0)return existing;
    int index=0;
    while(index<combo->count() && combo->itemData(index).toInt()<bandwidth)++index;
    combo->insertItem(index,label,bandwidth);
    return index;
}
inline QString dspAgcKey(DemodMode mode) {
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
inline DspAgcMode savedDspAgc(DemodMode mode) {
    bool ok=false;
    const int value=QSettings().value(dspAgcKey(mode),static_cast<int>(defaultDspAgc(mode))).toInt(&ok);
    return ok && validDspAgcMode(value)?static_cast<DspAgcMode>(value):defaultDspAgc(mode);
}

// AF software gain in dB relative to unity; the step below -60 dB is mute.
constexpr int mutedVolume=-61;
inline float afGain(int db) {
    return db<=mutedVolume ? 0.0f : static_cast<float>(std::pow(10.0,db/20.0));
}
inline QString afVolumeText(int db) {
    return db<=mutedVolume ? QStringLiteral("−∞ dB") : QString::number(db)+QStringLiteral(" dB");
}
inline QString fixedDecimal(double n, int decimals = 9) {
    auto value = QString::number(n, 'f', decimals);
    while (value.endsWith('0')) value.chop(1);
    if (value.endsWith('.')) value.chop(1);
    return value == QStringLiteral("-0") ? QStringLiteral("0") : value;
}
} // namespace qw
