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
    double needlePosition() const noexcept { return needlePosition_; }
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
