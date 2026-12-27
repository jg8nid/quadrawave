// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QWidget>
#include <QVariantAnimation>
#include <optional>

namespace qw {
class SMeterWidget final : public QWidget {
    Q_OBJECT
public:
    explicit SMeterWidget(QWidget* parent=nullptr);
    void setReading(std::optional<double> dbfs);
    void setReference(std::optional<double> s9Dbfs);
    std::optional<double> reading() const { return reading_; }
    std::optional<double> reference() const { return reference_; }
    QSize sizeHint() const override { return {340,minimumHeight()}; }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    double targetPosition() const;
    std::optional<double> reading_,reference_;
    QVariantAnimation needleAnimation_;
    double needlePosition_=0;
};
}
