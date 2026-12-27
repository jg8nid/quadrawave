// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"
#include <QAction>
#include <QComboBox>
#include <QDockWidget>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QVBoxLayout>

namespace qw {
void MainWindow::setupDeviceSettings(QMenu* file) {
    deviceDock_ = new QDockWidget(tr("Device settings"), this);
    deviceDock_->setObjectName(QStringLiteral("deviceSettingsDock"));
    deviceDock_->setAllowedAreas(Qt::NoDockWidgetArea);
    deviceDock_->setFeatures(QDockWidget::DockWidgetClosable);
    auto* devicePanel = new QWidget(deviceDock_);
    auto* deviceLayout = new QVBoxLayout(devicePanel);
    devices_ = new QComboBox(devicePanel);
    devices_->setObjectName(QStringLiteral("deviceList"));
    devices_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    devices_->setMinimumContentsLength(16);
    deviceLayout->addWidget(devices_);
    auto* row = new QHBoxLayout;
    scan_ = new QPushButton(tr("Scan"), devicePanel); scan_->setObjectName(QStringLiteral("scanButton"));
    open_ = new QPushButton(tr("Attach"), devicePanel); open_->setObjectName(QStringLiteral("openButton"));
    close_ = new QPushButton(tr("Detach"), devicePanel); close_->setObjectName(QStringLiteral("closeButton"));
    row->addWidget(scan_); row->addWidget(open_); row->addWidget(close_);
    deviceLayout->addLayout(row);
    notice_ = new QLabel(devicePanel); notice_->setWordWrap(true); notice_->setTextFormat(Qt::PlainText); notice_->setTextInteractionFlags(Qt::TextSelectableByMouse); deviceLayout->addWidget(notice_);
    scroll_ = new QScrollArea(devicePanel); scroll_->setWidgetResizable(true); deviceLayout->addWidget(scroll_, 1);
    deviceDock_->setWidget(devicePanel);
    deviceDock_->setFloating(true);
    deviceDock_->resize(440,650);
    deviceDock_->hide(); // Hiding or closing the dock NEVER closes the receiver.
    auto* settingsAction = new QAction(tr("Device settings…"),this);
    settingsAction->setObjectName(QStringLiteral("deviceSettingsAction"));
    settingsAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+D")));
    connect(settingsAction,&QAction::triggered,this,[this] {
        if(deviceDock_->isMinimized()) deviceDock_->showNormal();
        else deviceDock_->show();
        deviceDock_->raise();deviceDock_->activateWindow();
    });
    file->insertAction(file->actions().first(),settingsAction);
    autoStartDemod_=new QAction(tr("Automatically start demodulation when receiver is attached"),this);
    autoStartDemod_->setObjectName(QStringLiteral("autoStartDemodAction"));
    autoStartDemod_->setCheckable(true);
    autoStartDemod_->setChecked(QSettings().value(QStringLiteral("demod/autoStartOnAttach"),false).toBool());
    autoStartDemod_->setToolTip(tr("Start demodulation with the saved settings after a receiver is attached. Audio may begin immediately."));
    file->insertAction(openSigmf_,autoStartDemod_);
    connect(autoStartDemod_,&QAction::toggled,this,[](bool enabled){QSettings().setValue(QStringLiteral("demod/autoStartOnAttach"),enabled);});
    connect(scan_, &QPushButton::clicked, this, [this] { send({Operation::Scan, 0, {}, {}}); });
    connect(open_, &QPushButton::clicked, this, [this] { if (devices_->currentIndex() >= 0) send({Operation::Open, static_cast<std::size_t>(devices_->currentIndex()), {}, {}}); });
    connect(close_, &QPushButton::clicked, this, [this] { send({Operation::Close, 0, {}, {}}); });
    connect(devices_, &QComboBox::currentIndexChanged, this, [this] { refreshControls(); });
}
}
