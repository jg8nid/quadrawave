// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QLineEdit>
#include <QTimer>
#include <optional>
#include <functional>

namespace qw {
class FrequencyEdit final : public QLineEdit {
public:
    explicit FrequencyEdit(QWidget* parent=nullptr);
    std::optional<qint64> frequency() const;
    void setFrequency(std::optional<double> hz);
    static QString grouped(qint64 hz);
    std::function<void(int)> stepRequested;
protected:
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
private:
    QTimer wheelCommit_;
    int wheelRemainder_=0;
    qint64 wheelStep_=0;
};
}
