// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"
#include "frequency_edit.hpp"
#include "spectrum_widget.hpp"
#include <QComboBox>
#include <QSignalBlocker>
#include <algorithm>
#include <cmath>
#include <tuple>

namespace qw {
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
    spectrumWidget_->setActiveBandId(activeBandId_);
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
} // namespace qw
