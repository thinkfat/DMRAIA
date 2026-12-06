#include "../gui/window.hpp"
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QPixmap>
#include <QScrollBar>
#include <QThread>
#include <QTemporaryDir>
#include <cstdio>

static bool plotMargins() {
    Plots plots(dmr::PlotScale{});
    plots.resize(646,486);
    const auto image=plots.grab().toImage();
    const auto pixel=[&](int x,int y){
        const auto scale=image.devicePixelRatio();
        return image.pixelColor(int((x+.5)*scale),int((y+.5)*scale));
    };
    for(int x:{0,326}){
        for(int y:{0,246}){
            const auto background=pixel(x+5,y+5);
            if(pixel(x+4,y+5)==background || pixel(x+5,y+4)==background ||
               pixel(x+315,y+5)==background || pixel(x+5,y+235)==background)
                return false;
        }
    }
    return true;
}

int main(int argc,char** argv) {
    QTemporaryDir config;
    if(!config.isValid())return 1;
    qputenv("XDG_CONFIG_HOME",config.path().toUtf8());
    QApplication app(argc,argv);
    QLocale::setDefault(QLocale(QLocale::German,QLocale::Germany));
    if(!plotMargins()) return 1;
    auto initial=ReceiverConfig::load();
    if(initial.rate!=256000 || initial.offset!=96000 || initial.ppm!=0)return 1;
    QSettings settings(config.filePath("dmr-analyzer/receiver.ini"),QSettings::IniFormat);
    settings.setValue("sdr/frequency_correction_ppm",-17);
    settings.setValue("sdr/sample_rate",1024000);
    settings.setValue("sdr/tuner_offset_hz",100000);
    // The reference recording has a noise floor above the live default trigger.
    settings.setValue("gui/threshold_dbfs",-42);
    settings.setValue("display/spectrum_bins",8192);
    settings.setValue("display/spectrum_window","blackman");
    settings.setValue("display/update_interval_ms",100);
    settings.sync();
    auto edited=ReceiverConfig::load();
    if(edited.rate!=1024000 || edited.offset!=100000 || edited.ppm!=-17)return 1;
    if(argc!=2)return 2;
    Window window(QString::fromLocal8Bit(argv[1]));
    window.show();
    auto* state=window.findChild<QLabel*>("receptionState");
    auto* sync=window.findChild<QLabel*>("syncStatus");
    auto* elapsed=window.findChild<QLabel*>("elapsedTime");
    auto* snr=window.findChild<QLabel*>("channelSnr");
    auto* gate=window.findChild<QSpinBox*>("triggerThreshold");
    auto* ts2=window.findChild<QLabel*>("ts2");
    auto* replayInfo=window.findChild<QGroupBox*>("receptionInfo");
    auto* tone=window.findChild<QLabel*>("lowerOuterTone");
    auto* upperTone=window.findChild<QLabel*>("upperOuterTone");
    auto* asymmetry=window.findChild<QLabel*>("pairAsymmetry");
    auto* select=window.findChild<QComboBox*>("timeslot");
    auto* source=window.findChild<QComboBox*>("source");
    auto* device=window.findChild<QToolButton*>("selectReceiver");
    auto* button=window.findChild<QPushButton*>("start");
    if(!device || source->isEnabled() || device->isEnabled() || button->text()!="Stop")return 1;
    if(!tone || !upperTone || !asymmetry || !sync || !elapsed || !snr || !gate ||
       !replayInfo || replayInfo->title()!="Replay information" ||
       ts2->parentWidget()!=replayInfo || !ts2->alignment().testFlag(Qt::AlignRight))return 1;
    button->click();
    if(!source->isEnabled() || button->text()!="Start")return 1;
    button->click();
    QElapsedTimer t;t.start();
    bool switched=false,heard=false;
    enum class ClockCheck {initial, measuring, interrupted, holding, resuming, verified};
    auto clockCheck=ClockCheck::initial;
    QElapsedTimer hold;
    QString heldTime,lastSnr=QStringLiteral("—");
    bool snrUpdatedAfterResume=false;
    const int threshold=gate->value();
    while(t.elapsed()<32000) {
        app.processEvents();QThread::msleep(10);
        const bool measuring=sync->text()=="Sync locked · measuring";
        const auto displayedSnr=snr->text();
        if(displayedSnr!=lastSnr){
            bool snrOk=false;
            window.locale().toDouble(displayedSnr,&snrOk);
            if(!measuring || !snrOk){
                std::fprintf(stderr,"Channel SNR changed without a valid measurement\n");
                return 1;
            }
            lastSnr=displayedSnr;
            if(clockCheck==ClockCheck::resuming || clockCheck==ClockCheck::verified)
                snrUpdatedAfterResume=true;
        }
        bool elapsedOk=false;
        const auto seconds=window.locale().toDouble(elapsed->text(),&elapsedOk);
        if(measuring && (clockCheck==ClockCheck::initial || clockCheck==ClockCheck::resuming)){
            if(!elapsedOk || seconds>.2)return 1;
            clockCheck=clockCheck==ClockCheck::initial ? ClockCheck::measuring : ClockCheck::verified;
        }
        if(measuring && clockCheck==ClockCheck::measuring && elapsedOk && seconds>=.4 &&
           lastSnr!=QStringLiteral("—")){
            gate->setValue(0);
            clockCheck=ClockCheck::interrupted;
        }
        if(!measuring && clockCheck==ClockCheck::interrupted){
            if(!elapsedOk || seconds<.4)return 1;
            heldTime=elapsed->text();
            hold.start();
            clockCheck=ClockCheck::holding;
        }
        if(clockCheck==ClockCheck::holding){
            if(measuring || elapsed->text()!=heldTime)return 1;
            if(hold.elapsed()>=350){
                gate->setValue(threshold);
                clockCheck=ClockCheck::resuming;
            }
        }
        if(ts2->text().contains("2636678")) heard=true;
        if(heard && !switched){select->setCurrentIndex(1);switched=true;}
        if(state->text()=="End of file") {
            if(clockCheck!=ClockCheck::verified || !snrUpdatedAfterResume || !switched ||
               !ts2->text().contains("2636678") ||
               window.grab().isNull())return 1;
            bool toneOk=false,upperToneOk=false,asymmetryOk=false;
            const auto toneValue=window.locale().toDouble(tone->text(),&toneOk);
            const auto upperToneValue=window.locale().toDouble(upperTone->text(),&upperToneOk);
            window.locale().toDouble(asymmetry->text(),&asymmetryOk);
            if(!toneOk || toneValue>=0 || !upperToneOk || upperToneValue<=0 ||
               tone->y()!=upperTone->y() || tone->x()>=upperTone->x() ||
               !asymmetryOk ||
               !tone->alignment().testFlag(Qt::AlignRight))return 1;
            auto* table=tone->parentWidget();
            const auto* tableLayout=qobject_cast<QGridLayout*>(table->layout());
            const auto* replayLayout=qobject_cast<QGridLayout*>(replayInfo->layout());
            const auto* sidebar=table->parentWidget();
            if(!tableLayout || !replayLayout || !sidebar || !sidebar->layout() ||
               tableLayout->contentsMargins()!=replayLayout->contentsMargins() ||
               tableLayout->horizontalSpacing()!=replayLayout->horizontalSpacing() ||
               tableLayout->verticalSpacing()!=replayLayout->verticalSpacing() ||
               replayLayout->columnStretch(0)!=1 || replayLayout->columnStretch(1)!=3)return 1;
            const int item=tableLayout->indexOf(asymmetry);
            if(item<0)return 1;
            int row,column,rowSpan,columnSpan;
            tableLayout->getItemPosition(item,&row,&column,&rowSpan,&columnSpan);
            const auto* labelItem=tableLayout->itemAtPosition(row,0);
            const auto* description=labelItem ? qobject_cast<QLabel*>(labelItem->widget()) : nullptr;
            if(!description)return 1;
            QLabel unbroken(QString(description->text()).remove(QChar::SoftHyphen));
            unbroken.setFont(description->font());
            unbroken.setWordWrap(true);
            if(description->minimumSizeHint().width()>=unbroken.minimumSizeHint().width())return 1;
            const auto margins=sidebar->layout()->contentsMargins();
            auto fillsSidebar=[&]{
                const int availableWidth=sidebar->width()-margins.left()-margins.right();
                return table->width()==availableWidth && table->width()>=table->minimumSizeHint().width();
            };
            app.processEvents();
            const int wideTableWidth=table->width();
            if(tableLayout->horizontalSpacing()!=2 || tableLayout->verticalSpacing()!=1 || !fillsSidebar())return 1;
            window.resize(680,520);
            app.processEvents();
            const auto* scroll=window.findChild<QScrollArea*>();
            if(!fillsSidebar() || table->width()>=wideTableWidth || !scroll ||
               scroll->horizontalScrollBar()->maximum()!=0){
                std::fprintf(stderr,"Sidebar width %d, measurement table width %d, horizontal scroll %d\n",
                             sidebar->width(),table->width(),
                             scroll ? scroll->horizontalScrollBar()->maximum() : -1);
                return 1;
            }
            const QSize savedSize=window.size();
            window.close();
            Window restored(QString{});
            restored.show();
            app.processEvents();
            auto* start=restored.findChild<QPushButton*>("start");
            if(restored.size()!=savedSize ||
               restored.findChild<QComboBox*>("timeslot")->currentIndex()!=1 ||
               restored.findChild<QLineEdit*>("inputFile")->text()!=QString::fromLocal8Bit(argv[1]) ||
               !start || !start->hasFocus())return 1;
            QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
            QApplication::sendEvent(QApplication::focusWidget(),&enter);
            return start->text()=="Stop" ? 0 : 1;
        }
    }
    std::fprintf(stderr,"Qt replay: %s\n",qPrintable(state->text()));
    return 1;
}
