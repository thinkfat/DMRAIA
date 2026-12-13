#pragma once
#include "audio.hpp"
#include "cohort_details.hpp"
#include "fm_details.hpp"
#include "fm_residual_dialog.hpp"
#include "fm_scope_panel.hpp"
#include "fm_spectrum_panel.hpp"
#include "fm_sweep_panel.hpp"
#include "config_dialog.hpp"
#include "level_details.hpp"
#include "messages.hpp"
#include "plots.hpp"
#include "receiver_dialog.hpp"

#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <cstddef>
#include <future>
#include <limits>

class Window : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(Window)
    static constexpr int sidebar_spacing_increment = 5;
    dmr::Session session;
    Playback audio;
    bool audio_initialized = false;
    std::unique_ptr<QMediaDevices> devices;
    QByteArray audio_preference;
    QByteArray audio_output;
    std::optional<dmr::RtlDevice> receiver;
    std::optional<dmr::RtlDevice> pending_receiver;
    QMenu* outputs = nullptr;
    QAction* open_action = nullptr;
    QAction* seek_action = nullptr;
    QAction* receiver_action = nullptr;
    QAction* run_action = nullptr;
    QAction* capture_action = nullptr;
    QMenu* capture_formats = nullptr;
    QMenu* protocol_menu = nullptr;
    QAction* dmr_action = nullptr;
    QAction* m17_action = nullptr;
    QAction* track_action = nullptr;
    QActionGroup* filter_choices = nullptr;
    dmr::Protocol protocol = dmr::Protocol::dmr;
    QString selected_file;
    dmr::IqCaptureFormat capture_format = dmr::IqCaptureFormat::raw;
    QAction* calibrate_action = nullptr;
    QActionGroup* audio_choices = nullptr;
    QSettings settings{ReceiverConfig::config_path(), QSettings::IniFormat};
    const dmr::PlotScale scale = display_config::load(settings);
    Plots* plots = new Plots(scale);
    std::unique_ptr<LevelDetails> level_details;
    std::unique_ptr<CohortDetails> cohort_details;
    std::unique_ptr<FmDetails> fm_details;
    std::unique_ptr<FmResidualDialog> fm_residual;
    FmScopePanel* fm_scope = nullptr;
    FmSpectrumPanel* fm_spectrum = nullptr;
    FmSweepPanel* fm_sweep = nullptr;
    QTabWidget* fm_tabs = nullptr;
    QTabWidget* analysis_tabs = nullptr;
    QComboBox* source = new QComboBox;
    QComboBox* slot = new QComboBox;
    QLineEdit* path = new QLineEdit;
    QPushButton* browse = new QPushButton("…");
    QPushButton* run = new QPushButton(tr("Start"));
    QPushButton* capture_button = new QPushButton(tr("Start capture"));
    QToolButton* select_receiver = new QToolButton;
    QSpinBox* bw = new QSpinBox;
    QSpinBox* gate = new QSpinBox;
    QDoubleSpinBox* freq = new QDoubleSpinBox;
    QComboBox* gain = new QComboBox;
    QComboBox* ifgain = new QComboBox;
    std::shared_ptr<const dmr::RtlGains> gain_options;
    int rf_requested = 190;
    int if_requested = 2;
    QCheckBox* sound = new QCheckBox(tr("Decode Audio"));
    QLabel* state = new QLabel;
    QLabel* sync_state = new QLabel;
    QLabel* sync_pattern = new QLabel;
    QLabel* sync_pattern_label = nullptr;
    QLabel* m17_crc = new QLabel;
    QLabel* m17_source = new QLabel;
    QLabel* m17_destination = new QLabel;
    QLabel* m17_packet_crc = new QLabel;
    QLabel* m17_message = new QLabel;
    QLabel* m17_data = new QLabel;
    QLabel* m17_packet_crc_label = nullptr;
    QLabel* m17_message_label = nullptr;
    QLabel* m17_data_label = nullptr;
    std::vector<QWidget*> dmr_rows;
    std::vector<QWidget*> m17_rows;
    QGroupBox* reception_info = new QGroupBox;
    struct SlotInfo {
        QLabel* state;
        QLabel* destination_label;
        QLabel* destination;
        QLabel* source;
    };
    std::array<SlotInfo, 2> slot_info{};
    QLabel* capture_state = new QLabel;
    QLabel* modulation_status = new QLabel;
    enum Measurement {
        elapsed,
        correlation,
        sync_ber,
        voice_ber,
        lost_frames,
        snr,
        carrier_offset,
        symmetric_inner,
        symmetric_outer,
        rms,
        relative_rms,
        lower_outer,
        lower_inner,
        upper_inner,
        upper_outer,
        asymmetry,
        measurement_count
    };
    std::array<QLabel*, measurement_count> measurement_values{};
    QLabel* payload_ber_label = nullptr;
    QTimer refresh;
    QTimer pump;
    bool live() const
    {
        return source->currentIndex() == 0;
    }
    bool channel_file() const
    {
        return source->currentIndex() == 1 || source->currentIndex() == 4;
    }
    bool m17_mode() const { return protocol == dmr::Protocol::m17; }
    QString filter_key() const
    {
        return m17_mode() ? QStringLiteral("gui/m17_receive_filter")
                          : QStringLiteral("gui/receive_filter");
    }
    void choose_protocol(dmr::Protocol selected)
    {
        if (session.running() ||
            (selected == dmr::Protocol::m17 && !dmr::M17Receiver::available())) {
            return;
        }
        protocol = selected;
        if (cohort_details) {
            cohort_details->set_protocol(protocol);
        }
        m17_action->setChecked(m17_mode());
        dmr_action->setChecked(!m17_mode());
        const auto legacy = settings.value("gui/rrc_bypass").toBool()
                                ? dmr::ReceiveFilter::bypass
                                : dmr::ReceiveFilter::rrc;
        const auto default_filter =
            m17_mode() ? dmr::ReceiveFilter::rrc_05 : legacy;
        const auto saved =
            settings.value(filter_key(), int(default_filter)).toInt();
        session.receive_filter = default_filter;
        for (auto* action : filter_choices->actions()) {
            const auto filter =
                static_cast<dmr::ReceiveFilter>(action->data().toInt());
            const bool show =
                filter == dmr::ReceiveFilter::bypass ||
                (m17_mode() == (filter == dmr::ReceiveFilter::rrc_05));
            action->setVisible(show);
            if (show && int(filter) == saved) {
                session.receive_filter = filter;
            }
        }
        for (auto* action : filter_choices->actions()) {
            action->setChecked(action->data().toInt() ==
                               int(session.receive_filter.load()));
        }
        display();
    }
    static bool same_receiver(const dmr::RtlDevice& a, const dmr::RtlDevice& b)
    {
        return a.index == b.index && a.name == b.name &&
               receiver_identity(a) == receiver_identity(b);
    }
    void use_receiver(const dmr::RtlDevice& device, bool unique)
    {
        const bool changed = !receiver || !same_receiver(*receiver, device);
        receiver = device;
        const auto label = QString::fromStdString(
            device.name.empty() ? device.usb.product : device.name);
        const auto description =
            label.isEmpty() ? tr("Device %1").arg(device.index) : label;
        settings.setValue("gui/sdr_label", description);
        if (unique) {
            settings.setValue("gui/sdr_identity", receiver_identity(device));
        } else {
            settings.remove("gui/sdr_identity");
        }
        source->setItemText(0, tr("RTL-SDR · %1").arg(description));
        source->setCurrentIndex(0);
        if (changed) {
            gain_controls(false, true);
        }
        controls();
    }
    bool choose_receiver(bool for_start)
    {
        ReceiverDialog dialog(settings.value("gui/sdr_identity").toStringList(),
                              this);
        if (dialog.exec() != QDialog::Accepted || !dialog.selected) {
            return false;
        }
        const bool unique = dialog.has_unique_identity();
        use_receiver(*dialog.selected, unique);
        pending_receiver =
            !for_start && !unique ? dialog.selected : std::nullopt;
        return true;
    }
    bool ensure_receiver()
    {
        try {
            const auto available = dmr::RtlInput::devices();
            const auto preferred =
                settings.value("gui/sdr_identity").toStringList();
            if (!preferred.isEmpty()) {
                auto matches = [&](const auto& device) {
                    return receiver_identity(device) == preferred;
                };
                if (std::count_if(
                        available.begin(), available.end(), matches) == 1) {
                    use_receiver(*std::find_if(available.begin(),
                                               available.end(),
                                               matches),
                                 true);
                    return true;
                }
            }
            if (pending_receiver) {
                auto match = std::find_if(available.begin(),
                                          available.end(),
                                          [&](const auto& device) {
                                              return same_receiver(
                                                  device, *pending_receiver);
                                          });
                pending_receiver.reset();
                if (match != available.end()) {
                    use_receiver(*match, false);
                    return true;
                }
            }
            if (available.size() == 1 && !settings.contains("gui/sdr_label")) {
                use_receiver(available.front(),
                             !receiver_identity(available.front()).isEmpty());
                return true;
            }
        } catch (const std::exception&) {
            // The selection dialog can show the error and retry enumeration.
        }
        return choose_receiver(true);
    }
    dmr::RtlSettings rtl_settings(const ReceiverConfig& cfg) const
    {
        dmr::RtlSettings rtl;
        rtl.rate = cfg.rate;
        rtl.offset = cfg.offset;
        rtl.ppm = cfg.ppm;
        rtl.channel = uint32_t(std::llround(freq->value() * 1e6));
        rtl.index = receiver->index;
        rtl.gain_tenths = rf_requested;
        if (if_requested >= 3) {
            rtl.if_db = if_requested;
        }
        if (!receiver->usb.serial.empty()) {
            rtl.expected_device = receiver->usb;
        }
        return rtl;
    }
    dmr::PowerOffsets automatic_power_offsets()
    {
        dmr::PowerOffsets result;
        settings.beginGroup("power_calibration");
        for (const auto& key : settings.childKeys()) {
            bool ok = false;
            const auto offset = settings.value(key).toDouble(&ok);
            if (ok && std::isfinite(offset)) {
                result.emplace(key.toStdString(), offset);
            }
        }
        settings.endGroup();
        return result;
    }
    void calibrate_power()
    {
        const auto title = tr("Power calibration");
        if (!ensure_receiver()) {
            return;
        }
        try {
            const auto rtl = rtl_settings(ReceiverConfig::load());
            const auto bandwidth = bw->value();
            bool confirmed = false;
            const double level = QInputDialog::getDouble(
                this,
                title,
                tr("Feed a continuous unmodulated carrier at the selected channel frequency.\n"
                   "Enter its power at the RTL-SDR input (dBm).\n"
                   "The analyzer measures every RF gain at the selected IF gain."),
                settings.value("gui/power_calibration_reference_dbm", -75.)
                    .toDouble(),
                -160.,
                0.,
                2,
                &confirmed);
            if (!confirmed) {
                return;
            }
            QProgressDialog dialog(
                tr("Opening RTL-SDR…"), tr("Cancel"), 0, 0, this);
            dialog.setWindowTitle(title);
            dialog.setAutoClose(false);
            dialog.setAutoReset(false);
            dmr::CalibrationProgress progress;
            auto work = std::async(std::launch::async, [&] {
                return dmr::calibrate_power(rtl, bandwidth, level, progress);
            });
            QTimer poll;
            connect(&poll, &QTimer::timeout, &dialog, [&] {
                if (work.wait_for(std::chrono::seconds(0)) ==
                    std::future_status::ready) {
                    dialog.accept();
                } else if (const int total = progress.total.load()) {
                    const int done = progress.done.load();
                    dialog.setMaximum(total);
                    dialog.setValue(done);
                    dialog.setLabelText(
                        tr("Measured RF gain settings %L1 of %L2")
                            .arg(done)
                            .arg(total));
                }
            });
            poll.start(80);
            const auto response = dialog.exec();
            poll.stop();
            if (response != QDialog::Accepted) {
                progress.cancel = true;
                return;
            }
            const auto result = work.get();
            if (result.failure == dmr::CalibrationFailure::device_id) {
                throw std::runtime_error(
                    tr("The RTL-SDR USB serial number could not be read.")
                        .toStdString());
            }
            if (result.failure == dmr::CalibrationFailure::no_samples) {
                throw std::runtime_error(
                    tr("The RTL-SDR did not supply enough IQ samples.")
                        .toStdString());
            }
            if (result.offsets.empty()) {
                QMessageBox::warning(
                    this,
                    title,
                    tr("No gain setting produced a usable reference. "
                       "Check the carrier frequency and level, then try again."));
                return;
            }
            for (const auto& [key, offset] : result.offsets) {
                settings.setValue(
                    "power_calibration/" + QString::fromStdString(key), offset);
            }
            settings.setValue("gui/power_calibration_reference_dbm", level);
            settings.sync();
            if (settings.status() != QSettings::NoError) {
                throw std::runtime_error(
                    tr("Could not save power calibration to %1.")
                        .arg(settings.fileName())
                        .toStdString());
            }
            QMessageBox::information(
                this,
                title,
                tr("Saved %L1 of %L2 RF gain settings. "
                   "You can repeat the sweep at another reference power to cover more settings.")
                    .arg(result.offsets.size())
                    .arg(result.total));
        } catch (const std::exception& e) {
            QMessageBox::warning(this, title, session_message(e.what()));
        }
    }
    static QMap<QByteArray, QByteArray> metadata(const QString& file)
    {
        QFile side(file + ".txt");
        QMap<QByteArray, QByteArray> meta;
        if (side.open(QIODevice::ReadOnly)) {
            while (!side.atEnd()) {
                const auto line = side.readLine().trimmed();
                auto eq = line.indexOf('=');
                if (eq > 0) {
                    meta.insert(line.left(eq), line.mid(eq + 1));
                }
            }
        }
        return meta;
    }
    void gain_controls(bool running, bool reset = false)
    {
        const auto reported = running ? session.tuner_gains() : nullptr;
        auto options = reset ? nullptr : gain_options;
        if (options &&
            (!receiver || options->device_index != receiver->index)) {
            options.reset();
        }
        if (reported && receiver && reported->device_index == receiver->index) {
            options = reported;
        }
        if (options != gain_options) {
            const QSignalBlocker block_rf(gain);
            const QSignalBlocker block_if(ifgain);
            gain->clear();
            ifgain->clear();
            gain_options = options;
            ifgain->setPlaceholderText(options ? tr("Not supported")
                                               : gain->placeholderText());
            if (options) {
                for (int tenths : options->rf_tenths) {
                    gain->addItem(locale().toString(tenths / 10., 'f', 1),
                                  tenths);
                }
                rf_requested = options->applied_rf_tenths;
                gain->setCurrentIndex(gain->findData(rf_requested));
                settings.setValue("gui/rf_gain_db", rf_requested / 10.);
                if (options->default_if_db) {
                    ifgain->addItem(tr("Device default (%L1 dB)")
                                        .arg(*options->default_if_db),
                                    2);
                    for (int db : options->if_db) {
                        ifgain->addItem(locale().toString(db), db);
                    }
                    ifgain->setCurrentIndex(ifgain->findData(if_requested));
                }
            }
        }
        const bool available =
            live() && options && (!running || options == reported);
        gain->setEnabled(available);
        ifgain->setEnabled(available && ifgain->count() > 0);
    }
    void controls()
    {
        bool raw = !channel_file();
        const bool running = session.running();
        const auto capture = session.capture_status();
        source->setEnabled(!running);
        select_receiver->setEnabled(!running);
        freq->setEnabled(live() && !capture.busy());
        open_action->setEnabled(!running);
        seek_action->setEnabled(!live() && !path->text().isEmpty());
        receiver_action->setEnabled(!running);
        protocol_menu->setEnabled(!running);
        track_action->setEnabled(!m17_mode());
        slot->setEnabled(!m17_mode());
        calibrate_action->setEnabled(live() && !running);
        gain_controls(running);
        if (capture.busy()) {
            gain->setEnabled(false);
            ifgain->setEnabled(false);
        }
        browse->setEnabled(!live() && !running);
        path->setEnabled(!live() && !running);
        bw->setEnabled(raw && !capture.busy());
        capture_formats->menuAction()->setEnabled(live() && !capture.busy());
        capture_button->setText(capture.busy() ? tr("Stop capture")
                                               : tr("Start capture"));
        capture_button->setEnabled(live() && running && session.tuner_gains() &&
                                   capture.phase !=
                                       dmr::CapturePhase::stopping);
        capture_action->setText(capture_button->text());
        capture_action->setEnabled(capture_button->isEnabled());
        const auto reception_action = running ? tr("Stop") : tr("Start");
        run->setText(reception_action);
        run_action->setText(reception_action);
        const auto path = QString::fromStdString(capture.file);
        const auto name = QFileInfo(path).fileName();
        QString status;
        switch (capture.phase) {
        case dmr::CapturePhase::idle:
            break;
        case dmr::CapturePhase::starting:
            status = tr("Starting IQ capture…");
            break;
        case dmr::CapturePhase::recording:
            status = tr("Recording %1").arg(name);
            break;
        case dmr::CapturePhase::stopping:
            status = tr("Saving IQ capture…");
            break;
        case dmr::CapturePhase::saved:
            status = tr("Saved %1").arg(name);
            break;
        case dmr::CapturePhase::failed:
            status = tr("IQ capture failed (%1)")
                         .arg(QString::fromStdString(capture.error));
            break;
        }
        capture_state->setText(status);
        capture_state->setToolTip(path);
        capture_state->setVisible(!status.isEmpty());
    }
    void file_selected(const QString& file)
    {
        if (file.isEmpty()) {
            return;
        }
        selected_file = file;
        path->setText(file);
        if (live()) {
            source->setCurrentIndex(1);
        }
        auto meta = metadata(file);
        if (meta["protocol"] == "m17") {
            choose_protocol(dmr::Protocol::m17);
        } else if (meta["protocol"] == "dmr") {
            choose_protocol(dmr::Protocol::dmr);
        }
        if (meta["input_profile"] == "channel" && meta["format"] == "cf32") {
            source->setCurrentIndex(meta["sample_rate"] == "48000" ? 4 : 1);
            return;
        }
        if (meta["format"] == "cu8" || meta["format"] == "cf32") {
            source->setCurrentIndex(meta["format"] == "cu8" ? 2 : 3);
            if (meta.contains("channel_bw_hz")) {
                bw->setValue(meta["channel_bw_hz"].toInt());
            }
            return;
        }
        if (file.endsWith(".cu8", Qt::CaseInsensitive)) {
            source->setCurrentIndex(2);
        }
    }
    void start(bool seek = false)
    {
        if (!live() && path->text().isEmpty()) {
            file_selected(
                QFileDialog::getOpenFileName(this, tr("Open IQ file")));
            if (path->text().isEmpty()) {
                return;
            }
        }
        dmr::InputProfile p;
        p.scale = scale;
        p.live = live();
        p.protocol = protocol;
        p.cu8 = live() || source->currentIndex() == 2;
        p.receive_filter = session.receive_filter;
        p.file = path->text().toStdString();
        p.rate = source->currentIndex() == 4 ? 48000 : 64000;
        if (p.rate == 48000 && !m17_mode()) {
            QMessageBox::warning(this, tr("Reception"),
                                 tr("48 kS/s Channel IQ requires M17 support."));
            return;
        }
        const auto meta =
            p.live ? QMap<QByteArray, QByteArray>{} : metadata(path->text());
        if (meta.value("protocol") == "m17" && !dmr::M17Receiver::available()) {
            QMessageBox::warning(this, tr("Reception"),
                                 tr("M17 support is unavailable in this build."));
            return;
        }
        if (!p.live) {
            bool has_channel = false;
            const auto channel_hz = meta.value("channel_hz").toUInt(&has_channel);
            if (has_channel && channel_hz) {
                p.recorded_channel_hz = channel_hz;
            }
            p.recorded_gain = {
                display_config::gain(meta.value("rf_gain_db"), 10),
                display_config::gain(meta.value("if_gain_db"))};
            const auto nominal = meta.value("channel_bw_hz").toInt();
            if (channel_file() && nominal >= 6000 && nominal <= 16000) {
                p.recorded_fm_bandwidth = nominal;
            }
        }
        if (!channel_file()) {
            try {
                const auto cfg = ReceiverConfig::load();
                p.rate = cfg.rate;
                p.rtl.offset = cfg.offset;
                if (p.live) {
                    if (!ensure_receiver()) {
                        return;
                    }
                    p.rtl = rtl_settings(cfg);
                    p.power_offsets = automatic_power_offsets();
                } else {
                    if (meta.contains("sample_rate")) {
                        p.rate = meta.value("sample_rate").toInt();
                    }
                    if (meta.contains("tuner_offset_hz")) {
                        bool ok = false;
                        p.rtl.offset = meta.value("tuner_offset_hz").toInt(&ok);
                        if (!ok) {
                            throw std::runtime_error(
                                tr("Invalid tuner offset in the recording metadata file")
                                    .toStdString());
                        }
                    }
                    if (!dmr::RawFrontend::valid_rate(p.rate)) {
                        throw std::runtime_error(
                            tr("Invalid sample rate in the recording metadata file")
                                .toStdString());
                    }
                }
            } catch (const std::exception& e) {
                QMessageBox::warning(
                    this, tr("Reception"), QString::fromUtf8(e.what()));
                return;
            }
        }
        p.bandwidth = bw->value();
        p.rtl.rate = p.rate;
        if (seek) {
            const auto bytes = QFileInfo(path->text()).size();
            const auto pairs = bytes / (p.cu8 ? 2 : 8);
            if (p.live || !pairs) {
                return;
            }
            bool accepted = false;
            const auto seconds = QInputDialog::getDouble(
                this, tr("Jump in IQ replay"), tr("Seconds from file start"),
                0, 0, double(pairs) / p.rate, 3, &accepted);
            if (!accepted) {
                return;
            }
            p.replay_start_pair = std::min(uint64_t(pairs - 1),
                                           uint64_t(seconds * p.rate));
        }
        audio.close();
        audio_initialized = false;
        session.start(std::move(p));
        plots->set({});
        display();
    }
    void toggle_reception()
    {
        if (session.running()) {
            session.stop();
            audio.close();
            if (cohort_details) {
                cohort_details->restart();
            }
            display();
        } else {
            start();
        }
    }
    void toggle_capture()
    {
        if (session.capture_status().busy()) {
            session.stop_capture();
        } else {
            const auto stamp =
                QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz");
            const auto extension =
                capture_format == dmr::IqCaptureFormat::channel ? ".cf32"
                                                                : ".cu8";
            session.start_capture(QDir::current()
                                      .filePath("dmr-iq-" + stamp + extension)
                                      .toStdString(),
                                  capture_format);
        }
        controls();
    }
    QAudioDevice audio_device() const
    {
        if (!audio_preference.isEmpty()) {
            for (const auto& device : QMediaDevices::audioOutputs()) {
                if (device.id() == audio_preference) {
                    return device;
                }
            }
        }
        return QMediaDevices::defaultAudioOutput();
    }
    void reopen_audio()
    {
        audio.close();
        session.clear_audio();
        audio_output.clear();
        if (sound->isChecked() && session.running() &&
            session.audio_available) {
            watch_audio_devices();
            const auto device = audio_device();
            audio_output = device.id();
            audio.open(session.audio_mode(), device);
        }
    }
    void update_audio_menu()
    {
        outputs->clear();
        const auto available = QMediaDevices::audioOutputs();
        const auto chosen = std::find_if(
            available.begin(), available.end(), [&](const auto& device) {
                return device.id() == audio_preference;
            });
        auto add =
            [&](const QString& name, const QByteArray& id, bool checked) {
                auto* action = outputs->addAction(name);
                action->setCheckable(true);
                action->setData(id);
                audio_choices->addAction(action);
                action->setChecked(checked);
            };
        add(tr("System default"), {}, chosen == available.end());
        for (const auto& device : available) {
            add(device.description(),
                device.id(),
                device.id() == audio_preference);
        }
    }
    void watch_audio_devices()
    {
        if (devices) {
            return;
        }
        devices = std::make_unique<QMediaDevices>();
        connect(
            devices.get(), &QMediaDevices::audioOutputsChanged, this, [this] {
                update_audio_menu();
                if (audio_initialized && audio_output != audio_device().id()) {
                    reopen_audio();
                }
            });
    }
    void build_menus(QVBoxLayout* layout)
    {
        auto* menu = new QMenuBar(this);
        layout->setMenuBar(menu);
        auto* file = menu->addMenu(tr("&File"));
        open_action =
            file->addAction(tr("Open IQ file…"), this, &Window::open_iq_file);
        open_action->setShortcut(QKeySequence::Open);
        seek_action = file->addAction(tr("Jump in IQ replay…"), this, [this] {
            start(true);
        });
        seek_action->setObjectName("seekReplay");
        file->addSeparator();
        file->addAction(tr("Quit"), this, &QWidget::close)
            ->setShortcut(QKeySequence::Quit);
        auto* reception = menu->addMenu(tr("&Reception"));
        run_action =
            reception->addAction(tr("Start"), this, &Window::toggle_reception);
        capture_action = reception->addAction(
            tr("Start capture"), this, &Window::toggle_capture);
        capture_formats = reception->addMenu(tr("Capture format"));
        capture_formats->setObjectName("captureFormat");
        if (settings.value("gui/capture_format").toInt() ==
            int(dmr::IqCaptureFormat::channel)) {
            capture_format = dmr::IqCaptureFormat::channel;
        }
        auto* format_choices = new QActionGroup(capture_formats);
        format_choices->setExclusive(true);
        auto add_format = [&](const QString& name,
                              dmr::IqCaptureFormat format) {
            auto* action = capture_formats->addAction(name);
            action->setCheckable(true);
            format_choices->addAction(action);
            action->setChecked(capture_format == format);
            connect(action, &QAction::triggered, this, [this, format] {
                capture_format = format;
                settings.setValue("gui/capture_format", int(format));
            });
        };
        add_format(tr("Raw IQ"), dmr::IqCaptureFormat::raw);
        add_format(tr("Channel IQ"), dmr::IqCaptureFormat::channel);
        protocol_menu = reception->addMenu(tr("Protocol"));
        auto* protocols = new QActionGroup(protocol_menu);
        dmr_action = protocol_menu->addAction(QStringLiteral("DMR"));
        m17_action = protocol_menu->addAction(QStringLiteral("M17"));
        dmr_action->setObjectName("protocolDmr");
        m17_action->setObjectName("protocolM17");
        for (auto* action : {dmr_action, m17_action}) {
            action->setCheckable(true);
            protocols->addAction(action);
        }
        m17_action->setEnabled(dmr::M17Receiver::available());
        if (!m17_action->isEnabled()) {
            m17_action->setToolTip(tr("M17 support is unavailable in this build."));
            protocol_menu->setToolTipsVisible(true);
        }
        connect(dmr_action, &QAction::triggered, this, [this] {
            choose_protocol(dmr::Protocol::dmr);
        });
        connect(m17_action, &QAction::triggered, this, [this] {
            choose_protocol(dmr::Protocol::m17);
        });
        reception->addSeparator();
        receiver_action =
            reception->addAction(tr("Select RTL-SDR receiver…"), this, [this] {
                choose_receiver(false);
            });
        reception->addSeparator();
        auto* filter_menu = reception->addMenu(tr("Receive filter"));
        filter_choices = new QActionGroup(filter_menu);
        filter_choices->setExclusive(true);
        using dmr::ReceiveFilter;
        auto add_filter = [&](const QString& name,
                              const char* object_name,
                              ReceiveFilter filter) {
            auto* action = filter_menu->addAction(name);
            action->setObjectName(QLatin1String(object_name));
            action->setCheckable(true);
            filter_choices->addAction(action);
            action->setData(int(filter));
            connect(action, &QAction::triggered, this, [this, filter] {
                session.receive_filter = filter;
                settings.setValue(filter_key(), int(filter));
                if (cohort_details) {
                    cohort_details->restart();
                }
            });
        };
        add_filter(
            tr("Root raised cosine (0.2)"), "receiveRrc", ReceiveFilter::rrc);
        add_filter(
            tr("Raised cosine (0.5)"), "receiveRc", ReceiveFilter::rc_05);
        add_filter(
            tr("Root raised cosine (0.5)"), "receiveM17Rrc", ReceiveFilter::rrc_05);
        add_filter(tr("Bypass"), "rrcBypass", ReceiveFilter::bypass);
        track_action = reception->addAction(tr("Track decision levels"));
        track_action->setCheckable(true);
        connect(track_action, &QAction::toggled, this, [this](bool enabled) {
            session.tracking = enabled;
        });
        bind("tracking", track_action, "checked", &QAction::toggled);
        auto* view = menu->addMenu(tr("&View"));
        auto* center = view->addAction(tr("Center eye diagram and histogram"));
        center->setCheckable(true);
        center->setChecked(true);
        connect(center, &QAction::toggled, this, [this](bool enabled) {
            session.centered = enabled;
        });
        bind("center", center, "checked", &QAction::toggled);
        view->addAction(tr("Symbol level statistics…"), this, [this] {
            if (!level_details) {
                level_details =
                    std::make_unique<LevelDetails>(session, settings, this);
            }
            level_details->show();
            level_details->raise();
            level_details->activateWindow();
        })->setObjectName("showLevelDetails");
        view->addAction(tr("Symbol transition matrix…"), this, [this] {
            if (!cohort_details) {
                cohort_details = std::make_unique<CohortDetails>(
                    session, settings, [this] { display(); }, this);
                cohort_details->set_protocol(protocol);
            }
            cohort_details->show();
            cohort_details->raise();
            cohort_details->activateWindow();
        })->setObjectName("showCohortDetails");
        view->addAction(tr("FM measurements…"), this, [this] {
            show_fm_input();
        })->setObjectName("showFmDetails");
        view->addAction(tr("FM reference and residual…"), this, [this] {
            if (!fm_residual) {
                fm_residual = std::make_unique<FmResidualDialog>(settings, this);
            }
            if (!live()) {
                fm_residual->offer_recording(path->text());
            }
            fm_residual->show();
            fm_residual->raise();
            fm_residual->activateWindow();
        })->setObjectName("showFmResidual");
        auto* waterfall_3d = view->addAction(tr("3D Waterfall"));
        waterfall_3d->setCheckable(true);
        connect(waterfall_3d, &QAction::toggled, this,
                [this, waterfall_3d](bool enabled) {
                    if (!plots->set_waterfall_3d(enabled)) {
                        waterfall_3d->setChecked(false);
                        QMessageBox::information(
                            this, tr("3D Waterfall"),
                            tr("The 3D waterfall requires OpenGL 3.2."));
                    }
                });
        auto toggle = [&](QMenu* parent, const QString& label, QCheckBox* box) {
            auto* action = parent->addAction(label);
            action->setCheckable(true);
            action->setChecked(box->isChecked());
            connect(action, &QAction::toggled, box, &QCheckBox::setChecked);
            connect(box, &QCheckBox::toggled, action, &QAction::setChecked);
        };
        auto* audio_menu = menu->addMenu(tr("&Audio"));
        toggle(audio_menu, tr("Enable audio"), sound);
        outputs = audio_menu->addMenu(tr("Output device"));
        outputs->setObjectName("audioOutputMenu");
        audio_choices = new QActionGroup(outputs);
        audio_choices->setExclusive(true);
        audio_preference = settings.value("gui/audio_device").toByteArray();
        connect(audio_choices,
                &QActionGroup::triggered,
                this,
                [this](QAction* selected) {
                    audio_preference = selected->data().toByteArray();
                    settings.setValue("gui/audio_device", audio_preference);
                    if (audio_output != audio_device().id()) {
                        reopen_audio();
                    }
                });
        connect(outputs, &QMenu::aboutToShow, this, [this] {
            watch_audio_devices();
            update_audio_menu();
        });
        // Give the submenu an initial entry so Qt can open it before enumeration.
        outputs->addAction(tr("System default"))->setEnabled(false);
        auto* extras = menu->addMenu(tr("&Tools"));
        calibrate_action = extras->addAction(
            tr("Calibrate power…"), this, &Window::calibrate_power);
        calibrate_action->setObjectName("calibratePower");
        extras
            ->addAction(tr("Edit configuration…"),
                        this,
                        [this] {
                            ConfigDialog(settings, this).exec();
                        })
            ->setObjectName("editConfiguration");
        menu->addMenu(tr("&Help"))
            ->addAction(tr("About DMR Analyzer"), this, [this] {
                const auto author = QStringLiteral("Matthias Welwarsky");
                QMessageBox::about(
                    this,
                    tr("About DMR Analyzer"),
                    tr("DMR Air Interface Analyzer %1")
                            .arg(QCoreApplication::applicationVersion()) +
                        "\n\n" +
                        tr("Analyzes DMR 4FSK signals from a live RTL-SDR "
                           "receiver or recorded IQ files.") +
                        "\n\n" + tr("Written by %1").arg(author) + "\n" +
                        tr("Copyright © %1 %2").arg("2026", author) + "\n" +
                        tr("Licensed under GPL-3.0-or-later."));
            });
    }
    void open_iq_file()
    {
        file_selected(QFileDialog::getOpenFileName(this, tr("Open IQ file")));
    }
    static QGridLayout* informationGrid(QGroupBox* panel)
    {
        auto* grid = new QGridLayout(panel);
        grid->setContentsMargins(6, 6, 6, 6);
        grid->setColumnStretch(0, 1);
        grid->setHorizontalSpacing(2);
        grid->setVerticalSpacing(1);
        return grid;
    }
    void build_reception_info()
    {
        auto* grid = informationGrid(reception_info);
        grid->setColumnStretch(1, 3);
        int row = 0;
        auto add = [&](const QString& name, QLabel* value) {
            auto* label = new QLabel(name);
            label->setWordWrap(true);
            value->setWordWrap(true);
            value->setTextFormat(Qt::PlainText);
            value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            grid->addWidget(label, row, 0);
            grid->addWidget(value, row++, 1);
            return label;
        };
        add(tr("Status"), state);
        add(tr("Sync status"), sync_state);
        sync_state->setObjectName("syncStatus");
        sync_pattern_label = add(tr("Sync pattern"), sync_pattern);
        sync_pattern->setObjectName("syncPattern");
        auto add_detail = [&](auto& rows, const QString& name, QLabel* value) {
            auto* label = add(name, value);
            rows.push_back(label);
            rows.push_back(value);
            return label;
        };
        for (std::size_t i = 0; i < slot_info.size(); ++i) {
            auto& lane = slot_info[i];
            lane.state = new QLabel;
            lane.destination = new QLabel;
            lane.source = new QLabel;
            auto* title = add_detail(
                dmr_rows, QStringLiteral("TS%1").arg(i + 1), lane.state);
            auto font = title->font();
            font.setBold(true);
            title->setFont(font);
            lane.destination_label =
                add_detail(dmr_rows, tr("Destination"), lane.destination);
            add_detail(dmr_rows, tr("Source ID"), lane.source);
        }
        slot_info[1].source->setObjectName("ts2");
        add_detail(m17_rows, tr("LSF CRC"), m17_crc);
        add_detail(m17_rows, tr("Source callsign"), m17_source);
        add_detail(m17_rows, tr("Destination callsign"), m17_destination);
        m17_crc->setObjectName("m17Crc");
        m17_source->setObjectName("m17Source");
        m17_destination->setObjectName("m17Destination");
        m17_packet_crc_label = add(tr("Packet CRC"), m17_packet_crc);
        m17_message_label = add(tr("Message"), m17_message);
        m17_data_label = add(tr("Stream data"), m17_data);
        m17_packet_crc->setObjectName("m17PacketCrc");
        m17_message->setObjectName("m17Message");
        m17_data->setObjectName("m17StreamData");
        m17_message->setTextInteractionFlags(Qt::TextSelectableByMouse);
    }
    QWidget* measurement_panel()
    {
        auto* panel = new QGroupBox(tr("Measurements"));
        auto* grid = informationGrid(panel);
        int row = 0;
        auto heading = [&](const QString& text,
                           int column,
                           int span,
                           Qt::Alignment alignment) {
            auto* label = new QLabel(text);
            auto font = label->font();
            font.setBold(true);
            label->setFont(font);
            grid->addWidget(label, row, column, 1, span, alignment);
        };
        auto section = [&](const QString& title) {
            heading(title, 0, 4, Qt::AlignLeft);
            ++row;
        };
        auto add = [&](Measurement id,
                       const QString& name,
                       const QString& unit = QString(),
                       std::optional<Measurement> right = {}) {
            auto* label = new QLabel(name);
            label->setWordWrap(true);
            grid->addWidget(label, row, 0);
            auto value = [&](Measurement field, int column) {
                auto* cell = new QLabel(QStringLiteral("—"));
                cell->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
                cell->setToolTip(name);
                measurement_values[field] = cell;
                grid->addWidget(cell, row, column);
            };
            value(id, right ? 1 : 2);
            if (right) {
                value(*right, 2);
            }
            auto* units = new QLabel(unit);
            grid->addWidget(units, row, 3);
            ++row;
            if (id == lost_frames) {
                m17_rows.insert(
                    m17_rows.end(), {label, measurement_values[id], units});
            } else if (id == snr) {
                dmr_rows.insert(
                    dmr_rows.end(), {label, measurement_values[id], units});
            }
            return label;
        };
        section(tr("Signal"));
        add(elapsed, tr("Elapsed time"), "s");
        // Discretionary hyphens allow these labels to fit a narrower column.
        add(correlation, tr("Sync corre\u00adlation"));
        add(sync_ber, tr("Sync BER"), "%");
        measurement_values[sync_ber]->setObjectName("syncBer");
        payload_ber_label = add(voice_ber, tr("Voice BER"), "%");
        measurement_values[voice_ber]->setObjectName("voiceBer");
        add(lost_frames, tr("Lost frames"));
        measurement_values[lost_frames]->setObjectName("m17LostFrames");
        measurement_values[lost_frames]->setToolTip(tr(
            "Missing frame syncs between received M17 frames."));
        add(snr, tr("Channel SNR"), "dB");
        measurement_values[snr]->setObjectName("channelSnr");
        measurement_values[snr]->setToolTip(tr(
            "Estimated from the current signal and the noise measured during pauses. "
            "The display updates while the sync status is “Sync locked · measuring” and holds the last estimate otherwise."));
        section(tr("Modulation"));
        add(carrier_offset, tr("Carrier offset"), "Hz");
        add(symmetric_inner, tr("Sym. fit (in / out)"), "Hz", symmetric_outer);
        add(rms, tr("RMS (Hz / rel.)"), {}, relative_rms);
        add(lower_inner, tr("Inner tones (− / +)"), "Hz", upper_inner);
        add(lower_outer, tr("Outer tones (− / +)"), "Hz", upper_outer);
        add(asymmetry, tr("Pair-center asym\u00admetry"), "Hz");
        grid->addWidget(modulation_status, row, 0, 1, 4);
        modulation_status->setWordWrap(true);
        measurement_values[lower_outer]->setObjectName("lowerOuterTone");
        measurement_values[upper_outer]->setObjectName("upperOuterTone");
        measurement_values[asymmetry]->setObjectName("pairAsymmetry");
        measurement_values[elapsed]->setObjectName("elapsedTime");
        return panel;
    }
    void ensure_fm_details()
    {
        if (!fm_details) {
            fm_details = std::make_unique<FmDetails>(
                session, settings, [this] { display(); }, this);
        }
        fm_details->set_wide_available(!channel_file());
    }

    void show_fm_input()
    {
        ensure_fm_details();
        fm_details->show();
        fm_details->raise();
        fm_details->activateWindow();
    }

    void display_measurements(const dmr::DisplayFrame* frame)
    {
        std::array<QString, measurement_count> values;
        const auto number_locale = locale();
        auto measure = [&](Measurement id,
                           double value,
                           int precision,
                           bool signed_value = false) {
            if (!std::isfinite(value)) {
                return;
            }
            if (signed_value) {
                value = std::round(value * 10) / 10;
                if (value == 0) {
                    value = 0;
                }
                if (value > 0) {
                    values[id] = number_locale.positiveSign();
                }
            }
            values[id] += number_locale.toString(value, 'f', precision);
        };
        bool held = false;
        if (frame) {
            measure(elapsed, frame->elapsed_samples / 48000., 1);
            const auto& readings = frame->measurements;
            if (readings.correlation) {
                measure(correlation, *readings.correlation, 3);
            }
            if (readings.sync_ber) {
                measure(sync_ber, *readings.sync_ber * 100., 2);
            }
            if (readings.voice_ber) {
                measure(voice_ber, *readings.voice_ber * 100., 2);
            }
            if (frame->m17) {
                const auto& status = *frame->m17;
                if (status.bert_bits) {
                    measure(voice_ber,
                            100. * status.bert_errors / status.bert_bits, 2);
                }
                if (status.sync_bits) {
                    values[lost_frames] =
                        number_locale.toString(qulonglong(status.lost_frames));
                }
            }
            if (readings.snr) {
                measure(snr, *readings.snr, 1);
            }
            const auto& m = readings.modulation;
            if (m.symbols >= 256 && m.inner > 0) {
                measure(carrier_offset, m.offset, 1);
                measure(symmetric_inner, m.inner, 1);
                measure(symmetric_outer, m.outer(), 1);
                measure(rms, m.rms, 1);
                measure(relative_rms, m.relative, 3);
                held = !m.valid;
            }
            if (m.tones) {
                const auto& tones = *m.tones;
                const double center = tones.center_hz();
                constexpr Measurement tone_rows[] = {
                    lower_outer, lower_inner, upper_inner, upper_outer};
                for (std::size_t i = 0; i < tones.hz.size(); ++i) {
                    measure(tone_rows[i], tones.hz[i] - center, 1, true);
                }
                measure(asymmetry, tones.asymmetry_hz(), 1, true);
            }
        }
        for (std::size_t i = 0; i < values.size(); ++i) {
            measurement_values[i]->setText(
                values[i].isEmpty() ? QStringLiteral("—") : values[i]);
        }
        modulation_status->setVisible(held);
    }
    void display()
    {
        const auto title = m17_mode() ? tr("M17 Analysis") : tr("DMR Analysis");
        if (analysis_tabs->tabText(0) != title) {
            analysis_tabs->setTabText(0, title);
        }
        auto f = session.snapshot();
        if (f && bool(f->m17) != m17_mode()) {
            f.reset();
        }
        const auto cohort = session.cohort_request.load();
        plots->set(f, cohort);
        if (level_details) {
            level_details->update_reading(f.get(), protocol);
        }
        if (cohort_details) {
            cohort_details->update_reading(f.get(), cohort);
        }
        const auto* view = analysis_tabs->currentWidget();
        if (fm_details && (fm_details->isVisible() || view == fm_tabs || view == fm_sweep)) {
            fm_details->set_wide_available(!channel_file());
            if (fm_details->isVisible()) {
                fm_details->update_reading(f.get(), session.fm_request.load());
            }
        }
        fm_scope->update_reading(f.get());
        fm_spectrum->update_reading();
        fm_sweep->update_reading();
        reception_info->setTitle(live() ? tr("Reception status")
                                        : tr("Replay information"));
        state->setText(session_message(session.state()));
        controls();
        if (session.running() && session.audio_available &&
            !audio_initialized) {
            audio_initialized = true;
            if (sound->isChecked()) {
                watch_audio_devices();
                const auto device = audio_device();
                audio_output = device.id();
                audio.open(session.audio_mode(), device);
            }
        }
        sound->setToolTip(!sound->isChecked()       ? tr("Muted")
                          : session.audio_available ? audio.status
                          : f ? tr("No audio decoder installed")
                              : QString{});
        display_measurements(f.get());
        const auto missing = QStringLiteral("—");
        sync_state->setText(!f             ? missing
                            : f->measuring ? tr("Sync locked · measuring")
                            : f->locked    ? tr("Sync locked")
                                           : tr("Searching"));
        sync_pattern->setText(f && !f->pattern.empty()
                                  ? QString::fromStdString(f->pattern)
                                  : missing);
        const bool showing_m17 = m17_mode();
        for (auto* widget : dmr_rows) {
            widget->setVisible(!showing_m17);
        }
        for (auto* widget : m17_rows) {
            widget->setVisible(showing_m17);
        }
        sync_pattern_label->setText(showing_m17 ? tr("Frame type")
                                               : tr("Sync pattern"));
        payload_ber_label->setText(showing_m17 ? tr("BERT BER") : tr("Voice BER"));
        measurement_values[sync_ber]->setToolTip(showing_m17
            ? tr("Bit errors in accepted M17 frame sync words.")
            : tr("Estimated from bit errors in the last 64 accepted DMR sync words. "
                 "Only sync words detected without fallback smoothing are counted."));
        measurement_values[voice_ber]->setToolTip(showing_m17
            ? tr("Decoded PRBS9 bit errors after sequence synchronization.")
            : tr("Estimated from the protected voice bits reported by the audio decoder "
                 "across the last 120 measured frames. Requires a plugin with bit error statistics."));
        if (showing_m17) {
            display_m17(f ? &*f->m17 : nullptr, missing);
        } else {
            for (auto* widget : {m17_packet_crc, m17_message, m17_data,
                                 m17_packet_crc_label, m17_message_label,
                                 m17_data_label}) {
                widget->hide();
            }
        }
        const dmr::SlotRow empty;
        for (std::size_t i = 0; i < slot_info.size(); ++i) {
            const auto& r = f ? f->lanes[i] : empty;
            auto& lane = slot_info[i];
            lane.state->setText(f ? reception_label(r.state) : missing);
            lane.destination_label->setText(
                !r.destination ? tr("Destination")
                : r.destination->kind == dmr::DestinationKind::individual
                    ? tr("Individual to")
                    : tr("TG"));
            lane.destination->setText(
                r.destination ? QString::number(r.destination->id) : missing);
            auto text = r.source ? QString::number(*r.source) : missing;
            if (!r.talker_alias.empty()) {
                text += QStringLiteral(", TA: ") +
                        QString::fromStdString(r.talker_alias);
            }
            lane.source->setText(text);
        }
    }
    void display_m17(const dmr::M17Status* status, const QString& missing)
    {
        QString type = missing;
        if (status && status->sync_bits) {
            switch (status->frame) {
            case dmr::M17FrameType::link_setup:
                type = tr("Link setup");
                break;
            case dmr::M17FrameType::stream:
                type = tr("Stream");
                break;
            case dmr::M17FrameType::packet:
                type = tr("Packet");
                break;
            case dmr::M17FrameType::bert:
                type = QStringLiteral("BERT");
                break;
            case dmr::M17FrameType::end:
                type = tr("End of transmission");
                break;
            }
        }
        sync_pattern->setText(type);
        const bool have_link = status && status->link;
        const bool valid = have_link && status->link->crc_ok;
        m17_crc->setText(have_link ? (valid ? tr("Valid") : tr("Invalid"))
                                  : missing);
        m17_source->setText(valid ? QString::fromStdString(status->link->source)
                                  : missing);
        m17_destination->setText(valid
            ? QString::fromStdString(status->link->destination) : missing);
        const bool packet = status && status->packet;
        const bool message = packet && !status->packet->text.empty();
        const bool data = status && !status->stream_data.empty();
        m17_packet_crc->setVisible(packet);
        m17_packet_crc_label->setVisible(packet);
        m17_message->setVisible(message);
        m17_message_label->setVisible(message);
        m17_data->setVisible(data);
        m17_data_label->setVisible(data);
        if (packet) {
            m17_packet_crc->setText(status->packet->crc_ok ? tr("Valid")
                                                          : tr("Invalid"));
        }
        if (message) {
            m17_message->setText(QString::fromStdString(status->packet->text));
        }
        if (data) {
            m17_data->setText(QString::fromStdString(status->stream_data));
        }
    }
    template <class Widget, class Signal>
    void bind(const QString& key,
              Widget* widget,
              const char* property,
              Signal changed)
    {
        const QString name = "gui/" + key;
        if (settings.contains(name)) {
            widget->setProperty(property, settings.value(name));
        }
        settings.setValue(name, widget->property(property));
        connect(widget, changed, this, [this, name, widget, property] {
            settings.setValue(name, widget->property(property));
        });
    }

