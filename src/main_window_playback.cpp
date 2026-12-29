// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"
#include <QCheckBox>
#include <QHBoxLayout>
#include <QEvent>
#include <QProgressBar>
#include <QStatusBar>
#include <algorithm>
#include <cmath>

namespace qw {
namespace {
// Prefer a wider display while allowing the status bar to shrink it when needed.
class PlaybackProgressBar final : public QProgressBar {
public:
    PlaybackProgressBar(QWidget* parent,QStatusBar* statusBar) : QProgressBar(parent), statusBar_(statusBar) {
        statusBar_->installEventFilter(this);
    }
    QSize sizeHint() const override {
        auto size=QProgressBar::sizeHint();
        // Leave room for receiver information, messages and the repeat control.
        size.setWidth(std::clamp(statusBar_->width()-600,150,440));
        return size;
    }
protected:
    bool eventFilter(QObject* watched,QEvent* event) override {
        if(watched==statusBar_ && event->type()==QEvent::Resize) {
            setMaximumWidth(std::clamp(statusBar_->width()-600,150,440));
            updateGeometry();
        }
        return QProgressBar::eventFilter(watched,event);
    }
private:
    QStatusBar* statusBar_;
};
}
void MainWindow::setupPlaybackControls() {
    playbackControls_=new QWidget(this);
    playbackControls_->setObjectName(QStringLiteral("sigmfPlaybackControls"));
    auto* row=new QHBoxLayout(playbackControls_);
    row->setContentsMargins(0,0,0,0);
    playbackProgress_=new PlaybackProgressBar(playbackControls_,statusBar());
    playbackProgress_->setObjectName(QStringLiteral("sigmfPlaybackProgress"));
    playbackProgress_->setRange(0,1000);
    playbackProgress_->setMinimumWidth(150);
    playbackProgress_->setMaximumWidth(440);
    playbackRepeat_=new QCheckBox(tr("Repeat"),playbackControls_);
    playbackRepeat_->setObjectName(QStringLiteral("sigmfPlaybackRepeat"));
    row->addWidget(playbackProgress_);row->addWidget(playbackRepeat_);
    connect(playbackRepeat_,&QCheckBox::toggled,this,[this](bool enabled) {
        if(worker_) worker_->setPlaybackRepeat(enabled);
    });
    statusBar()->addPermanentWidget(playbackControls_);
    playbackControls_->hide();
}

void MainWindow::updatePlaybackControls(const StreamStatus& state) {
    const bool playback=deviceSnapshot_ && deviceSnapshot_->playback;
    playbackControls_->setVisible(playback);
    if(!playback) return;
    const auto total=deviceSnapshot_->playbackSamples;
    const auto rate=deviceSnapshot_->tuning.sampleRateHz.value_or(0.0);
    const auto position=std::min(state.received,total);
    playbackProgress_->setValue(total?static_cast<int>(1000.0*static_cast<double>(position)/static_cast<double>(total)):0);
    const double seconds=rate>0 && std::isfinite(rate)?static_cast<double>(position)/rate:0.0;
    const double duration=rate>0 && std::isfinite(rate)?static_cast<double>(total)/rate:0.0;
    playbackProgress_->setFormat(tr("%1 / %2 s").arg(seconds,0,'f',1).arg(duration,0,'f',1));
}
}
