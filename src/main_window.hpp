// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "device_worker.hpp"
#include "rig_control.hpp"
#include "band_plan.hpp"
#include "bookmarks.hpp"
#include "data_transfer.hpp"
#include <QMainWindow>
#include <QDateTime>
#include <QElapsedTimer>
#include <memory>
#include <functional>

class QComboBox;
class QCheckBox;
class QAction;
class QDockWidget;
class QDialog;
class QPushButton;
class QLabel;
class QLineEdit;
class QScrollArea;
class QSlider;
class QSplitter;
class QSpinBox;
class QButtonGroup;
class QFormLayout;
class QTreeWidget;
class QGroupBox;
class QTextEdit;
class QVBoxLayout;
class QMenu;
class QTimer;
class QProgressBar;

namespace qw {
inline constexpr int defaultWfmBandwidthHz=150000;
class FrequencyEdit;
class SpectrumWidget;
class SMeterWidget;
class WaterfallWidget;
class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();
    ~MainWindow() override;
signals:
    void restartRequested();
private:
    void send(Command command);
    void receive(Reply reply);
    void renderSettings(const std::optional<Snapshot>& snapshot);
    void refreshControls();
    void renderTuning(const std::optional<TuningState>& state);
    struct RfDisplay {
        QWidget* panel;
        QVBoxLayout* layout;
        QWidget* waterfallPanel;
        WaterfallWidget* waterfall;
        QComboBox* fftSize;
        QComboBox* fftWindow;
    };
    void setupTuning(QWidget* central,QVBoxLayout* outer);
    void connectTuning();
    RfDisplay setupRfDisplay(QSplitter* split,int initialHeight);
    void submitTuning();
    void submitDemod();
    Command demodCommand(DemodMode mode,double bandwidth) const;
    void setConfiguredMode(DemodMode mode);
    void selectDemod(DemodMode mode,int bandwidth);
    std::optional<RigResponse> rigRequest(const RigRequest& request);
    void renderStreamStatus();
    void showRecordingError(bool audio,const QString& error);
    void renderRecordingStatus(const StreamStatus& state);
    void setupRecordingControls(QWidget* spectrumPanel,QVBoxLayout* spectrumLayout);
    void setupPlaybackControls();
    void updatePlaybackControls(const StreamStatus& state);
    void setupDeviceSettings(QMenu* file);
    QDialog* setupDiagnostics(QWidget* central);
    void setupRigMenu();
    void updateSpectrumPassband(const DemodStatus* applied=nullptr);
    void syncSsbCutControls();
    void updateSsbCutWidth(int width);
    void scheduleDemodBandwidth();
    void applyPendingDemodBandwidth();
    void setupLanguageMenu();
    void refreshAudioSinks();
    void setupDemodControls(QWidget* controls,QVBoxLayout* controlLayout,QMenu* file);
    std::function<void()> setupDemodSpectrum(QWidget* controls,QVBoxLayout* controlLayout,QMenu* viewMenu,int availableHeight);
    void setupAfFilter(QMenu* file);
    void loadAfFilterSettings();
    void saveAfFilterSettings();
    void rebuildBandCombo();
    void syncActiveBand();
    void qsyBand(const QString& id);
    void applyBandMode(const BandPlan& band);
    void applyBandView();
    void setupBookmarks(QMenu* bookmarksMenu);
    void addCurrentBookmark();
    void manageBookmarks();
    void recallBookmark(const Bookmark& bookmark);
    void applyBookmarkSettings(const Bookmark& bookmark);
    void refreshBookmarkList();
    void editBookmark(int index);
    void deleteBookmark(int index);
    void setupDataMenu(QMenu* file);
    void exportData(TransferKind kind);
    void importData(TransferKind kind);
    void importFile(TransferKind kind,const QString& path);
    void resetAll();
    void saveCurrentSettings();
    std::optional<QMap<QString,QVariant>> importedSettings_;
    struct ResetOptions { bool bookmarks,bands; };
    std::optional<ResetOptions> pendingReset_;
    QTreeWidget* bookmarkList_=nullptr;
    QPushButton* editBookmarkButton_=nullptr;
    QDialog* bookmarkWindow_=nullptr;
    std::optional<Bookmark> pendingBookmarkTune_;
    QAction *addBookmarkAction_=nullptr,*manageBookmarksAction_=nullptr;
    BandPlans bands_;
    QString activeBandId_;
    QString explicitBandId_;
    std::optional<BandPlan> pendingBandQsy_;
    QComboBox* bandCombo_=nullptr;
    QPushButton* editBands_=nullptr;
    QDockWidget* deviceDock_ = nullptr;
    QAction* autoStartDemod_=nullptr;
    QAction* openSigmf_=nullptr;
    QAction* restartSigmf_=nullptr;
    QAction* resumeReceiver_=nullptr;
    bool canResumeReceiver_=false;
    QAction* closeSigmf_=nullptr;
    QComboBox* devices_ = nullptr;
    QPushButton* scan_ = nullptr;
    QPushButton* open_ = nullptr;
    QPushButton* close_ = nullptr;
    QLabel* notice_ = nullptr;
    QLabel* deviceStatus_ = nullptr;
    QLabel* mainError_ = nullptr;
    QScrollArea* scroll_ = nullptr;
    std::vector<QWidget*> stoppedOnlyControls_;
    FrequencyEdit* receiveFrequency_ = nullptr;
    QPushButton *bandStepDown_=nullptr,*bandStepUp_=nullptr;
    SpectrumWidget* spectrumWidget_ = nullptr;
    SMeterWidget* sMeter_=nullptr;
    QAction* setS9_=nullptr;
    QAction* clearS9_=nullptr;
    std::uint64_t meterReferenceRevision_=0;
    QPushButton* tune_ = nullptr;
    QPushButton* centerOnReceive_ = nullptr;
    QComboBox* iqOffsetMode_=nullptr;
    QSpinBox* iqOffsetFixed_=nullptr;
    QLabel* centerFrequency_ = nullptr;
    QLabel* offset_ = nullptr;
    QLabel* iqLevel_ = nullptr;
    QLabel* tuningDetails_ = nullptr;
    std::optional<TuningState> tuningState_;
    std::optional<Snapshot> deviceSnapshot_;
    RigControl* rigControl_=nullptr;
    QComboBox* audioSink_ = nullptr;
    QLabel* afFilterMode_=nullptr;
    QCheckBox* afFilterEnabled_=nullptr;
    QComboBox* afFilterType_=nullptr;
    QSpinBox *afFilterLow_=nullptr,*afFilterHigh_=nullptr;
    QSlider *afFilterLowSlider_=nullptr,*afFilterHighSlider_=nullptr;
    QComboBox* amBandwidth_ = nullptr;
    QButtonGroup* modeButtons_=nullptr;
    QComboBox* wfmVariant_=nullptr;
    QComboBox* ssbVariant_=nullptr;
    QWidget *ssbSidebandRow_=nullptr,*ecssSidebandRow_=nullptr,*ecssSidebandGroup_=nullptr;
    QSpinBox* ssbLowCut_=nullptr;
    QSpinBox* ssbHighCut_=nullptr;
    QSpinBox* cwBandwidth_=nullptr;
    QSpinBox* cwPitch_=nullptr;
    QFormLayout* demodLayout_=nullptr;
    QWidget* squelchRow_=nullptr;
    QLabel* demodSummary_=nullptr;
    QLabel* streamSummary_=nullptr;
    QWidget* playbackControls_=nullptr;
    QProgressBar* playbackProgress_=nullptr;
    QCheckBox* playbackRepeat_=nullptr;
    QString attachedProfileId_;
    QString autoAttachId_;
    QComboBox* fmDeemphasis_ = nullptr;
    QComboBox* ecssSideband_ = nullptr;
    QLabel* bandwidthLabel_ = nullptr;
    int lastAmBandwidth_=defaultAmBandwidthHz, lastFmBandwidth_=defaultWfmBandwidthHz, lastSsbBandwidth_=defaultSsbBandwidthHz, lastNbfmBandwidth_=12500, lastEcssBandwidth_=defaultAmBandwidthHz;
    int lastCwBandwidth_=500;
    DemodMode configuredMode_=DemodMode::AM;
    QPushButton* scanAudio_ = nullptr;
    QPushButton* startDemod_ = nullptr;
    QPushButton* stopDemod_ = nullptr;
    QComboBox* dspAgc_ = nullptr;
    QSlider* volume_ = nullptr;
    QSlider* squelch_ = nullptr;
    QLabel* demodStatus_ = nullptr;
    bool demodRunning_ = false;
    struct PendingDemodBandwidth {DemodMode mode; int width; int lowCut;};
    std::optional<PendingDemodBandwidth> pendingDemodBandwidth_;
    QTimer* demodBandwidthTimer_=nullptr;
    bool demodBandwidthTextEditing_=false;

