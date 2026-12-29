// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"
#include "main_window_helpers.hpp"
#include "window_visibility_toggle.hpp"
#include "adaptive_flow_layout.hpp"
#include <QAction>
#include <QComboBox>
#include <QCheckBox>
#include <QDoubleValidator>
#include <QFormLayout>
#include <QGroupBox>
#include <QLineEdit>
#include <QLocale>
#include <QScrollBar>
#include <QSlider>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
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

} // namespace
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
    auto* row = new AdaptiveFlowLayout;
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
    auto* settingsAction = new QAction(tr("Device settings"),this);
    settingsAction->setObjectName(QStringLiteral("deviceSettingsAction"));
    new WindowVisibilityToggle(settingsAction,deviceDock_,QKeySequence(QStringLiteral("Ctrl+D")));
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
void MainWindow::renderSettings(const std::optional<Snapshot>& snapshot) {
    const int previousScroll = scroll_->verticalScrollBar()->value();
    stoppedOnlyControls_.clear();
    delete scroll_->takeWidget();
    auto* content = new QWidget;
    auto* layout = new QVBoxLayout(content);
    if (!snapshot) {
        auto* empty = new QLabel(tr("No receiver attached"), content); empty->setAlignment(Qt::AlignCenter); layout->addWidget(empty, 1);
    } else if(snapshot->playback) {
        auto* label=new QLabel(tr("SigMF playback receiver — read-only settings"),content);
        label->setWordWrap(true); layout->addWidget(label); layout->addStretch(1);
    } else {
        auto* channelRow = new QHBoxLayout;
        channelRow->addWidget(new QLabel(tr("RX channel"), content));
        auto* channel = new QComboBox(content); channel->setObjectName(QStringLiteral("channelSelector"));
        for (std::size_t i = 0; i < snapshot->channelCount; ++i) channel->addItem(QString::number(static_cast<qulonglong>(i)));
        channel->setCurrentIndex(static_cast<int>(snapshot->channel));
        stoppedOnlyControls_.push_back(channel);
        channelRow->addWidget(channel, 1); layout->addLayout(channelRow);
        connect(channel, &QComboBox::activated, this, [this](int i) { if (i >= 0) send({Operation::SelectChannel, static_cast<std::size_t>(i), {}, {}}); });
        std::map<std::string, QFormLayout*> groups;
        for (const auto& setting : snapshot->settings) {
            auto it = groups.find(setting.group);
            if (it == groups.end()) {
                auto* group = new QGroupBox(setting.group == "Application options" ? tr("Application options") : q(setting.group), content);
                auto* form = new QFormLayout(group); form->setRowWrapPolicy(QFormLayout::WrapLongRows); layout->addWidget(group);
                it = groups.emplace(setting.group, form).first;
            }
            auto* wrapper = new QWidget(content);
            wrapper->setProperty("settingReadOnly",!setting.editable);
            wrapper->setEnabled(setting.editable);
            if (setting.changePolicy == ChangePolicy::StoppedOnly) stoppedOnlyControls_.push_back(wrapper);
            auto* field = new QHBoxLayout(wrapper); field->setContentsMargins(0, 0, 0, 0);
            auto submit = [this, wrapper, setting](const std::string& value) {
                if (!wrapper->isEnabled() || busy_ || value == setting.value) return;
                send({Operation::Write, 0, setting.id, value});
            };
            auto sliderOptions = sliderValues(setting);
            const bool wideSlider = !sliderOptions.empty();
            if (wideSlider) {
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
                auto* debounce = new QTimer(wrapper);
                debounce->setSingleShot(true); debounce->setInterval(120);
                connect(debounce, &QTimer::timeout, wrapper, [slider, selected, submit] {
                    if (!slider->isSliderDown()) submit(*selected);
                });
                connect(slider, &QSlider::sliderReleased, wrapper, [debounce, selected, submit] {
                    debounce->stop(); submit(*selected);
                });
                connect(slider, &QSlider::valueChanged, wrapper, [values, selected, valueLabel, debounce, slider](int index) {
                    const double v = values->at(static_cast<std::size_t>(index));
                    // The visible decimal is also the submitted value (no spurious FP tails).
                    const auto text = fixedDecimal(v);
                    *selected = text.toStdString();
                    valueLabel->setText(text + QStringLiteral(" dB"));
                    if (!slider->isSliderDown()) debounce->start();
                });

            } else if (setting.type == SettingType::Boolean && (setting.value == "true" || setting.value == "false" || setting.value == "1" || setting.value == "0")) {
                auto* checkbox = new QCheckBox(wrapper); checkbox->setObjectName(q(setting.id));
                checkbox->setChecked(setting.value == "true" || setting.value == "1");
                field->addWidget(checkbox, 1);
                connect(checkbox, &QCheckBox::toggled, wrapper, [submit](bool checked) { submit(checked ? "true" : "false"); });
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
                auto getValue = [combo, custom, setting] {
                    const int index = combo->currentIndex();
                    if (index >= 0 && combo->currentText() == combo->itemText(index) && combo->currentData().isValid()) return combo->currentData().toString().toStdString();
                    return custom ? rawValue(combo->currentText(), displayScale(setting)) : std::string{};
                };
                auto commit = [combo, custom, getValue, submit] {
                    if(custom && !combo->lineEdit()->hasAcceptableInput()) return;
                    const auto value=getValue();
                    if(!value.empty()) submit(value);
                };
                connect(combo, &QComboBox::activated, wrapper, commit);
                if(custom) connect(combo->lineEdit(), &QLineEdit::editingFinished, wrapper, commit);
            } else {
                const bool scaled = displayScale(setting) != 1.0;
                const auto initial = scaled ? displayValue(setting.value, setting) : q(setting.value);
                auto* edit = new QLineEdit(initial, wrapper); edit->setObjectName(q(setting.id)); field->addWidget(edit, 1);
                if (scaled) {
                    auto* validator = new QDoubleValidator(-std::numeric_limits<double>::max(), std::numeric_limits<double>::max(), 9, edit);
                    validator->setLocale(QLocale::c()); validator->setNotation(QDoubleValidator::StandardNotation);
                    edit->setValidator(validator);
                }
                connect(edit, &QLineEdit::editingFinished, wrapper, [edit, setting, initial, scaled, submit] {
                    if(!edit->hasAcceptableInput() || edit->text()==initial) return;
                    const auto value=scaled ? rawValue(edit->text(), displayScale(setting)) : edit->text().toStdString();
                    if(!scaled || !value.empty()) submit(value);
                });
            }
            auto tooltip = description(setting);
            if (setting.id == "app:allowHfTuning")
                tooltip = tr("Allow RTL-SDR tuning below the driver-reported range. The device and driver must support HF reception.");
            if (setting.id == "app:autoDirectSampling")
                tooltip = tr("Use the selected direct-sampling input below the switch frequency and normal sampling at or above it. Verify the receiver's HF input wiring; V4 and V4Lc do not need this setting.");
            if (setting.id == "app:directSamplingThreshold")
                tooltip = tr("Below this receive frequency, use the selected direct-sampling input when automatic switching is enabled.");
            if (setting.id == "app:directSamplingInput")
                tooltip = tr("Choose the I or Q input connected to the receiver's HF path. RTL-SDR Blog V3 uses Q.");
            if (!setting.editable) tooltip=tr("Controlled by automatic direct sampling. Disable it to change this setting manually.");
            if (!tooltip.isEmpty()) tooltip += '\n';
            tooltip += setting.changePolicy == ChangePolicy::Live ? tr("Adjustable during IQ acquisition.") : tr("Automatically restarts IQ acquisition; unavailable while recording.");
            wrapper->setToolTip(tooltip);
            const auto units = displayUnits(setting);
            const auto label=(setting.id == "app:allowHfTuning" ? tr("Allow HF tuning below reported range") : setting.id=="app:autoDirectSampling" ? tr("Automatic direct sampling (SoapyRTLSDR)") : setting.id=="app:directSamplingThreshold" ? tr("Direct sampling switch frequency") : setting.id=="app:directSamplingInput" ? tr("Automatic direct sampling input") : q(setting.label)) + (units.isEmpty() ? QString{} : QStringLiteral(" (%1)").arg(units));
            if(wideSlider) { it->second->addRow(new QLabel(label,content)); it->second->addRow(wrapper); }
            else it->second->addRow(label,wrapper);
        }
        layout->addStretch(1);
    }
    scroll_->setWidget(content);
    scroll_->verticalScrollBar()->setValue(previousScroll);
}
}
