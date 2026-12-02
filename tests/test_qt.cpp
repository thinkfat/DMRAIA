#include "../gui/window.hpp"
#include <QElapsedTimer>
#include <QPixmap>
#include <QThread>
#include <QTemporaryDir>
#include <cstdio>

int main(int argc,char** argv) {
    QTemporaryDir config;
    if(!config.isValid())return 1;
    qputenv("XDG_CONFIG_HOME",config.path().toUtf8());
    QApplication app(argc,argv);
    auto initial=ReceiverConfig::load();
    if(initial.rate!=256000 || initial.offset!=96000 || initial.ppm!=0)return 1;
    QSettings settings(config.filePath("dmr-analyzer/receiver.ini"),QSettings::IniFormat);
    settings.setValue("sdr/frequency_correction_ppm",-17);
    settings.setValue("sdr/sample_rate",1024000);
    settings.setValue("sdr/tuner_offset_hz",100000);
    settings.sync();
    auto edited=ReceiverConfig::load();
    if(edited.rate!=1024000 || edited.offset!=100000 || edited.ppm!=-17)return 1;
    if(argc!=2)return 2;
    Window window(QString::fromLocal8Bit(argv[1]));
    window.show();
    auto* state=window.findChild<QLabel*>("receptionState");
    auto* ts2=window.findChild<QLabel*>("ts2");
    auto* select=window.findChild<QComboBox*>("timeslot");
    auto* source=window.findChild<QComboBox*>("source");
    auto* device=window.findChild<QSpinBox*>("deviceIndex");
    auto* button=window.findChild<QPushButton*>("start");
    if(source->isEnabled() || device->isEnabled() || button->text()!="Stop")return 1;
    button->click();
    if(!source->isEnabled() || button->text()!="Start")return 1;
    button->click();
    QElapsedTimer t;t.start();
    bool switched=false,heard=false;
    while(t.elapsed()<32000) {
        app.processEvents();QThread::msleep(10);
        if(ts2->text().contains("2636678")) heard=true;
        if(heard && !switched){select->setCurrentIndex(1);switched=true;}
        if(state->text()=="End of file") {
            if(!switched || !ts2->text().contains("2636678") || window.grab().isNull())return 1;
            window.resize(680,520);
            const QSize savedSize=window.size();
            window.close();
            Window restored(QString{});
            restored.show();
            app.processEvents();
            return restored.size()==savedSize &&
                   restored.findChild<QComboBox*>("timeslot")->currentIndex()==1 &&
                   restored.findChild<QLineEdit*>("inputFile")->text()==QString::fromLocal8Bit(argv[1]) ? 0 : 1;
        }
    }
    std::fprintf(stderr,"Qt replay: %s\n",qPrintable(state->text()));
    return 1;
}