    QPushButton* chooseRecordingDir_ = nullptr;
    QComboBox* recordingFormat_ = nullptr;
    QPushButton* startRecording_ = nullptr;
    QPushButton* stopRecording_ = nullptr;
    QTextEdit* recordingDirLabel_ = nullptr;
    QTextEdit* recordingStatusLabel_ = nullptr;
    QString recordingDirectory_;
    RecordingPhase recordingPhase_ = RecordingPhase::Idle;
    QPushButton *chooseAudioRecordingDir_=nullptr,*startAudioRecording_=nullptr,*stopAudioRecording_=nullptr;
    QTextEdit *audioRecordingDirLabel_=nullptr,*audioRecordingStatusLabel_=nullptr;
    QComboBox* audioRecordingFormat_=nullptr;
    QString audioRecordingDirectory_;
    RecordingPhase audioRecordingPhase_=RecordingPhase::Idle;
    struct RecordingDetails {
        QDateTime started;
        QElapsedTimer timer;
        qint64 elapsedMs=0;
        QString format, error;
        bool running=false, startFailed=false;
    };
    RecordingDetails iqDetails_,audioDetails_;
    std::optional<Operation> pendingOperation_;
    QLabel *iqRecordingIndicator_=nullptr,*audioRecordingIndicator_=nullptr;
    QLabel* iqStatus_ = nullptr;
    QLabel* iqCounters_ = nullptr;
    bool streaming_ = false;
    bool playbackEnded_ = false;
    bool busy_ = false;
    bool opened_ = false;
    std::unique_ptr<DeviceWorker> worker_;
};
}
