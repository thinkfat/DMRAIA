#pragma once
#include <QCoreApplication>
#include "audio.hpp"
#include "receiver_config.hpp"
#include <QMessageBox>
#include "plots.hpp"
#include "messages.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QProgressDialog>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>
#include <QFile>
#include <QMap>
#include <future>
#include <limits>

class Window : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(Window)
    dmr::Session session;
    Playback audio;
    bool audio_initialized=false;
    std::unique_ptr<QMediaDevices> devices;
    QSettings settings{ReceiverConfig::configPath(),QSettings::IniFormat};
    int displaySetting(const QString& key,int fallback,int low,int high) {
        const QString name="display/"+key;
        bool ok=false;
        int value=settings.value(name).toInt(&ok);
        if(ok && value>=low && value<=high) return value;
        settings.setValue(name,fallback);
        return fallback;
    }
    static std::optional<int> gainSetting(const QVariant& value,int scale=1) {
        bool ok=false;
        const double gain=value.toDouble(&ok)*scale;
        const double rounded=std::round(gain);
        if(ok && std::isfinite(gain) && std::abs(gain-rounded)<1e-6 &&
           rounded>=std::numeric_limits<int>::min() && rounded<=std::numeric_limits<int>::max())
            return int(rounded);
        return {};
    }
    dmr::PowerCalibration powerCalibration() const {
        bool ok=false;
        const double offset=settings.value("display/power_calibration_offset_db").toDouble(&ok);
        if(!ok || !std::isfinite(offset)) return {};
        const auto rf=settings.value("display/power_calibration_rf_gain_db");
        const auto iff=settings.value("display/power_calibration_if_gain_db");
        const dmr::RtlGainLevels reference{gainSetting(rf,10),gainSetting(iff)};
        if((rf.isValid() && !reference.rf_tenths) || (iff.isValid() && !reference.if_db)) return {};
        return {offset,reference};
    }
    dmr::SpectrumConfig spectrumSettings() const {
        dmr::SpectrumConfig config;
        const int bins=settings.value("display/spectrum_bins",config.bins).toInt();
        if(dmr::SpectrumConfig::valid_bins(bins)) config.bins=bins;
        const auto window=settings.value("display/spectrum_window").toString().trimmed().toLower();
        if(window=="rectangular") config.window=dmr::FftWindow::rectangular;
        else if(window=="hamming") config.window=dmr::FftWindow::hamming;
        else if(window=="blackman") config.window=dmr::FftWindow::blackman;
        else if(window=="blackman-harris") config.window=dmr::FftWindow::blackman_harris;
        return config;
    }
    const dmr::PlotScale scale{displaySetting("noise_floor_dbfs_hz",-110,-300,-51),
                               displaySetting("deviation_half_range_hz",4000,1,100000),
                               displaySetting("histogram_max_count",50,1,1000000),
                               std::size_t(displaySetting("eye_trace_count",dmr::Modulation::default_eye_traces,1,2000)),
                               powerCalibration(),spectrumSettings(),
                               displaySetting("update_interval_ms",dmr::PlotScale::default_update_interval_ms,20,1000)};
    Plots* plots=new Plots(scale);
    QComboBox *source=new QComboBox,*slot=new QComboBox;
    QLineEdit* path=new QLineEdit;
    QPushButton *browse=new QPushButton("…"),*run=new QPushButton(tr("Start")),
                *captureButton=new QPushButton(tr("Start capture")),
                *calibrate=new QPushButton(tr("Calibrate power…"));
    QSpinBox *index=new QSpinBox,*bw=new QSpinBox,*gate=new QSpinBox;
    QDoubleSpinBox *freq=new QDoubleSpinBox;
    QComboBox *gain=new QComboBox,*ifgain=new QComboBox;
    std::shared_ptr<const dmr::RtlGains> gain_options;
    int rf_requested=190,if_requested=2;
    QCheckBox *center=new QCheckBox(tr("Center plots")),
              *track=new QCheckBox(tr("Track decision levels")),*sound=new QCheckBox(tr("Audio"));
    QLabel *state=new QLabel,*syncState=new QLabel,*syncPattern=new QLabel,*audioState=new QLabel;
    QGroupBox* receptionInfo=new QGroupBox;
    struct SlotInfo {
        QLabel *state,*destinationLabel,*destination,*source;
    };
    std::array<SlotInfo,2> slotInfo{};
    QLabel* captureState=new QLabel;
    QLabel* modulationStatus=new QLabel;
    enum Measurement {
        elapsed,correlation,snr,carrierOffset,symmetricInner,symmetricOuter,rms,relativeRms,
        lowerOuter,lowerInner,upperInner,upperOuter,asymmetry,measurementCount
    };
    std::array<QLabel*,measurementCount> measurementValues{};
    QTimer refresh,pump;
    bool live() const{return source->currentIndex()==0;}
    dmr::RtlSettings rtlSettings(const ReceiverConfig& cfg) const {
        dmr::RtlSettings rtl;
        rtl.rate=cfg.rate;rtl.offset=cfg.offset;rtl.ppm=cfg.ppm;
        rtl.channel=uint32_t(std::llround(freq->value()*1e6));rtl.index=index->value();
        rtl.gain_tenths=rf_requested;if(if_requested>=3)rtl.if_db=if_requested;
        return rtl;
    }
    dmr::PowerOffsets automaticPowerOffsets() {
        dmr::PowerOffsets result;
        settings.beginGroup("power_calibration");
        for(const auto& key:settings.childKeys()){
            bool ok=false;
            const auto offset=settings.value(key).toDouble(&ok);
            if(ok && std::isfinite(offset)) result.emplace(key.toStdString(),offset);
        }
        settings.endGroup();
        return result;
    }
    void calibratePower() {
        const auto title=tr("Power calibration");
        try {
            const auto rtl=rtlSettings(ReceiverConfig::load());
            const auto bandwidth=bw->value();
            bool confirmed=false;
            const double level=QInputDialog::getDouble(this,title,
                tr("Feed a continuous unmodulated carrier at the selected channel frequency.\n"
                   "Enter its power at the RTL-SDR input (dBm).\n"
                   "The analyzer measures every RF gain at the selected IF gain."),
                settings.value("gui/power_calibration_reference_dbm",-75.).toDouble(),
                -160.,0.,2,&confirmed);
            if(!confirmed) return;
            QProgressDialog dialog(tr("Opening RTL-SDR…"),tr("Cancel"),0,0,this);
            dialog.setWindowTitle(title);
            dialog.setAutoClose(false);
            dialog.setAutoReset(false);
            dmr::CalibrationProgress progress;
            auto work=std::async(std::launch::async,[&]{
                return dmr::calibrate_power(rtl,bandwidth,level,progress);
            });
            QTimer poll;
            connect(&poll,&QTimer::timeout,&dialog,[&]{
                if(work.wait_for(std::chrono::seconds(0))==std::future_status::ready){
                    dialog.accept();
                } else if(const int total=progress.total.load()){
                    const int done=progress.done.load();
                    dialog.setMaximum(total);
                    dialog.setValue(done);
                    dialog.setLabelText(tr("Measured RF gain settings %L1 of %L2").arg(done).arg(total));
                }
            });
            poll.start(80);
            if(dialog.exec()!=QDialog::Accepted){
                progress.cancel=true;
                return;
            }
            const auto result=work.get();
            if(result.failure==dmr::CalibrationFailure::device_id)
                throw std::runtime_error(tr("The RTL-SDR USB serial number could not be read.").toStdString());
            if(result.failure==dmr::CalibrationFailure::no_samples)
                throw std::runtime_error(tr("The RTL-SDR did not supply enough IQ samples.").toStdString());
            if(result.offsets.empty()){
                QMessageBox::warning(this,title,tr("No gain setting produced a usable reference. "
                    "Check the carrier frequency and level, then try again."));
                return;
            }
            for(const auto& [key,offset]:result.offsets)
                settings.setValue("power_calibration/"+QString::fromStdString(key),offset);
            settings.setValue("gui/power_calibration_reference_dbm",level);
            settings.sync();
            if(settings.status()!=QSettings::NoError)
                throw std::runtime_error(tr("Could not save power calibration to %1.").arg(settings.fileName()).toStdString());
            QMessageBox::information(this,title,tr("Saved %L1 of %L2 RF gain settings. "
                "You can repeat the sweep at another reference power to cover more settings.")
                .arg(result.offsets.size()).arg(result.total));
        } catch(const std::exception& e) {
            QMessageBox::warning(this,title,sessionMessage(e.what()));
        }
    }
    static QMap<QByteArray,QByteArray> metadata(const QString& file) {
        QFile side(file+".txt");
        QMap<QByteArray,QByteArray> meta;
        if(side.open(QIODevice::ReadOnly)) {
            while(!side.atEnd()){
                const auto line=side.readLine().trimmed();auto eq=line.indexOf('=');
                if(eq>0)meta.insert(line.left(eq),line.mid(eq+1));
            }
        }
        return meta;
    }
    void gain_controls(bool running) {
        const auto reported=session.tuner_gains();
        const unsigned device=unsigned(index->value());
        auto options=gain_options;
        if(options && options->device_index!=device) options.reset();
        if(reported && reported->device_index==device) options=reported;
        if(options!=gain_options) {
            const QSignalBlocker blockRf(gain),blockIf(ifgain);
            gain->clear();
            ifgain->clear();
            gain_options=options;
            ifgain->setPlaceholderText(options ? tr("Not supported") : gain->placeholderText());
            if(options) {
                for(int tenths:options->rf_tenths)
                    gain->addItem(locale().toString(tenths/10.,'f',1),tenths);
                rf_requested=options->applied_rf_tenths;
                gain->setCurrentIndex(gain->findData(rf_requested));
                settings.setValue("gui/rf_gain_db",rf_requested/10.);
                if(options->default_if_db) {
                    ifgain->addItem(tr("Device default (%L1 dB)").arg(*options->default_if_db),2);
                    for(int db:options->if_db) ifgain->addItem(locale().toString(db),db);
                    ifgain->setCurrentIndex(ifgain->findData(if_requested));
                }
            }
        }
        const bool available=live() && options && (!running || options==reported);
        gain->setEnabled(available);
        ifgain->setEnabled(available && ifgain->count()>0);
    }
    void controls() {
        bool raw=source->currentIndex()!=1;
        const bool running=session.running();
        const auto capture=session.capture_status();
        source->setEnabled(!running);
        index->setEnabled(live() && !running);freq->setEnabled(live() && !capture.busy());
        calibrate->setEnabled(live() && !running);
        gain_controls(running);
        if(capture.busy()){gain->setEnabled(false);ifgain->setEnabled(false);}
        browse->setEnabled(!live() && !running);path->setEnabled(!live() && !running);
        bw->setEnabled(raw && !capture.busy());
        captureButton->setText(capture.busy() ? tr("Stop capture") : tr("Start capture"));
        captureButton->setEnabled(live() && running && session.tuner_gains() &&
                                  capture.phase!=dmr::CapturePhase::stopping);
        const auto path=QString::fromStdString(capture.file);
        const auto name=QFileInfo(path).fileName();
        QString status;
        switch(capture.phase){
        case dmr::CapturePhase::idle: break;
        case dmr::CapturePhase::starting: status=tr("Starting IQ capture…"); break;
        case dmr::CapturePhase::recording: status=tr("Recording %1").arg(name); break;
        case dmr::CapturePhase::stopping: status=tr("Saving IQ capture…"); break;
        case dmr::CapturePhase::saved: status=tr("Saved %1").arg(name); break;
        case dmr::CapturePhase::failed:
            status=tr("IQ capture failed (%1)").arg(QString::fromStdString(capture.error));
            break;
        }
        captureState->setText(status);
        captureState->setToolTip(path);
        captureState->setVisible(!status.isEmpty());
    }
    void fileSelected(const QString& file) {
        if(file.isEmpty())return;
        path->setText(file);
        auto meta=metadata(file);
        if(meta["format"]=="cu8" || meta["format"]=="cf32"){
            source->setCurrentIndex(meta["format"]=="cu8"?2:3);
            if(meta.contains("channel_bw_hz"))bw->setValue(meta["channel_bw_hz"].toInt());
            return;
        }
        if(file.endsWith(".cu8",Qt::CaseInsensitive))source->setCurrentIndex(2);
    }
    void start() {
        if(!live() && path->text().isEmpty()) {
            fileSelected(QFileDialog::getOpenFileName(this,tr("Open IQ file")));
            if(path->text().isEmpty())return;
        }
        dmr::InputProfile p;
        p.scale=scale;
        p.live=live();p.cu8=live() || source->currentIndex()==2;
        p.file=path->text().toStdString();
        p.rate=64000;
        if(source->currentIndex()!=1){
            try {
                const auto cfg=ReceiverConfig::load();
                p.rate=cfg.rate;p.rtl.offset=cfg.offset;
                if(p.live) {
                    p.rtl=rtlSettings(cfg);
                    p.power_offsets=automaticPowerOffsets();
                }
                else {
                    auto meta=metadata(path->text());
                    p.recorded_gain={gainSetting(meta.value("rf_gain_db"),10),
                                     gainSetting(meta.value("if_gain_db"))};
                    if(meta.contains("sample_rate"))p.rate=meta["sample_rate"].toInt();
                    if(meta.contains("tuner_offset_hz")){
                        bool ok=false;p.rtl.offset=meta["tuner_offset_hz"].toInt(&ok);
                        if(!ok)throw std::runtime_error(tr("Invalid tuner offset in the recording metadata file").toStdString());
                    }
                    if(!dmr::RawFrontend::valid_rate(p.rate))
                        throw std::runtime_error(tr("Invalid sample rate in the recording metadata file").toStdString());
                }
            } catch(const std::exception& e){QMessageBox::warning(this,tr("Reception"),QString::fromUtf8(e.what()));return;}
        }
        p.bandwidth=bw->value();p.rtl.rate=p.rate;
        audio.close();audio_initialized=false;session.start(std::move(p));plots->set({});
        display();
    }
    void reopen_audio() {
        audio.close();
        session.clear_audio();
        if(sound->isChecked() && session.running() && session.audio_available)
            audio.open(session.selection);
    }
    static QGridLayout* informationGrid(QGroupBox* panel) {
        auto* grid=new QGridLayout(panel);
        grid->setContentsMargins(6,6,6,6);
        grid->setColumnStretch(0,1);
        grid->setHorizontalSpacing(2);
        grid->setVerticalSpacing(1);
        return grid;
    }
    void buildReceptionInfo() {
        auto* grid=informationGrid(receptionInfo);
        grid->setColumnStretch(1,3);
        int row=0;
        auto add=[&](const QString& name,QLabel* value){
            auto* label=new QLabel(name);
            label->setWordWrap(true);
            value->setWordWrap(true);
            value->setTextFormat(Qt::PlainText);
            value->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
            grid->addWidget(label,row,0);
            grid->addWidget(value,row++,1);
            return label;
        };
        add(tr("Status"),state);
        add(tr("Sync status"),syncState);
        syncState->setObjectName("syncStatus");
        add(tr("Sync pattern"),syncPattern);
        for(size_t i=0;i<slotInfo.size();++i){
            auto& lane=slotInfo[i];
            lane.state=new QLabel;
            lane.destination=new QLabel;
            lane.source=new QLabel;
            auto* title=add(QStringLiteral("TS%1").arg(i+1),lane.state);
            auto font=title->font();
            font.setBold(true);
            title->setFont(font);
            lane.destinationLabel=add(tr("Destination"),lane.destination);
            add(tr("Source ID"),lane.source);
        }
        slotInfo[1].source->setObjectName("ts2");
    }
    QWidget* measurementPanel() {
        auto* panel=new QGroupBox(tr("Measurements"));
        auto* grid=informationGrid(panel);
        int row=0;
        auto heading=[&](const QString& text,int column,int span,Qt::Alignment alignment){
            auto* label=new QLabel(text);
            auto font=label->font();
            font.setBold(true);
            label->setFont(font);
            grid->addWidget(label,row,column,1,span,alignment);
        };
        auto section=[&](const QString& title){
            heading(title,0,4,Qt::AlignLeft);
            ++row;
        };
        auto add=[&](Measurement id,const QString& name,const QString& unit=QString(),
                     std::optional<Measurement> right={}){
            auto* label=new QLabel(name);
            label->setWordWrap(true);
            grid->addWidget(label,row,0);
            auto value=[&](Measurement field,int column){
                auto* cell=new QLabel(QStringLiteral("—"));
                cell->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
                cell->setToolTip(name);
                measurementValues[field]=cell;
                grid->addWidget(cell,row,column);
            };
            value(id,right ? 1 : 2);
            if(right) value(*right,2);
            grid->addWidget(new QLabel(unit),row,3);
            ++row;
        };
        section(tr("Signal"));
        add(elapsed,tr("Elapsed time"),"s");
        // Discretionary hyphens allow these labels to fit a narrower column.
        add(correlation,tr("Sync corre\u00adlation"));
        add(snr,tr("Channel SNR"),"dB");
        measurementValues[snr]->setObjectName("channelSnr");
        measurementValues[snr]->setToolTip(tr("Estimated from the current signal and the noise measured during pauses. "
                                             "The display updates while the sync status is “Sync locked · measuring” and holds the last estimate otherwise."));
        section(tr("Modulation"));
        add(carrierOffset,tr("Carrier offset"),"Hz");
        add(symmetricInner,tr("Sym. fit (in / out)"),"Hz",symmetricOuter);
        add(rms,tr("RMS (Hz / rel.)"),{},relativeRms);
        add(lowerInner,tr("Inner tones (− / +)"),"Hz",upperInner);
        add(lowerOuter,tr("Outer tones (− / +)"),"Hz",upperOuter);
        add(asymmetry,tr("Pair-center asym\u00admetry"),"Hz");
        grid->addWidget(modulationStatus,row,0,1,4);
        modulationStatus->setWordWrap(true);
        measurementValues[lowerOuter]->setObjectName("lowerOuterTone");
        measurementValues[upperOuter]->setObjectName("upperOuterTone");
        measurementValues[asymmetry]->setObjectName("pairAsymmetry");
        measurementValues[elapsed]->setObjectName("elapsedTime");
        return panel;
    }
    void displayMeasurements(const dmr::DisplayFrame* frame) {
        std::array<QString,measurementCount> values;
        const auto numberLocale=locale();
        auto measure=[&](Measurement id,double value,int precision,bool signedValue=false){
            if(!std::isfinite(value)) return;
            if(signedValue){
                value=std::round(value*10)/10;
                if(value==0) value=0;
                if(value>0) values[id]=numberLocale.positiveSign();
            }
            values[id]+=numberLocale.toString(value,'f',precision);
        };
        bool held=false;
        if(frame){
            measure(elapsed,frame->elapsed_samples/48000.,1);
            measure(correlation,frame->correlation,3);
            if(frame->snr) measure(snr,*frame->snr,1);
            const auto& m=frame->modulation;
            if(m.symbols>=256 && m.inner>0){
                measure(carrierOffset,m.offset,1);
                measure(symmetricInner,m.inner,1);
                measure(symmetricOuter,m.outer(),1);
                measure(rms,m.rms,1);
                measure(relativeRms,m.relative,3);
                held=!m.valid;
            }
            if(m.tones){
                const auto& tones=*m.tones;
                const double center=tones.center_hz();
                constexpr Measurement toneRows[]={lowerOuter,lowerInner,upperInner,upperOuter};
                for(size_t i=0;i<tones.hz.size();++i) measure(toneRows[i],tones.hz[i]-center,1,true);
                measure(asymmetry,tones.asymmetry_hz(),1,true);
            }
        }
        for(size_t i=0;i<values.size();++i)
            measurementValues[i]->setText(values[i].isEmpty() ? QStringLiteral("—") : values[i]);
        modulationStatus->setVisible(held);
    }
    void display() {
        auto f=session.snapshot();
        plots->set(f);
        receptionInfo->setTitle(live() ? tr("Reception status") : tr("Replay information"));
        state->setText(sessionMessage(session.state()));
        controls();
        run->setText(session.running() ? tr("Stop") : tr("Start"));
        if(session.running() && session.audio_available && !audio_initialized){
            audio_initialized=true;
            if(!devices){
                devices=std::make_unique<QMediaDevices>();
                connect(devices.get(),&QMediaDevices::audioOutputsChanged,this,&Window::reopen_audio);
            }
            if(sound->isChecked()) audio.open(session.selection);
        }
        audioState->setText(!sound->isChecked() ? tr("Muted") :
                            session.audio_available ? audio.status :
                            f ? tr("No audio decoder installed") : QString{});
        displayMeasurements(f.get());
        const auto missing=QStringLiteral("—");
        syncState->setText(!f ? missing : f->measuring ? tr("Sync locked · measuring") :
                          f->locked ? tr("Sync locked") : tr("Searching"));
        syncPattern->setText(f && !f->pattern.empty() ? QString::fromStdString(f->pattern) : missing);
        const dmr::SlotRow empty;
        for(size_t i=0;i<slotInfo.size();++i){
            const auto& r=f ? f->lanes[i] : empty;
            auto& lane=slotInfo[i];
            lane.state->setText(f ? receptionLabel(r.state) : missing);
            lane.destinationLabel->setText(!r.destination ? tr("Destination") :
                r.destination->kind==dmr::DestinationKind::individual ? tr("Individual to") : tr("TG"));
            lane.destination->setText(r.destination ? QString::number(r.destination->id) : missing);
            auto text=r.source ? QString::number(*r.source) : missing;
            if(!r.talker_alias.empty())
                text+=QStringLiteral(", TA: ")+QString::fromStdString(r.talker_alias);
            lane.source->setText(text);
        }
    }
    template<class Widget,class Signal>
    void bind(const QString& key,Widget* widget,const char* property,Signal changed) {
        const QString name="gui/"+key;
        if(settings.contains(name))
            widget->setProperty(property,settings.value(name));
        settings.setValue(name,widget->property(property));
        connect(widget,changed,this,[this,name,widget,property]{
            settings.setValue(name,widget->property(property));
        });
    }
