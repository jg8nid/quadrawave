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
class QSlider;

namespace qw {
class MainWindow final : public QMainWindow {
    Q_OBJECT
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
    void renderStreamStatus();
    void setupLanguageMenu();
    void refreshAudioSinks();
    QDockWidget* deviceDock_ = nullptr;
    QComboBox* devices_ = nullptr;
    QPushButton* scan_ = nullptr;
    QPushButton* open_ = nullptr;
    QPushButton* close_ = nullptr;
    QLabel* notice_ = nullptr;
    QLabel* deviceStatus_ = nullptr;
    QLabel* mainError_ = nullptr;
    QScrollArea* scroll_ = nullptr;
    std::vector<QWidget*> stoppedOnlyControls_;
    QLineEdit* receiveFrequency_ = nullptr;
    QPushButton* tune_ = nullptr;
    QPushButton* centerOnReceive_ = nullptr;
    QLabel* centerFrequency_ = nullptr;
    QLabel* offset_ = nullptr;
    QLabel* tuningDetails_ = nullptr;
    std::optional<TuningState> tuningState_;
    QComboBox* audioSink_ = nullptr;
    QComboBox* amBandwidth_ = nullptr;
    QPushButton* scanAudio_ = nullptr;
    QPushButton* startDemod_ = nullptr;
    QPushButton* stopDemod_ = nullptr;
    QSlider* volume_ = nullptr;
    QLabel* demodStatus_ = nullptr;
    bool demodRunning_ = false;

    QPushButton* chooseRecordingDir_ = nullptr;
    QPushButton* startRecording_ = nullptr;
    QPushButton* stopRecording_ = nullptr;
    QLabel* recordingDirLabel_ = nullptr;
    QLabel* recordingStatusLabel_ = nullptr;
    QString recordingDirectory_;
    RecordingPhase recordingPhase_ = RecordingPhase::Idle;
    QLabel* iqStatus_ = nullptr;
    QLabel* iqCounters_ = nullptr;
    bool streaming_ = false;
    bool busy_ = false;
    bool opened_ = false;
    std::unique_ptr<DeviceWorker> worker_;
};
}
