// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"
#include "demod_bandwidth.hpp"
#include <QAction>
#include <QInputDialog>
#include <QLabel>
#include <QMenuBar>
#include <QMenu>
#include <QSettings>
#include <QSpinBox>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QTimer>
#include <QComboBox>
#include <QSlider>
#include <cmath>
#include <algorithm>
#include <limits>

namespace qw {
namespace {
RigResponse error(int code) { return {code,{},{}}; }
RigResponse value(const QString& label,const QString& v) { return {0,{{label,v}}, {}}; }
QString number(double v) { return QString::number(v,'g',15); }
QString modeName(DemodMode mode) {
    switch(mode) {
    case DemodMode::AM: case DemodMode::ECSS: return "AM";
    case DemodMode::USB: return "USB";
    case DemodMode::LSB: return "LSB";
    case DemodMode::NBFM: return "FM";
    case DemodMode::CW: return "CW";
    default: return "WFM";
    }
}
std::optional<DemodMode> modeFor(const QString& name,DemodMode current) {
    if(name=="AM") return current==DemodMode::ECSS?current:DemodMode::AM;
    if(name=="USB") return DemodMode::USB;
    if(name=="LSB") return DemodMode::LSB;
    if(name=="CW") return DemodMode::CW;
    if(name=="FM" || name=="NFM") return DemodMode::NBFM;
    if(name=="WFM") return isFm(current)?current:DemodMode::BroadcastFmMono;
    return {};
}
int defaultWidth(DemodMode mode) {
    if(mode==DemodMode::CW) return 500;
    if(isFm(mode)) return defaultWfmBandwidthHz;
    if(isSsb(mode)) return defaultSsbBandwidthHz;
    if(mode==DemodMode::NBFM) return 12500;
    return defaultAmBandwidthHz;
}
}
QString rigFilterRows() {
    QString rows;
    for(const auto& [mask,mode]:std::initializer_list<std::pair<const char*,DemodMode>>{
            {"0x1",DemodMode::AM},{"0x2",DemodMode::CW},{"0xc",DemodMode::USB},
            {"0x20",DemodMode::NBFM},{"0x40",DemodMode::BroadcastFmMono}}) {
        const auto [low,high]=demodBandwidthRange(mode);
        const int lowCut=isSsb(mode)?static_cast<int>(ssbLowCutHz):0;
        for(const auto width:{defaultWidth(mode)+lowCut,low+lowCut,high+lowCut})
            rows+=QLatin1String(mask)+QStringLiteral(" ")+QString::number(width)+QLatin1Char('\n');
    }
    return rows;
}
std::optional<RigResponse> MainWindow::rigRequest(const RigRequest& req) {
    const auto& cmd=req.command;
    auto args=req.args;
    // NET rigctl may explicitly prepend the VFO to commands.
    if(!args.isEmpty() && (args.first()=="VFOA" || args.first()=="Main" || args.first()=="currVFO") &&
       cmd!="set_vfo") args.removeFirst();
    const auto setting=[this](const char* id)->const Setting* {
        if(deviceSnapshot_) for(const auto& s:deviceSnapshot_->settings) if(s.id==id) return &s;
        return nullptr;
    };
    const auto gain=setting("gain"), agc=setting("agc");
    double minGain=0,maxGain=0;
    if(gain && !gain->ranges.empty()) {
        minGain=gain->ranges.front().minimum; maxGain=gain->ranges.front().maximum;
        for(const auto& range:gain->ranges) { minGain=std::min(minGain,range.minimum); maxGain=std::max(maxGain,range.maximum); }
    }
    const bool hasRf=gain && std::isfinite(minGain) && std::isfinite(maxGain) && maxGain>minGain;
    QStringList levels{"AF","SQL"};
    if(hasRf) levels<<"RF";
    if(agc) levels<<"AGC";
    // Legacy NET rigctl discovery: Hamlib wire masks (NOT internal enum values).
    // Version 0: RX/TX ranges, tuning steps, filters, RIT/XIT/IF limits,
    // announce, preamp/attenuator lists, then six get/set capability masks.
    if(cmd=="dump_state") {
        QString raw="0\n2\n0\n";
        if(deviceSnapshot_) for(const auto& range:deviceSnapshot_->tuning.centerRanges)
            raw+=number(range.minimum)+" "+number(range.maximum)+" 0x6f -1 -1 0x1 0x1\n";
        raw+="0 0 0 0 0 0 0\n0 0 0 0 0 0 0\n0x6f 1\n0 0\n";
        raw+=rigFilterRows();
        raw+="0 0\n0\n0\n0\n0\n0\n0\n";
        const unsigned mask=0x28u|(hasRf?0x10u:0u)|(agc?0x20000u:0u);
        const QString hex=QStringLiteral("0x")+QString::number(mask,16);
        raw+="0\n0\n"+hex+"\n"+hex+"\n0\n0\n";
        return RigResponse{0,{},raw};
    }
    if(cmd=="dump_caps") return RigResponse{0,{},QStringLiteral("Model name: Quadrawave\nModes: AM USB LSB CW FM WFM\nGet level: ")+levels.join(' ')+"\nSet level: "+levels.join(' ')+"\n"};
    if(cmd=="get_lock_mode") {
        // This command has an explicit terminal status even in the standard
        // protocol (NET rigctl reads a second line before issuing set_mode).
        if(req.separator.isNull()) return RigResponse{0,{},QStringLiteral("0\nRPRT 0\n")};
        return value("Lock Mode","0");
    }
    if(cmd=="get_powerstat") return value("Power Status",opened_?"1":"0");
    if(cmd=="get_info") return value("Info","Quadrawave RX");
    if(cmd=="chk_vfo") return value("ChkVFO","0");
    if(cmd=="get_vfo") return value("VFO","VFOA");
    if(cmd=="get_vfo_list") return value("VFO","VFOA");
    if(cmd=="set_vfo") return error(args.size()==1 && (args[0]=="VFOA"||args[0]=="Main"||args[0]=="currVFO")?0:-1);
    if(cmd=="get_ptt") return value("PTT","0");
    if(cmd=="set_ptt") return error(args.size()==1 && args[0]=="0"?0:-4);
    if(cmd=="get_split_vfo") return RigResponse{0,{{"Split","0"},{"TX VFO","VFOA"}},{}};
    if(cmd=="set_split_vfo") return error(!args.isEmpty() && args[0]=="0"?0:-4);
    if(cmd=="get_rit") return value("RIT","0");
    if(cmd=="get_xit") return value("XIT","0");
    if((cmd=="get_level"||cmd=="set_level") && args==QStringList{"?"}) {
        QString raw=levels.join(' ')+"\n";
        if(cmd=="set_level" && req.separator.isNull()) raw+="RPRT 0\n";
        return RigResponse{0,{},raw};
    }
    if(cmd=="set_mode" && args==QStringList{"?"}) return RigResponse{0,{},QStringLiteral("AM USB LSB CW FM WFM\nRPRT 0\n")};
    if(busy_) return error(-9);
    if(cmd=="get_freq") {
        if(!args.empty()) return error(-1);
        if(!tuningState_ || !tuningState_->receiveHz) return error(-11);
        return value("Frequency",number(*tuningState_->receiveHz));
    }
    if(cmd=="set_freq") {
        if(args.size()!=1) return error(-1);
        bool ok=false; const double hz=args[0].toDouble(&ok);
        if(!ok||!std::isfinite(hz)||hz<0) return error(-1);
        if(!opened_) return error(-11);
        send({Operation::Tune,0,{},{},hz}); return {};
    }
    if(cmd=="get_mode") {
        if(!args.empty()) return error(-1);
        const int width=amBandwidth_->currentData().toInt();
        const int reported=isSsb(configuredMode_)?ssbLowCut_->value()+width:width;
        return RigResponse{0,{{"Mode",modeName(configuredMode_)},{"Passband",QString::number(reported)}},{}};
    }
    if(cmd=="set_mode") {
        if(args.size()!=2) return error(-1);
        const auto mode=modeFor(args[0],configuredMode_);
        bool ok=false;const int requested=args[1].toInt(&ok);
        if(!mode || !ok) return error(-1);
        const auto [lo,hi]=demodBandwidthRange(*mode);
        const int currentWidth=amBandwidth_->currentData().toInt();
        const bool resetSsbLowCut=isSsb(*mode) && requested>=0;
        const int lowCut=resetSsbLowCut?ssbLowCut_->minimum():ssbLowCut_->value();
        int bandwidth=requested;
        if(requested==0) bandwidth=defaultWidth(*mode);
        else if(requested==-1) {
            // Hamlib's RIG_PASSBAND_NOCHANGE keeps the current usable width.
            bandwidth=currentWidth;
            if(bandwidth<lo || bandwidth>hi) {
                bandwidth=isFm(*mode)?lastFmBandwidth_:isSsb(*mode)?lastSsbBandwidth_:
                          *mode==DemodMode::NBFM?lastNbfmBandwidth_:*mode==DemodMode::ECSS?lastEcssBandwidth_:*mode==DemodMode::CW?lastCwBandwidth_:lastAmBandwidth_;
                if(bandwidth<lo || bandwidth>hi) bandwidth=defaultWidth(*mode);
            }
        } else if(resetSsbLowCut) bandwidth=requested-lowCut;
        if(bandwidth<lo || bandwidth>hi) return error(-1);
        if(*mode==configuredMode_ && bandwidth==currentWidth && (!resetSsbLowCut || ssbLowCut_->value()==lowCut)) return error(0);
        if(!demodRunning_) {
            if(resetSsbLowCut) {const QSignalBlocker block(ssbLowCut_);ssbLowCut_->setValue(lowCut);}
            selectDemod(*mode,bandwidth);return error(0);
        }
        if(*mode==configuredMode_) {
            Command change{Operation::SetDemodBandwidth,0,{},{}};
            change.bandwidthHz=bandwidth;change.ssbLowCut=lowCut;send(std::move(change));
        } else {
            auto change=demodCommand(*mode,bandwidth);change.ssbLowCut=lowCut;send(std::move(change));
        }
        return {};
    }
    if(cmd=="get_dcd") {
        const auto status=worker_->streamStatus().demod;
        if(!status.active||status.mode!=DemodMode::NBFM) return error(-11);
        return value("DCD",status.squelchOpen?"1":"0");
    }
    if(cmd=="get_level" || cmd=="set_level") {
        const bool set=cmd=="set_level";
        if(args.size()!=(set?2:1)) return error(-1);
        const auto level=args[0];
        if(!levels.contains(level)) return error(-11);
        double x=0;
        if(set) {
            bool ok=false; x=args[1].toDouble(&ok);
            if(!ok||!std::isfinite(x)) return error(-1);
            if(level=="AGC") { if(x!=0 && x!=6) return error(-1); }
            else if(x<0 || x>1) return error(-1);
        }
        if(level=="AF") {
            if(set) {
                volume_->setValue(x==0?volume_->minimum():std::max(-60,static_cast<int>(std::lround(20*std::log10(x)))));
                return error(0);
            }
            const int db=volume_->value();
            return value("Level Value",number(db==volume_->minimum()?0:std::pow(10.,db/20.)));
        }
        if(level=="SQL") {
            if(set) { squelch_->setValue(static_cast<int>(std::lround(x*100))); return error(0); }
            return value("Level Value",number(squelch_->value()/100.));
        }
        if(level=="AGC") {
            if(set) { send({Operation::Write,0,"agc",x==0?"false":"true"}); return {}; }
            return value("Level Value",agc->value=="true" || agc->value=="1"?"6":"0");
        }
        if(level=="RF") {
            if(set) {
                const double target=minGain+x*(maxGain-minGain);
                double nearest=minGain, distance=std::numeric_limits<double>::infinity();
                for(const auto& range:gain->ranges) {
                    double candidate=std::clamp(target,range.minimum,range.maximum);
                    if(range.step>0) candidate=std::clamp(range.minimum+std::round((candidate-range.minimum)/range.step)*range.step,range.minimum,range.maximum);
                    if(std::abs(candidate-target)<distance) { nearest=candidate; distance=std::abs(candidate-target); }
                }
                send({Operation::Write,0,"gain",number(nearest).toStdString()}); return {};
            }
            bool ok=false; const double db=QString::fromStdString(gain->value).toDouble(&ok);
            return ok&&std::isfinite(db)?value("Level Value",number(std::clamp((db-minGain)/(maxGain-minGain),0.,1.))):error(-11);
        }
    }
    return error(-4);
}
void MainWindow::setupRigMenu() {
    auto* rigMenu=menuBar()->addMenu(tr("&Remote control"));
    auto* rigAction=rigMenu->addAction(tr("Enable Hamlib control (localhost)"));
    rigAction->setObjectName(QStringLiteral("rigControlAction"));
    rigAction->setCheckable(true);
    auto* rigPortAction=rigMenu->addAction(tr("Hamlib port: %1…").arg(QSettings().value(QStringLiteral("rigctl/port"),4532).toUInt()));
    rigPortAction->setObjectName(QStringLiteral("rigPortAction"));
    rigPortAction->setToolTip(tr("Stop Hamlib control before changing the listening port."));
    connect(rigPortAction,&QAction::triggered,this,[this,rigPortAction] {
        auto* dialog=new QInputDialog(this);
        dialog->setObjectName(QStringLiteral("rigPortDialog"));
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowModality(Qt::WindowModal);
        dialog->setWindowTitle(tr("Hamlib listening port"));
        dialog->setLabelText(tr("TCP port (localhost only)"));
        dialog->setInputMode(QInputDialog::IntInput);
        dialog->setIntRange(1,65535);
        dialog->setIntValue(std::clamp(QSettings().value(QStringLiteral("rigctl/port"),4532).toInt(),1,65535));
        connect(dialog,&QInputDialog::intValueSelected,this,[rigPortAction](int port) {
            QSettings().setValue(QStringLiteral("rigctl/port"),port);
            rigPortAction->setText(tr("Hamlib port: %1…").arg(port));
        });
        dialog->open();
    });
    connect(rigAction,&QAction::toggled,this,[this,rigAction,rigPortAction](bool enabled) {
        if(!enabled) { QSettings().setValue(QStringLiteral("rigctl/enabled"),false);rigControl_->stop(); rigPortAction->setEnabled(true); return; }
        QSettings settings;
        const auto port=settings.value(QStringLiteral("rigctl/port"),4532).toUInt();
        if(port>65535 || !rigControl_->start(static_cast<quint16>(port))) {
            const QSignalBlocker blocker(rigAction); rigAction->setChecked(false);
            mainError_->setText(tr("Hamlib control could not listen: %1").arg(rigControl_->errorString()));
            mainError_->show();
            rigPortAction->setEnabled(true);
        } else {
            QSettings().setValue(QStringLiteral("rigctl/enabled"),true);
            rigPortAction->setEnabled(false);
            mainError_->hide();
            statusBar()->showMessage(tr("Hamlib control: 127.0.0.1:%1").arg(rigControl_->port()));
        }
    });
    if(QSettings().value(QStringLiteral("rigctl/enabled"),false).toBool())
        QTimer::singleShot(0,this,[rigAction]{rigAction->setChecked(true);});
}

}