protected:
    void closeEvent(QCloseEvent* event) override {
        settings.setValue("gui/window_geometry",saveGeometry());
        settings.sync();
        QWidget::closeEvent(event);
    }
public:
    explicit Window(const QString& file) {
        source->setObjectName("source");index->setObjectName("deviceIndex");
        gain->setObjectName("rfGain");ifgain->setObjectName("ifGain");
        path->setObjectName("inputFile");run->setObjectName("start");slot->setObjectName("timeslot");
        captureButton->setObjectName("captureIq");
        calibrate->setObjectName("calibratePower");
        state->setObjectName("receptionState");
        gate->setObjectName("triggerThreshold");
        receptionInfo->setObjectName("receptionInfo");
        setWindowTitle(tr("DMR Air Interface Analyzer"));resize(1420,880);
        auto* layout=new QHBoxLayout(this);layout->addWidget(plots,2);
        auto* panel=new QWidget;auto* column=new QVBoxLayout(panel);
        auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setWidget(panel);layout->addWidget(scroll,1);
        auto* group=new QGroupBox(tr("Reception"));auto* form=new QFormLayout(group);column->addWidget(group);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        for(auto* box:{source,gain,ifgain,slot}){
            box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            box->setMinimumContentsLength(8);
        }
        source->addItems({"RTL-SDR",tr("Channel IQ file · 64 kS/s cf32"),tr("Raw IQ file · cu8"),tr("Raw IQ file · cf32")});
        form->addRow(tr("Source"),source);
        auto* files=new QHBoxLayout;files->addWidget(path);files->addWidget(browse);form->addRow(tr("File"),files);
        index->setRange(0,255);form->addRow(tr("RTL device index"),index);
        freq->setDecimals(6);freq->setRange(1,2000);freq->setSingleStep(.000250);freq->setValue(438.3125);form->addRow(tr("Channel (MHz)"),freq);
        bw->setRange(6000,16000);bw->setSingleStep(500);bw->setValue(12000);form->addRow(tr("RX bandwidth (Hz)"),bw);
        gain->setPlaceholderText(tr("After starting"));
        ifgain->setPlaceholderText(gain->placeholderText());
        form->addRow(tr("RF gain (dB)"),gain);
        form->addRow(tr("E4000 IF (dB)"),ifgain);
        form->addRow(calibrate);
        bool rf_ok=false,if_ok=false;
        const double saved_rf=settings.value("gui/rf_gain_db").toDouble(&rf_ok);
        const bool has_if_total=settings.contains("gui/if_gain_total_db");
        const int saved_if=settings.value(has_if_total ? "gui/if_gain_total_db" : "gui/if_gain_db").toInt(&if_ok);
        if(rf_ok && std::isfinite(saved_rf) && saved_rf>=-10 && saved_rf<=100)
            rf_requested=int(std::lround(saved_rf*10));
        if(if_ok && saved_if>=3 && saved_if<=56)
            if_requested=has_if_total ? saved_if : dmr::RtlInput::legacy_if_gain_total(saved_if);
        settings.setValue("gui/if_gain_total_db",if_requested);
        gate->setRange(-140,0);gate->setValue(-75);form->addRow(tr("Trigger threshold (dBFS)"),gate);
        auto* receiveButtons=new QHBoxLayout;
        receiveButtons->addWidget(run);
        receiveButtons->addWidget(captureButton);
        column->addLayout(receiveButtons);
        captureState->setWordWrap(true);
        captureState->setTextFormat(Qt::PlainText);
        column->addWidget(captureState);
        slot->addItems({tr("Auto"),"TS1","TS2",tr("Both"),tr("Both - Downmix")});slot->setCurrentIndex(2);
        auto* audioRow=new QHBoxLayout;audioRow->addWidget(sound);audioRow->addWidget(slot);column->addLayout(audioRow);
        column->addWidget(audioState);column->addWidget(center);column->addWidget(track);
        center->setToolTip(tr("Center eye diagram and histogram"));
        for(auto* c:{sound,center})c->setChecked(true);
        buildReceptionInfo();
        column->addWidget(receptionInfo);
        modulationStatus->setText(tr("Modulation readings held"));
        column->addWidget(measurementPanel());
        column->addStretch();
        connect(browse,&QPushButton::clicked,this,[this]{fileSelected(QFileDialog::getOpenFileName(this,tr("Open IQ file")));});
        connect(calibrate,&QPushButton::clicked,this,&Window::calibratePower);
        connect(source,&QComboBox::currentIndexChanged,this,[this]{controls();});
        connect(index,&QSpinBox::valueChanged,this,[this]{controls();});
        connect(run,&QPushButton::clicked,this,[this]{
            if(session.running()){session.stop();audio.close();display();}
            else start();
        });
        connect(captureButton,&QPushButton::clicked,this,[this]{
            if(session.capture_status().busy()) session.stop_capture();
            else {
                const auto stamp=QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz");
                session.start_capture(QDir::current().filePath("dmr-iq-"+stamp+".cu8").toStdString());
            }
            controls();
        });
        // Apply typed numbers when committed; arrow steps still act immediately.
        for(QAbstractSpinBox* box:std::array<QAbstractSpinBox*,3>{freq,bw,gate})
            box->setKeyboardTracking(false);
        connect(freq,&QDoubleSpinBox::valueChanged,this,[this](double mhz){
            session.frequency=uint32_t(std::llround(mhz*1e6));
        });
        connect(bw,&QSpinBox::valueChanged,this,[this](int hz){session.bandwidth=hz;});
        connect(gain,&QComboBox::currentIndexChanged,this,[this](int item){
            if(item<0) return;
            rf_requested=gain->itemData(item).toInt();
            session.rf_gain=rf_requested;
            settings.setValue("gui/rf_gain_db",rf_requested/10.);
        });
        connect(ifgain,&QComboBox::currentIndexChanged,this,[this](int item){
            if(item<0) return;
            if_requested=ifgain->itemData(item).toInt();
            session.if_gain=if_requested;
            settings.setValue("gui/if_gain_total_db",if_requested);
        });
        connect(slot,&QComboBox::currentIndexChanged,this,[this](int s){session.selection=s;reopen_audio();});
        connect(gate,&QSpinBox::valueChanged,this,[this](int v){session.threshold=v;});
        connect(center,&QCheckBox::toggled,this,[this](bool v){session.centered=v;});
        connect(track,&QCheckBox::toggled,this,[this](bool v){session.tracking=v;});
        connect(sound,&QCheckBox::toggled,this,&Window::reopen_audio);
        connect(&pump,&QTimer::timeout,this,[this]{audio.pump(session);});pump.start(10);
        connect(&refresh,&QTimer::timeout,this,[this]{display();});
        refresh.start(scale.update_interval_ms);
        bind("source",source,"currentIndex",&QComboBox::currentIndexChanged);
        bind("file",path,"text",&QLineEdit::textChanged);
        bind("device_index",index,"value",&QSpinBox::valueChanged);
        bind("frequency_mhz",freq,"value",&QDoubleSpinBox::valueChanged);
        bind("rx_bandwidth_hz",bw,"value",&QSpinBox::valueChanged);
        bind("threshold_dbfs",gate,"value",&QSpinBox::valueChanged);
        bind("timeslot",slot,"currentIndex",&QComboBox::currentIndexChanged);
        bind("audio",sound,"checked",&QCheckBox::toggled);
        bind("center",center,"checked",&QCheckBox::toggled);
        bind("tracking",track,"checked",&QCheckBox::toggled);
        restoreGeometry(settings.value("gui/window_geometry").toByteArray());
        controls();display();
        if(!file.isEmpty()){source->setCurrentIndex(1);fileSelected(file);start();}
    }
};
