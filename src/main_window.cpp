#include "main_window.hpp"
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QFormLayout>
#include <QDoubleValidator>
#include <QDockWidget>
#include <QIcon>
#include <QKeySequence>
#include <QLocale>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMetaObject>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <map>
#include <utility>

namespace qw {
namespace {
QString q(const std::string& value) { return QString::fromStdString(value); }
// The driver always receives the underlying SI value, regardless of the unit shown.
double displayScale(const Setting& s) {
    return s.presentation == Presentation::Frequency || s.presentation == Presentation::SampleRate || s.presentation == Presentation::Bandwidth ? 1'000'000.0 : 1.0;
}
QString displayUnits(const Setting& s) {
    if (s.presentation == Presentation::Frequency || s.presentation == Presentation::Bandwidth) return QStringLiteral("MHz");
    if (s.presentation == Presentation::SampleRate) return QStringLiteral("MS/s");
    return q(s.units);
}
QString fixedDecimal(double n, int decimals = 9) {
    auto value = QString::number(n, 'f', decimals);
    while (value.endsWith('0')) value.chop(1);
    if (value.endsWith('.')) value.chop(1);
    return value == QStringLiteral("-0") ? QStringLiteral("0") : value;
}
QString displayValue(const std::string& raw, const Setting& s) {
    bool ok = false;
    const double v = QLocale::c().toDouble(q(raw), &ok);
    return ok && std::isfinite(v) ? fixedDecimal(v / displayScale(s)) : q(raw);
}
std::string rawValue(const QString& text, double scale) {
    bool ok = false;
    const double value = QLocale::c().toDouble(text, &ok) * scale;
    if (!ok || !std::isfinite(value)) return {};
    // Nine decimal places in MHz/MS/s correspond to three in Hz/S/s.
    return fixedDecimal(value, scale == 1'000'000.0 ? 3 : 9).toStdString();
}
QString description(const Setting& setting) {
    QString message = q(setting.description);
    const double scale = displayScale(setting);
    for (const auto& range : setting.ranges) {
        if (!message.isEmpty()) message += '\n';
        message += QStringLiteral("%1 – %2 %3").arg(fixedDecimal(range.minimum / scale), fixedDecimal(range.maximum / scale), displayUnits(setting));
        if (range.step > 0) message += QStringLiteral(" (step %1)").arg(fixedDecimal(range.step / scale));
    }
    return message;
}
std::vector<double> sliderValues(const Setting& s) {
    if (s.presentation != Presentation::Gain || s.ranges.empty()) return {};
    std::vector<double> values;
    for (const auto& r : s.ranges) {
        if (!std::isfinite(r.minimum) || !std::isfinite(r.maximum) || r.maximum < r.minimum) return {};
        if (r.minimum == r.maximum) { values.push_back(r.minimum); continue; }
        // A step of zero means that no step was advertised. 0.1 dB is a UI
        // resolution only; the driver may quantize and its read-back wins.
        const double step = r.step > 0 ? r.step : 0.1;
        const double count = std::floor((r.maximum - r.minimum) / step + 1e-8);
        if (!std::isfinite(count) || count > 10000.0) return {};
        for (int i = 0; i <= static_cast<int>(count); ++i) values.push_back(std::min(r.maximum, r.minimum + static_cast<double>(i) * step));
        if (r.step <= 0 && values.back() < r.maximum - 1e-8) values.push_back(r.maximum);
        if (values.size() > 10001) return {};
    }
    std::sort(values.begin(), values.end());
    values.erase(std::unique(values.begin(), values.end()), values.end());
    return values.size() > 1 ? values : std::vector<double>{};
}

}
MainWindow::MainWindow() {
    setWindowTitle(QStringLiteral("Quadrawave"));
#ifdef QUADRAWAVE_SIMULATION
    setWindowTitle(QStringLiteral("Quadrawave — Simulation (no hardware)"));
#endif
    resize(940, 680);
    auto* file = menuBar()->addMenu(tr("&File"));
    auto* quit = file->addAction(tr("&Quit"));
    connect(quit, &QAction::triggered, this, &QWidget::close);
    auto* central = new QWidget(this);
    auto* outer = new QVBoxLayout(central);
    auto* tuningGroup = new QGroupBox(tr("Tuning"), central);
    auto* tuningLayout = new QVBoxLayout(tuningGroup);
    auto* tuningRow = new QHBoxLayout;
    tuningRow->addWidget(new QLabel(tr("Receive frequency (MHz)"), tuningGroup));
    receiveFrequency_ = new QLineEdit(tuningGroup);
    receiveFrequency_->setObjectName(QStringLiteral("receiveFrequency"));
    receiveFrequency_->setAlignment(Qt::AlignRight);
    auto frequencyFont = receiveFrequency_->font(); frequencyFont.setPointSize(frequencyFont.pointSize() + 5); frequencyFont.setBold(true); receiveFrequency_->setFont(frequencyFont);
    auto* frequencyValidator = new QDoubleValidator(0.0, std::numeric_limits<double>::max(), 9, receiveFrequency_);
    frequencyValidator->setLocale(QLocale::c()); frequencyValidator->setNotation(QDoubleValidator::StandardNotation);
    receiveFrequency_->setValidator(frequencyValidator);
    tuningRow->addWidget(receiveFrequency_, 1);
    tune_ = new QPushButton(tr("Tune"), tuningGroup); tune_->setObjectName(QStringLiteral("tuneButton"));
    centerOnReceive_ = new QPushButton(tr("Center on RX"), tuningGroup); centerOnReceive_->setObjectName(QStringLiteral("centerOnReceiveButton"));
    tuningRow->addWidget(tune_); tuningRow->addWidget(centerOnReceive_);
    tuningLayout->addLayout(tuningRow);
    auto* freqStatus = new QHBoxLayout;
    freqStatus->addWidget(new QLabel(tr("IQ center"), tuningGroup));
    centerFrequency_ = new QLabel(tuningGroup); centerFrequency_->setObjectName(QStringLiteral("centerFrequency"));
    freqStatus->addWidget(centerFrequency_, 1);
    freqStatus->addWidget(new QLabel(tr("DSP offset"), tuningGroup));
    offset_ = new QLabel(tuningGroup); offset_->setObjectName(QStringLiteral("dspOffset"));
    freqStatus->addWidget(offset_, 1);
    tuningLayout->addLayout(freqStatus);
    tuningDetails_ = new QLabel(tuningGroup); tuningDetails_->setObjectName(QStringLiteral("tuningDetails")); tuningDetails_->setWordWrap(true);
    tuningLayout->addWidget(tuningDetails_);
    outer->addWidget(tuningGroup);
    connect(tune_, &QPushButton::clicked, this, &MainWindow::submitTuning);
    connect(receiveFrequency_, &QLineEdit::returnPressed, this, &MainWindow::submitTuning);
    connect(receiveFrequency_, &QLineEdit::textChanged, this, [this] { refreshControls(); });
    connect(centerOnReceive_, &QPushButton::clicked, this, [this] { send({Operation::CenterOnReceive, 0, {}, {}}); });
    // Keep the future spectrum/waterfall area in the central widget. Device
    // settings are an independent, non-modal dock (not a second receiver).
    mainError_ = new QLabel(central);
    mainError_->setObjectName(QStringLiteral("mainDeviceError"));
    mainError_->setWordWrap(true); mainError_->setTextFormat(Qt::PlainText);
    mainError_->setTextInteractionFlags(Qt::TextSelectableByMouse); mainError_->hide();
    outer->addWidget(mainError_);
    auto* display = new QLabel(tr("Spectrum and waterfall — not yet implemented"), central);
    display->setAlignment(Qt::AlignCenter);
    display->setWordWrap(true);
    outer->addWidget(display, 1);
    setCentralWidget(central);

    deviceDock_ = new QDockWidget(tr("Device settings"), this);
    deviceDock_->setObjectName(QStringLiteral("deviceSettingsDock"));
    deviceDock_->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    deviceDock_->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    auto* devicePanel = new QWidget(deviceDock_);
    auto* deviceLayout = new QVBoxLayout(devicePanel);
    devices_ = new QComboBox(devicePanel);
    devices_->setObjectName(QStringLiteral("deviceList"));
    devices_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    devices_->setMinimumContentsLength(16);
    deviceLayout->addWidget(devices_);
    auto* row = new QHBoxLayout;
    scan_ = new QPushButton(tr("Scan"), devicePanel); scan_->setObjectName(QStringLiteral("scanButton"));
    open_ = new QPushButton(tr("Open"), devicePanel); open_->setObjectName(QStringLiteral("openButton"));
    close_ = new QPushButton(tr("Close"), devicePanel); close_->setObjectName(QStringLiteral("closeButton"));
    row->addWidget(scan_); row->addWidget(open_); row->addWidget(close_);
    deviceLayout->addLayout(row);
    notice_ = new QLabel(devicePanel); notice_->setWordWrap(true); notice_->setTextFormat(Qt::PlainText); notice_->setTextInteractionFlags(Qt::TextSelectableByMouse); deviceLayout->addWidget(notice_);
    scroll_ = new QScrollArea(devicePanel); scroll_->setWidgetResizable(true); deviceLayout->addWidget(scroll_, 1);
    deviceDock_->setWidget(devicePanel);
    addDockWidget(Qt::RightDockWidgetArea, deviceDock_);
    resizeDocks({deviceDock_}, {400}, Qt::Horizontal);
    deviceDock_->hide(); // Hiding or closing the dock NEVER closes the receiver.
    auto* settingsAction = deviceDock_->toggleViewAction();
    settingsAction->setObjectName(QStringLiteral("deviceSettingsAction"));
    settingsAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+D")));
    settingsAction->setIcon(QIcon::fromTheme(QStringLiteral("preferences-system")));
    settingsAction->setToolTip(tr("Show or hide device settings (Ctrl+D)"));
    menuBar()->addMenu(tr("&Device"))->addAction(settingsAction);
    auto* toolbar = addToolBar(tr("Device"));
    toolbar->setObjectName(QStringLiteral("deviceToolBar"));
    toolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolbar->addAction(settingsAction);
    deviceStatus_ = new QLabel(tr("No receiver open"), this);
    deviceStatus_->setObjectName(QStringLiteral("deviceConnectionStatus"));
    deviceStatus_->setTextFormat(Qt::PlainText);
    statusBar()->addPermanentWidget(deviceStatus_, 1);
    connect(scan_, &QPushButton::clicked, this, [this] { send({Operation::Scan, 0, {}, {}}); });
    connect(open_, &QPushButton::clicked, this, [this] { if (devices_->currentIndex() >= 0) send({Operation::Open, static_cast<std::size_t>(devices_->currentIndex()), {}, {}}); });
    connect(close_, &QPushButton::clicked, this, [this] { send({Operation::Close, 0, {}, {}}); });
    connect(devices_, &QComboBox::currentIndexChanged, this, [this] { refreshControls(); });
    worker_ = std::make_unique<DeviceWorker>([this](Reply reply) {
        // Queue a copyable value to the GUI event loop; never access widgets here.
        QMetaObject::invokeMethod(this, [this, reply = std::move(reply)]() mutable { receive(std::move(reply)); }, Qt::QueuedConnection);
    });
    renderSettings(std::nullopt);
    renderTuning(std::nullopt);
    notice_->setText(tr("Select Scan to discover available receivers. No IQ stream is started."));
    refreshControls();
    statusBar()->showMessage(tr("Ready"));
}
MainWindow::~MainWindow() { worker_.reset(); }
void MainWindow::send(Command command) {
    if (busy_) return;
    busy_ = true; refreshControls();
    mainError_->hide();
    statusBar()->showMessage(tr("Working…"));
    worker_->submit(std::move(command));
}
void MainWindow::refreshControls() {
    scan_->setEnabled(!busy_ && !opened_);
    devices_->setEnabled(!busy_ && !opened_);
    open_->setEnabled(!busy_ && !opened_ && devices_->currentIndex() >= 0);
    close_->setEnabled(!busy_ && opened_);
    if (scroll_->widget()) scroll_->widget()->setEnabled(!busy_);
    const bool tuneAvailable = opened_ && !busy_ && tuningState_ && (tuningState_->centerHz || tuningState_->centerTunable);
    receiveFrequency_->setEnabled(tuneAvailable);
    tune_->setEnabled(tuneAvailable && receiveFrequency_->hasAcceptableInput());
    centerOnReceive_->setEnabled(tuneAvailable && tuningState_->centerTunable && tuningState_->receiveHz && tuningState_->centerHz && *tuningState_->receiveHz != *tuningState_->centerHz);
}
void MainWindow::submitTuning() {
    if (!tune_->isEnabled()) return;
    bool ok = false;
    const double hz = QLocale::c().toDouble(receiveFrequency_->text(), &ok) * 1e6;
    if (!ok || !std::isfinite(hz)) return;
    send({Operation::Tune, 0, {}, {}, std::round(hz * 1000.0) / 1000.0});
}
void MainWindow::renderTuning(const std::optional<TuningState>& state) {
    tuningState_ = state;
    receiveFrequency_->setText(state && state->receiveHz ? fixedDecimal(*state->receiveHz / 1e6) : QString{});
    centerFrequency_->setText(state && state->centerHz ? fixedDecimal(*state->centerHz / 1e6) + QStringLiteral(" MHz") : QStringLiteral("—"));
    if (state && state->offsetHz) {
        const auto value = *state->offsetHz / 1000.0;
        offset_->setText((value > 0 ? QStringLiteral("+") : QString{}) + fixedDecimal(value) + QStringLiteral(" kHz"));
    } else offset_->setText(QStringLiteral("—"));
    if (!state) { tuningDetails_->setText(tr("Open a receiver to tune.")); return; }
    QString details = state->centerTunable ? tr("Tunable IQ center") : tr("Fixed or unreported tuning range");
    if (state->centerHz && state->usableHalfWidthHz) {
        details += tr(" · Estimated usable IQ band: %1 – %2 MHz").arg(fixedDecimal((*state->centerHz - *state->usableHalfWidthHz) / 1e6), fixedDecimal((*state->centerHz + *state->usableHalfWidthHz) / 1e6));
    } else details += tr(" · IQ band unknown");
    switch (state->action) {
    case TuningAction::InBand: details += tr(" · In-band tuning (no device retune)"); break;
    case TuningAction::Retuned: details += tr(" · Device retuned"); break;
    case TuningAction::Synchronized: break;
    }
    details += tr(" · DSP offset planned; streaming not active");
    tuningDetails_->setText(details);
}
void MainWindow::receive(Reply reply) {
    const int selected = devices_->currentIndex();
    devices_->clear();
    for (const auto& device : reply.devices) devices_->addItem(q(device.label));
    if (selected >= 0 && selected < devices_->count()) devices_->setCurrentIndex(selected);
    opened_ = reply.device.has_value();
    renderSettings(reply.device);
    renderTuning(reply.tuning);
    busy_ = false; refreshControls();
    QString message;
    if (!reply.error.empty()) message = tr("Error: %1").arg(q(reply.error));
    if (opened_) {
        if (!message.isEmpty()) message += '\n';
        message += tr("Open: %1. Settings are read from the driver; use Apply to change each setting.").arg(q(reply.device->deviceName));
        for (const auto& warning : reply.device->warnings) message += '\n' + q(warning);
    } else if (message.isEmpty()) {
        message = reply.devices.empty() ? tr("No receivers found. Check installed SoapySDR modules and device access.") : tr("Select a receiver and click Open.");
    }
    notice_->setText(message);
    // Device errors and connection state remain visible when the dock is hidden.
    mainError_->setText(reply.error.empty() ? QString{} : tr("Device error: %1").arg(q(reply.error)));
    mainError_->setVisible(!reply.error.empty());
    QString connection = opened_ ? q(reply.device->deviceName) : tr("No receiver open");
    if (opened_ && reply.device->tuning.sampleRateHz && std::isfinite(*reply.device->tuning.sampleRateHz) && *reply.device->tuning.sampleRateHz > 0) {
        connection += QStringLiteral(" · ") + fixedDecimal(*reply.device->tuning.sampleRateHz / 1e6) + QStringLiteral(" MS/s");
    }
    deviceStatus_->setText(connection);
    statusBar()->showMessage(reply.error.empty() ? tr("Ready — IQ streaming not implemented") : tr("Device operation failed"));
}
void MainWindow::renderSettings(const std::optional<Snapshot>& snapshot) {
    delete scroll_->takeWidget();
    auto* content = new QWidget;
    auto* layout = new QVBoxLayout(content);
    if (!snapshot) {
        auto* empty = new QLabel(tr("No receiver open"), content); empty->setAlignment(Qt::AlignCenter); layout->addWidget(empty, 1);
    } else {
        auto* channelRow = new QHBoxLayout;
        channelRow->addWidget(new QLabel(tr("RX channel"), content));
        auto* channel = new QComboBox(content); channel->setObjectName(QStringLiteral("channelSelector"));
        for (std::size_t i = 0; i < snapshot->channelCount; ++i) channel->addItem(QString::number(static_cast<qulonglong>(i)));
        channel->setCurrentIndex(static_cast<int>(snapshot->channel));
        channelRow->addWidget(channel, 1); layout->addLayout(channelRow);
        connect(channel, &QComboBox::activated, this, [this](int i) { if (i >= 0) send({Operation::SelectChannel, static_cast<std::size_t>(i), {}, {}}); });
        std::map<std::string, QFormLayout*> groups;
        for (const auto& setting : snapshot->settings) {
            auto it = groups.find(setting.group);
            if (it == groups.end()) {
                auto* group = new QGroupBox(q(setting.group), content);
                auto* form = new QFormLayout(group); form->setRowWrapPolicy(QFormLayout::WrapLongRows); layout->addWidget(group);
                it = groups.emplace(setting.group, form).first;
            }
            auto* wrapper = new QWidget(content);
            auto* field = new QHBoxLayout(wrapper); field->setContentsMargins(0, 0, 0, 0);
            std::function<std::string()> getValue;
            auto* apply = new QPushButton(tr("Apply"), wrapper);
            apply->setObjectName(QStringLiteral("apply:") + q(setting.id));
            auto sliderOptions = sliderValues(setting);
            if (!sliderOptions.empty()) {
                auto values = std::make_shared<const std::vector<double>>(std::move(sliderOptions));
                auto selected = std::make_shared<std::string>(setting.value);
                auto* slider = new QSlider(Qt::Horizontal, wrapper);
                slider->setObjectName(q(setting.id));
                slider->setRange(0, static_cast<int>(values->size() - 1));
                bool currentOk = false;
                const double current = QLocale::c().toDouble(q(setting.value), &currentOk);
                const auto nearest = std::min_element(values->begin(), values->end(), [current](double a, double b) { return std::abs(a - current) < std::abs(b - current); });
                slider->setValue(static_cast<int>(std::distance(values->begin(), nearest)));
                auto* valueLabel = new QLabel(displayValue(setting.value, setting) + QStringLiteral(" dB"), wrapper);
                valueLabel->setObjectName(QStringLiteral("value:") + q(setting.id));
                valueLabel->setMinimumWidth(88);
                valueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
                field->addWidget(slider, 1);
                field->addWidget(valueLabel);
                apply->setEnabled(currentOk && std::isfinite(current));
                connect(slider, &QSlider::valueChanged, wrapper, [values, selected, valueLabel, apply](int index) {
                    const double v = values->at(static_cast<std::size_t>(index));
                    // The visible decimal is also the submitted value (no spurious FP tails).
                    const auto text = fixedDecimal(v);
                    *selected = text.toStdString();
                    valueLabel->setText(text + QStringLiteral(" dB"));
                    apply->setEnabled(true);
                });
                getValue = [selected] { return *selected; };
            } else if (setting.type == SettingType::Boolean && (setting.value == "true" || setting.value == "false" || setting.value == "1" || setting.value == "0")) {
                auto* checkbox = new QCheckBox(wrapper); checkbox->setObjectName(q(setting.id));
                checkbox->setChecked(setting.value == "true" || setting.value == "1");
                field->addWidget(checkbox, 1);
                getValue = [checkbox] { return checkbox->isChecked() ? "true" : "false"; };
            } else if (setting.type == SettingType::Choice || setting.type == SettingType::Boolean || (setting.presentation == Presentation::SampleRate && !setting.choices.empty())) {
                auto* combo = new QComboBox(wrapper); combo->setObjectName(q(setting.id));
                const bool custom = setting.presentation == Presentation::SampleRate && setting.type == SettingType::Real;
                const bool scaled = displayScale(setting) != 1.0;
                if (setting.type == SettingType::Boolean) {
                    combo->addItem(tr("Off"), QStringLiteral("false")); combo->addItem(tr("On"), QStringLiteral("true"));
                } else for (const auto& c : setting.choices) combo->addItem(scaled ? displayValue(c.value, setting) : q(c.label.empty() ? c.value : c.label), q(c.value));
                int current = combo->findData(q(setting.value));
                if (current < 0 && scaled) {
                    // Different string representations of the same number should match.
                    bool ok = false;
                    const double currentNumber = QLocale::c().toDouble(q(setting.value), &ok);
                    if (ok) for (int i = 0; i < combo->count(); ++i) {
                        bool optionOk = false;
                        const double option = QLocale::c().toDouble(combo->itemData(i).toString(), &optionOk);
                        if (optionOk && option == currentNumber) { current = i; break; }
                    }
                }
                if (custom) {
                    combo->setEditable(true);
                    combo->setInsertPolicy(QComboBox::NoInsert);
                    auto* validator = new QDoubleValidator(0.0, std::numeric_limits<double>::max(), 9, combo);
                    validator->setLocale(QLocale::c()); validator->setNotation(QDoubleValidator::StandardNotation);
                    combo->setValidator(validator);
                    if (current < 0) { combo->setCurrentIndex(-1); combo->setEditText(displayValue(setting.value, setting)); }
                    else combo->setCurrentIndex(current);
                } else if (current < 0) {
                    combo->insertItem(0, tr("Current: %1 (select a supported value)").arg(scaled ? displayValue(setting.value, setting) : q(setting.value)));
                    combo->setCurrentIndex(0);
                } else combo->setCurrentIndex(current);
                field->addWidget(combo, 1);
                getValue = [combo, custom, setting] {
                    const int index = combo->currentIndex();
                    if (index >= 0 && combo->currentText() == combo->itemText(index) && combo->currentData().isValid()) return combo->currentData().toString().toStdString();
                    return custom ? rawValue(combo->currentText(), displayScale(setting)) : std::string{};
                };
                auto update = [combo, apply, custom, getValue] { apply->setEnabled(custom ? combo->lineEdit()->hasAcceptableInput() && !getValue().empty() : combo->currentData().isValid()); };
                connect(combo, &QComboBox::currentIndexChanged, wrapper, update);
                if (custom) connect(combo, &QComboBox::editTextChanged, wrapper, update);
                update();
            } else {
                const bool scaled = displayScale(setting) != 1.0;
                const auto initial = scaled ? displayValue(setting.value, setting) : q(setting.value);
                auto* edit = new QLineEdit(initial, wrapper); edit->setObjectName(q(setting.id)); field->addWidget(edit, 1);
                if (scaled) {
                    auto* validator = new QDoubleValidator(-std::numeric_limits<double>::max(), std::numeric_limits<double>::max(), 9, edit);
                    validator->setLocale(QLocale::c()); validator->setNotation(QDoubleValidator::StandardNotation);
                    edit->setValidator(validator);
                    auto update = [edit, apply, setting] { apply->setEnabled(edit->hasAcceptableInput() && !rawValue(edit->text(), displayScale(setting)).empty()); };
                    connect(edit, &QLineEdit::textChanged, wrapper, update); update();
                }
                getValue = [edit, setting, initial, scaled] {
                    if (!scaled) return edit->text().toStdString();
                    if (edit->text() == initial) return setting.value; // Preserve the exact read-back if untouched.
                    return rawValue(edit->text(), displayScale(setting));
                };
            }
            field->addWidget(apply);
            connect(apply, &QPushButton::clicked, this, [this, id = setting.id, getValue] { send({Operation::Write, 0, id, getValue()}); });
            wrapper->setToolTip(description(setting));
            const auto units = displayUnits(setting);
            it->second->addRow(q(setting.label) + (units.isEmpty() ? QString{} : QStringLiteral(" (%1)").arg(units)), wrapper);
        }
        layout->addStretch(1);
    }
    scroll_->setWidget(content);
}
}
