#include "../gui/window.hpp"
#include <QTemporaryDir>
#include <chrono>
#include <cstdio>

namespace {
bool run_dialogs(Window& window,bool cancel) {
    bool entered_reference=false,finished=false;
    QTimer answer;
    QObject::connect(&answer,&QTimer::timeout,&window,[&]{
        auto* modal=QApplication::activeModalWidget();
        if(auto* level=qobject_cast<QInputDialog*>(modal)){
            entered_reference=true;
            level->setDoubleValue(cancel ? -65. : -75.);
            level->accept();
        } else if(auto* progress=qobject_cast<QProgressDialog*>(modal); progress && cancel) {
            finished=true;
            progress->findChild<QPushButton*>()->click();
        } else if(auto* result=qobject_cast<QMessageBox*>(modal)){
            finished=!cancel && result->icon()==QMessageBox::Information;
            if(!finished) std::fprintf(stderr,"%s\n",qPrintable(result->text()));
            result->accept();
        }
    });
    answer.start(20);
    auto* button=window.findChild<QPushButton*>("calibratePower");
    if(!button || !button->isEnabled()) return false;
    button->click();
    return entered_reference && finished;
}

bool displays_offset(dmr::Session& session,std::optional<double> expected) {
    using namespace std::chrono;
    const auto end=steady_clock::now()+seconds(3);
    do {
        auto frame=session.snapshot();
        if(frame && frame->has_spectrum && frame->power_calibration_offset_db==expected) return true;
        std::this_thread::sleep_for(milliseconds(20));
    } while(session.running() && steady_clock::now()<end);
    return false;
}
}

int main(int argc,char** argv) {
    QTemporaryDir config;
    if(!config.isValid()) return 1;
    qputenv("XDG_CONFIG_HOME",config.path().toUtf8());
    QApplication app(argc,argv);
    QSettings settings(ReceiverConfig::configPath(),QSettings::IniFormat);
    settings.setValue("gui/if_gain_total_db",30);
    settings.sync();
    Window window(QString{});
    window.show();
    if(!run_dialogs(window,true) || !settings.allKeys().filter("power_calibration/").isEmpty())
        return 1;
    if(!run_dialogs(window,false)) return 1;
    settings.sync();

    dmr::InputProfile input;
    input.live=input.cu8=true;
    input.rate=input.rtl.rate;
    input.rtl.channel=438312500;
    input.rtl.if_db=30;
    settings.beginGroup("power_calibration");
    for(const auto& key:settings.childKeys())
        input.power_offsets.emplace(key.toStdString(),settings.value(key).toDouble());
    settings.endGroup();
    const double expected=-75.-20*std::log10(.125);
    if(input.power_offsets.size()!=1 || std::abs(input.power_offsets.begin()->second-expected)>.2){
        std::fprintf(stderr,"Unexpected RF sweep result. Saved %zu gains.\n",input.power_offsets.size());
        return 1;
    }

    const auto offset=input.power_offsets.begin()->second;
    dmr::Session session;
    session.start(input);
    if(!displays_offset(session,offset)) return 2;
    session.if_gain=21;
    if(!displays_offset(session,{})) return 3;
    session.if_gain=30;
    if(!displays_offset(session,offset)) return 4;
    session.rf_gain=250;
    if(!displays_offset(session,{})) return 5;
    session.rf_gain=192;
    if(!displays_offset(session,offset)) return 6;
    session.bandwidth=input.bandwidth+500;
    if(!displays_offset(session,{})) return 7;
    session.bandwidth=input.bandwidth;
    if(!displays_offset(session,offset)) return 8;
    session.frequency=input.rtl.channel+12500;
    if(!displays_offset(session,{})) return 9;
    return 0;
}
