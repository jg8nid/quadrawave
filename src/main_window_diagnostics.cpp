// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"
#include <QDialog>
#include <QGroupBox>
#include <QLabel>
#include <QVBoxLayout>

namespace qw {
QDialog* MainWindow::setupDiagnostics(QWidget* central) {
    auto* iqGroup = new QGroupBox(tr("IQ acquisition"), central);
    auto* iqLayout = new QVBoxLayout(iqGroup);
    iqStatus_ = new QLabel(tr("Stopped"), iqGroup);
    iqStatus_->setObjectName(QStringLiteral("iqStreamStatus"));
    iqStatus_->setWordWrap(true); iqStatus_->setTextFormat(Qt::PlainText);
    iqLayout->addWidget(iqStatus_);
    iqCounters_ = new QLabel(iqGroup);
    iqCounters_->setObjectName(QStringLiteral("iqCounters"));
    iqCounters_->setWordWrap(true);
    iqLayout->addWidget(iqCounters_);
    auto* diagnostics = new QDialog(this);
    diagnostics->setObjectName(QStringLiteral("diagnosticsWindow"));
    diagnostics->setWindowTitle(tr("Diagnostics"));
    diagnostics->resize(560,360);
    auto* diagnosticLayout = new QVBoxLayout(diagnostics);
    diagnosticLayout->addWidget(tuningDetails_);
    diagnosticLayout->addWidget(iqGroup);
    demodStatus_=new QLabel(tr("Demodulation stopped"),diagnostics);
    demodStatus_->setObjectName(QStringLiteral("demodStatus"));
    demodStatus_->setWordWrap(true);
    demodStatus_->setTextFormat(Qt::PlainText);
    diagnosticLayout->addWidget(demodStatus_);
    diagnosticLayout->addStretch();

    return diagnostics;
}
} // namespace qw
