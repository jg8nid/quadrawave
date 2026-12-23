#include "device_setting_policy.hpp"
#include "test_support.hpp"
#include <QCoreApplication>
#include <QFile>
#include <QDir>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <iostream>
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    if(argc==2 && std::string_view(argv[1])=="--path") {std::cout<<qw::DeviceSettingPolicy::defaultPath().toStdString()<<'\n';return 0;}
    QTemporaryDir dir;check(dir.isValid(),"Cannot create temp directory");
    QFile file(dir.filePath("policy.json"));check(file.open(QIODevice::WriteOnly),"Cannot write policy");
    file.write(R"({"schema_version":1,"drivers":{"example":{"device":{"gain":{"type":"real","live_change":true}}}}})");file.close();
    const auto policy=qw::DeviceSettingPolicy::load(file.fileName());check(policy.warning().empty(),"Valid policy rejected");
    check(policy.changePolicy("example","gain",false,qw::SettingType::Real)==qw::ChangePolicy::Live,"Live policy not applied");
    check(policy.changePolicy("example","gain",true,qw::SettingType::Real)==qw::ChangePolicy::StoppedOnly,"Wrong scope allowed live change");
    check(policy.changePolicy("example","gain",false,qw::SettingType::Integer)==qw::ChangePolicy::StoppedOnly,"Wrong type allowed live change");
    const auto missing=qw::DeviceSettingPolicy::load(dir.filePath("missing"));check(!missing.warning().empty(),"Missing policy warning absent");
    const auto user=dir.filePath("user.json"),installed=dir.filePath("installed.json"),development=dir.filePath("development.json");
    const auto select=[&]{return qw::DeviceSettingPolicy::resolvePath(user,installed,development);};
    check(select()==installed,"Missing policy should report the installed path");
    check(QFile::copy(file.fileName(),development),"Cannot create development policy");check(select()==development,"Development policy not selected");
    check(QFile::copy(file.fileName(),installed),"Cannot create installed policy");check(select()==installed,"Installed policy should take precedence");
    QFile overrideFile(user);check(overrideFile.open(QIODevice::WriteOnly),"Cannot create user override");overrideFile.write("invalid JSON");overrideFile.close();
    check(select()==user,"User override should take precedence");
    const auto invalid=qw::DeviceSettingPolicy::load(select());check(!invalid.warning().empty(),"Invalid override should report an error");
    check(invalid.changePolicy("example","gain",false,qw::SettingType::Real)==qw::ChangePolicy::StoppedOnly,"Invalid override must fail closed");
#ifndef Q_OS_WIN
    const auto previous=qgetenv("XDG_CONFIG_HOME");const bool wasSet=qEnvironmentVariableIsSet("XDG_CONFIG_HOME");
    qputenv("XDG_CONFIG_HOME",dir.path().toUtf8());check(QDir().mkpath(dir.filePath("Quadrawave")),"Cannot create user config directory");
    const auto defaultUser=dir.filePath("Quadrawave/device-settings.json");check(QFile::copy(file.fileName(),defaultUser),"Cannot create default override");
    check(qw::DeviceSettingPolicy::defaultPath()==defaultUser,"XDG user override not selected");
    if(wasSet)qputenv("XDG_CONFIG_HOME",previous);else qunsetenv("XDG_CONFIG_HOME");
#endif
}
