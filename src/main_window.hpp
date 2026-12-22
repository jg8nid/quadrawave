#pragma once
#include "device_worker.hpp"
#include <QMainWindow>
#include <memory>

class QComboBox;
class QDockWidget;
class QPushButton;
class QLabel;
class QLineEdit;
class QScrollArea;

namespace qw {
class MainWindow final : public QMainWindow {
public:
    MainWindow();
    ~MainWindow() override;
private:
    void send(Command command);
    void receive(Reply reply);
    void renderSettings(const std::optional<Snapshot>& snapshot);
    void refreshControls();
    void renderTuning(const std::optional<TuningState>& state);
    void submitTuning();
    QDockWidget* deviceDock_ = nullptr;
    QComboBox* devices_ = nullptr;
    QPushButton* scan_ = nullptr;
    QPushButton* open_ = nullptr;
    QPushButton* close_ = nullptr;
    QLabel* notice_ = nullptr;
    QLabel* deviceStatus_ = nullptr;
    QLabel* mainError_ = nullptr;
    QScrollArea* scroll_ = nullptr;
    QLineEdit* receiveFrequency_ = nullptr;
    QPushButton* tune_ = nullptr;
    QPushButton* centerOnReceive_ = nullptr;
    QLabel* centerFrequency_ = nullptr;
    QLabel* offset_ = nullptr;
    QLabel* tuningDetails_ = nullptr;
    std::optional<TuningState> tuningState_;
    bool busy_ = false;
    bool opened_ = false;
    std::unique_ptr<DeviceWorker> worker_;
};
}