protected:
    void closeEvent(QCloseEvent* event) override
    {
        session.stop();
        audio.close();
        if (cohort_details) {
            cohort_details->close();
        }
        if (fm_details) {
            fm_details->close();
        }
        settings.setValue("gui/window_geometry", saveGeometry());
        settings.sync();
        QWidget::closeEvent(event);
    }

public:
    explicit Window(const QString& file)
    {
        source->setObjectName("source");
        select_receiver->setObjectName("selectReceiver");
        gain->setObjectName("rfGain");
        ifgain->setObjectName("ifGain");
        path->setObjectName("inputFile");
        run->setObjectName("start");
        slot->setObjectName("timeslot");
        run->setAutoDefault(true);
        capture_button->setObjectName("captureIq");
        state->setObjectName("receptionState");
        gate->setObjectName("triggerThreshold");
        reception_info->setObjectName("receptionInfo");
        setWindowTitle(tr("DMR Air Interface Analyzer"));
        resize(1420, 880);
        auto* outer = new QVBoxLayout(this);
        auto* layout = new QHBoxLayout;
        outer->addLayout(layout);
        auto* views = new QTabWidget;
        analysis_tabs = views;
        views->setObjectName("analysisTabs");
        fm_tabs = new QTabWidget;
        fm_tabs->setObjectName("fmAnalysisTabs");
        fm_scope = new FmScopePanel(session, settings, [this] { show_fm_input(); });
        fm_spectrum = new FmSpectrumPanel(session, settings, [this] { show_fm_input(); });
        fm_sweep = new FmSweepPanel(session, settings, [this] { show_fm_input(); });
        fm_tabs->addTab(fm_scope, tr("Oscilloscope"));
        fm_tabs->addTab(fm_spectrum, tr("Baseband spectrum"));
        views->addTab(plots, tr("DMR Analysis"));
        views->addTab(fm_tabs, tr("FM Analysis"));
        views->addTab(fm_sweep, tr("Transfer Analysis"));
        const auto select_fm_view = [this] {
            const bool active = analysis_tabs->currentWidget() == fm_tabs;
            const bool transfer = analysis_tabs->currentWidget() == fm_sweep;
            const bool spectrum = active && fm_tabs->currentWidget() == fm_spectrum;
            if (active || transfer) {
                ensure_fm_details();
            }
            if (fm_details) {
                fm_details->set_scope_active(active || transfer);
            }
            const bool scope = active && fm_tabs->currentWidget() == fm_scope;
            if (fm_scope->is_active() != scope) {
                fm_scope->set_active(scope);
            }
            if (!spectrum) {
                fm_spectrum->set_active(false);
            }
            if (!transfer) {
                fm_sweep->set_active(false);
            }
            if (spectrum) {
                fm_spectrum->set_active(true);
            }
            if (transfer) {
                fm_sweep->set_active(true);
            }
            display();
        };
        connect(views, &QTabWidget::currentChanged, this, select_fm_view);
        connect(fm_tabs, &QTabWidget::currentChanged, this, select_fm_view);
        layout->addWidget(views, 2);
        auto* panel = new QWidget;
        auto* column = new QVBoxLayout(panel);
        auto* scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setWidget(panel);
        layout->addWidget(scroll, 1);
        auto* group = new QGroupBox(tr("Reception"));
        auto* form = new QFormLayout(group);
        column->addWidget(group);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setVerticalSpacing(std::max(0, form->verticalSpacing()) +
                                 sidebar_spacing_increment);
        for (auto* box : {source, gain, ifgain, slot}) {
            box->setSizeAdjustPolicy(
                QComboBox::AdjustToMinimumContentsLengthWithIcon);
            box->setMinimumContentsLength(8);
        }
        source->setMinimumContentsLength(5);
        source->addItems({"RTL-SDR",
                          tr("Channel IQ file · 64 kS/s cf32"),
                          tr("Raw IQ file · cu8"),
                          tr("Raw IQ file · cf32"),
                          tr("Channel IQ file · 48 kS/s cf32")});
        const auto saved_receiver = settings.value("gui/sdr_label").toString();
        if (!saved_receiver.isEmpty()) {
            source->setItemText(0, tr("RTL-SDR · %1").arg(saved_receiver));
        }
        auto* sources = new QHBoxLayout;
        select_receiver->setText(QStringLiteral("SDR…"));
        select_receiver->setToolTip(tr("Select SDR…"));
        select_receiver->setAccessibleName(select_receiver->toolTip());
        sources->addWidget(source, 1);
        sources->addWidget(select_receiver);
        form->addRow(tr("Source"), sources);
        auto* files = new QHBoxLayout;
        files->addWidget(path);
        files->addWidget(browse);
        form->addRow(tr("File"), files);
        freq->setDecimals(6);
        freq->setRange(1, 2000);
        freq->setSingleStep(.000250);
        freq->setValue(438.3125);
        form->addRow(tr("Channel (MHz)"), freq);
        bw->setRange(6000, 16000);
        bw->setSingleStep(500);
        bw->setValue(12000);
        form->addRow(tr("RX bandwidth (Hz)"), bw);
        gain->setPlaceholderText(tr("After starting"));
        ifgain->setPlaceholderText(gain->placeholderText());
        form->addRow(tr("RF gain (dB)"), gain);
        form->addRow(tr("E4000 IF (dB)"), ifgain);
        bool rf_ok = false;
        bool if_ok = false;
        const double saved_rf =
            settings.value("gui/rf_gain_db").toDouble(&rf_ok);
        const bool has_if_total = settings.contains("gui/if_gain_total_db");
        const int saved_if =
            settings
                .value(has_if_total ? "gui/if_gain_total_db" : "gui/if_gain_db")
                .toInt(&if_ok);
        if (rf_ok && std::isfinite(saved_rf) && saved_rf >= -10 &&
            saved_rf <= 100) {
            rf_requested = int(std::lround(saved_rf * 10));
        }
        if (if_ok && saved_if >= 3 && saved_if <= 56) {
            if_requested = has_if_total
                               ? saved_if
                               : dmr::RtlInput::legacy_if_gain_total(saved_if);
        }
        settings.setValue("gui/if_gain_total_db", if_requested);
        gate->setRange(-140, 0);
        gate->setValue(-75);
        form->addRow(tr("Trigger threshold (dBFS)"), gate);
        auto* receive_buttons = new QHBoxLayout;
        receive_buttons->addWidget(run);
        receive_buttons->addWidget(capture_button);
        column->addLayout(receive_buttons);
        receive_buttons->setSpacing(receive_buttons->spacing());
        capture_state->setWordWrap(true);
        capture_state->setTextFormat(Qt::PlainText);
        column->addWidget(capture_state);
        slot->addItems(
            {tr("Auto"), "TS1", "TS2", tr("Both"), tr("Both - Downmix")});
        slot->setCurrentIndex(2);
        auto* audio_row = new QFormLayout;
        audio_row->setRowWrapPolicy(QFormLayout::WrapLongRows);
        audio_row->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        audio_row->addRow(sound, slot);
        column->addLayout(audio_row);
        audio_row->setHorizontalSpacing(audio_row->horizontalSpacing());
        audio_row->setVerticalSpacing(
            std::max(0, audio_row->verticalSpacing()) +
            sidebar_spacing_increment);
        sound->setChecked(true);
        build_reception_info();
        column->addWidget(reception_info);
        modulation_status->setText(tr("Modulation readings held"));
        column->addWidget(measurement_panel());
        column->addStretch();
        column->setSpacing(std::max(0, column->spacing()) +
                           sidebar_spacing_increment);
        build_menus(outer);
        choose_protocol(dmr::Protocol::dmr);
        connect(browse, &QPushButton::clicked, this, &Window::open_iq_file);
        connect(path, &QLineEdit::editingFinished, this, [this] {
            if (!live() && !session.running() && path->text() != selected_file) {
                file_selected(path->text());
            }
        });
        connect(select_receiver, &QToolButton::clicked, this, [this] {
            choose_receiver(false);
        });
        connect(source, &QComboBox::currentIndexChanged, this, [this] {
            controls();
        });
        connect(run, &QPushButton::clicked, this, &Window::toggle_reception);
        connect(capture_button,
                &QPushButton::clicked,
                this,
                &Window::toggle_capture);
        // Apply typed numbers when committed; arrow steps still act immediately.
        for (QAbstractSpinBox* box :
             std::array<QAbstractSpinBox*, 3>{freq, bw, gate}) {
            box->setKeyboardTracking(false);
        }
        connect(freq, &QDoubleSpinBox::valueChanged, this, [this](double mhz) {
            session.frequency = uint32_t(std::llround(mhz * 1e6));
        });
        connect(bw, &QSpinBox::valueChanged, this, [this](int hz) {
            session.bandwidth = hz;
        });
        connect(gain, &QComboBox::currentIndexChanged, this, [this](int item) {
            if (item < 0) {
                return;
            }
            rf_requested = gain->itemData(item).toInt();
            session.rf_gain = rf_requested;
            settings.setValue("gui/rf_gain_db", rf_requested / 10.);
        });
        connect(
            ifgain, &QComboBox::currentIndexChanged, this, [this](int item) {
                if (item < 0) {
                    return;
                }
                if_requested = ifgain->itemData(item).toInt();
                session.if_gain = if_requested;
                settings.setValue("gui/if_gain_total_db", if_requested);
            });
        connect(slot, &QComboBox::currentIndexChanged, this, [this](int s) {
            session.selection = s;
            reopen_audio();
        });
        connect(gate, &QSpinBox::valueChanged, this, [this](int v) {
            session.threshold = v;
        });
        connect(sound, &QCheckBox::toggled, this, &Window::reopen_audio);
        connect(&pump, &QTimer::timeout, this, [this] {
            audio.pump(session);
        });
        pump.start(10);
        connect(&refresh, &QTimer::timeout, this, [this] {
            display();
        });
        refresh.start(scale.update_interval_ms);
        bind("source", source, "currentIndex", &QComboBox::currentIndexChanged);
        bind("file", path, "text", &QLineEdit::textChanged);
        bind("frequency_mhz", freq, "value", &QDoubleSpinBox::valueChanged);
        bind("rx_bandwidth_hz", bw, "value", &QSpinBox::valueChanged);
        bind("threshold_dbfs", gate, "value", &QSpinBox::valueChanged);
        bind("timeslot", slot, "currentIndex", &QComboBox::currentIndexChanged);
        bind("audio", sound, "checked", &QCheckBox::toggled);
        restoreGeometry(settings.value("gui/window_geometry").toByteArray());
        controls();
        display();
        if (!file.isEmpty()) {
            source->setCurrentIndex(1);
            file_selected(file);
            start();
        } else {
            if (!live() && !path->text().isEmpty() &&
                metadata(path->text()).contains("protocol")) {
                file_selected(path->text());
            }
            run->setFocus(Qt::OtherFocusReason);
        }
    }
};
