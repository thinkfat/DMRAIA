#include "../gui/window.hpp"

#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QThread>

#include <chrono>
#include <cstdio>
#include <vector>

namespace {
bool test_configuration(Window& window, QSettings& settings)
{
    auto* action = window.findChild<QAction*>("editConfiguration");
    if (!action) {
        return false;
    }
    settings.setValue("custom/test_value", 42);
    auto edit = [&](bool save) {
        bool valid = false;
        QTimer::singleShot(0, &window, [&] {
            auto* dialog =
                qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog || dialog->objectName() != "configuration") {
                return;
            }
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            auto* rate = dialog->findChild<QSpinBox*>("sampleRate");
            auto* offset = dialog->findChild<QSpinBox*>("tunerOffset");
            auto* save_button = buttons->button(QDialogButtonBox::Save);
            rate->setValue(500000);
            if (save_button->isEnabled()) {
                dialog->reject();
                return;
            }
            rate->setValue(225001);
            if (save_button->isEnabled()) {
                dialog->reject();
                return;
            }
            offset->setValue(80000);
            valid = save_button->isEnabled();
            if (valid && save) {
                save_button->click();
            } else {
                dialog->reject();
            }
        });
        action->trigger();
        settings.sync();
        return valid;
    };
    if (!edit(false) || settings.value("sdr/sample_rate").toInt() != 300000) {
        return false;
    }
    if (!edit(true) || settings.value("sdr/sample_rate").toInt() != 225001 ||
        settings.value("sdr/tuner_offset_hz").toInt() != 80000 ||
        settings.value("custom/test_value").toInt() != 42) {
        return false;
    }
    settings.setValue("sdr/sample_rate", 300000);
    settings.setValue("sdr/tuner_offset_hz", 96000);
    settings.sync();
    return true;
}

bool test_receiver_selection(Window& window, QSettings& settings)
{
    auto* select = window.findChild<QToolButton*>("selectReceiver");
    auto* source = window.findChild<QComboBox*>("source");
    auto* start = window.findChild<QPushButton*>("start");
    auto* capture = window.findChild<QPushButton*>("captureIq");
    if (!select || !source || !start || !capture) {
        return false;
    }
    qputenv("RTL_FIXTURE_RECEIVERS", "two");
    QTimer::singleShot(0, &window, [&] {
        auto* dialog =
            qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog || dialog->objectName() != "receiverSelection") {
            return;
        }
        auto* list = dialog->findChild<QListWidget*>("rtlReceivers");
        if (!list || list->count() != 2) {
            dialog->reject();
            return;
        }
        list->setCurrentRow(1);
        dialog->findChild<QDialogButtonBox*>()
            ->button(QDialogButtonBox::Apply)
            ->click();
    });
    select->click();
    if (!source->currentText().contains("fixture receiver 2") ||
        !settings.value("gui/sdr_identity").toStringList().contains("2")) {
        return false;
    }
    qputenv("RTL_FIXTURE_RECEIVERS", "reordered");
    start->click();
    QElapsedTimer timer;
    timer.start();
    while (!capture->isEnabled() && timer.elapsed() < 3000) {
        QApplication::processEvents();
        QThread::msleep(10);
    }
    if (!capture->isEnabled() || select->isEnabled()) {
        return false;
    }
    start->click();
    qunsetenv("RTL_FIXTURE_RECEIVERS");
    bool asked = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog =
            qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (dialog && dialog->objectName() == "receiverSelection") {
            asked = true;
            dialog->reject();
        }
    });
    start->click();
    return asked && start->text() == "Start";
}

bool capture_failure(int line)
{
    std::fprintf(stderr,
                 "Capture check failed at test_power_calibration.cpp:%d\n",
                 line);
    return false;
}

bool test_capture(Window& window)
{
    auto* run = window.findChild<QPushButton*>("start");
    auto* capture = window.findChild<QPushButton*>("captureIq");
    auto* format = window.findChild<QMenu*>("captureFormat");
    auto* bypass = window.findChild<QAction*>("rrcBypass");
    auto* rc = window.findChild<QAction*>("receiveRc");
    auto* gain = window.findChild<QComboBox*>("rfGain");
    auto wait = [](auto ready) {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 3000) {
            QApplication::processEvents();
            if (ready()) {
                return true;
            }
            QThread::msleep(10);
        }
        return capture_failure(__LINE__);
    };
    if (!run || !capture || !format || !bypass || !rc || !gain ||
        capture->isEnabled() || bypass->isChecked()) {
        return capture_failure(__LINE__);
    }
    const auto formats = format->actions();
    if (formats.size() != 2 || formats[0]->text() != "Raw IQ" ||
        !formats[0]->isChecked() || formats[1]->text() != "Channel IQ") {
        return capture_failure(__LINE__);
    }
    const QDir output = QDir::current();
    auto recordings = [&](const QString& extension) {
        return output.entryList({"dmr-iq-*." + extension}, QDir::Files);
    };
    run->click();
    if (!wait([&] {
            return capture->isEnabled();
        }) ||
        !bypass->isEnabled() || !rc->isEnabled()) {
        return capture_failure(__LINE__);
    }
    auto switch_during_capture = [&](const QString& extension,
                                     QAction* filter) {
        const auto path = output.filePath(recordings(extension).front());
        const auto size = QFileInfo(path).size();
        filter->trigger();
        return filter->isChecked() && wait([&] {
                   return capture->text() == "Stop capture" &&
                          QFileInfo(path).size() > size;
               });
    };
    capture->click();
    if (gain->isEnabled() || format->menuAction()->isEnabled() ||
        capture->text() != "Stop capture") {
        return capture_failure(__LINE__);
    }
    if (!wait([&] {
            const auto files = recordings("cu8");
            return files.size() == 1 &&
                   QFileInfo(output.filePath(files.front())).size() > 8192;
        }) ||
        !switch_during_capture("cu8", bypass)) {
        return capture_failure(__LINE__);
    }
    capture->click();
    if (!wait([&] {
            return capture->text() == "Start capture";
        }) ||
        run->text() != "Stop") {
        return capture_failure(__LINE__);
    }
    const auto first = output.filePath(recordings("cu8").front());
    QFile data(first);
    QFile sidecar(first + ".txt");
    if (!data.open(QIODevice::ReadOnly) || data.size() % 2 ||
        data.read(2) != QByteArray::fromHex("9080") ||
        !sidecar.open(QIODevice::ReadOnly)) {
        return capture_failure(__LINE__);
    }
    const auto info = sidecar.readAll();
    if (!info.contains("format=cu8\n") ||
        !info.contains("protocol=dmr\n") ||
        !info.contains("sample_rate=300000\n") ||
        !info.contains("channel_hz=438312500\n") ||
        !info.contains("tuner_offset_hz=96000\n") ||
        !info.contains("rf_gain_db=19.2\n") ||
        !info.contains("if_gain_db=30\n")) {
        return capture_failure(__LINE__);
    }

    if (!format->menuAction()->isEnabled()) {
        return capture_failure(__LINE__);
    }
    formats[1]->trigger();
    if (!formats[1]->isChecked() || formats[0]->isChecked()) {
        return capture_failure(__LINE__);
    }
    capture->click();
    if (format->menuAction()->isEnabled() ||
        capture->text() != "Stop capture") {
        return capture_failure(__LINE__);
    }
    if (!wait([&] {
            const auto files = recordings("cf32");
            return files.size() == 1 &&
                   QFileInfo(output.filePath(files.front())).size() > 8192;
        }) ||
        !switch_during_capture("cf32", rc) || bypass->isChecked()) {
        return capture_failure(__LINE__);
    }
    run->click();
    if (capture->isEnabled() || capture->text() != "Start capture" ||
        recordings("cu8").size() != 1 || recordings("cf32").size() != 1) {
        return capture_failure(__LINE__);
    }

    const auto channel_file = output.filePath(recordings("cf32").front());
    QFile channel_data(channel_file);
    QFile channel_sidecar(channel_file + ".txt");
    if (!channel_data.open(QIODevice::ReadOnly) ||
        channel_data.size() % (2 * sizeof(float)) ||
        !channel_sidecar.open(QIODevice::ReadOnly) || !data.seek(0)) {
        return capture_failure(__LINE__);
    }
    const auto channel_info = channel_sidecar.readAll();
    if (!channel_info.contains("format=cf32\ninput_profile=channel\n") ||
        !channel_info.contains("protocol=dmr\n") ||
        !channel_info.contains("sample_rate=64000\n") ||
        !channel_info.contains("source_sample_rate=300000\n")) {
        return capture_failure(__LINE__);
    }

    // Both captures restart the deterministic USB fixture at the same sample.
    const auto raw = data.read(8192);
    std::vector<float> input;
    for (unsigned char sample : raw) {
        input.push_back((sample - 127.5f) / 128.f);
    }
    dmr::RawFrontend frontend(300000, 96000);
    std::vector<float> expected;
    frontend.process(input.data(), input.size() / 2, expected);
    const auto size = qsizetype(expected.size() * sizeof(float));
    if (channel_data.read(size) !=
        QByteArray(reinterpret_cast<const char*>(expected.data()), size)) {
        return capture_failure(__LINE__);
    }

    auto replays = [&](const QString& filename, int source_index) {
        Window replay(filename);
        auto* source = replay.findChild<QComboBox*>("source");
        auto* state = replay.findChild<QLabel*>("receptionState");
        return source && source->currentIndex() == source_index && state &&
               wait([&] {
                   return state->text() == "End of file";
               });
    };
    return replays(first, 2) && replays(channel_file, 1);
}

bool run_dialogs(Window& window, bool cancel)
{
    bool entered_reference = false;
    bool finished = false;
    QElapsedTimer result_visible;
    QTimer answer;
    QObject::connect(&answer, &QTimer::timeout, &window, [&] {
        auto* modal = QApplication::activeModalWidget();
        if (auto* level = qobject_cast<QInputDialog*>(modal)) {
            entered_reference = true;
            level->setDoubleValue(cancel ? -65. : -75.);
            level->accept();
        } else if (auto* progress = qobject_cast<QProgressDialog*>(modal);
                   progress && cancel) {
            finished = true;
            progress->findChild<QPushButton*>()->click();
        } else if (auto* result = qobject_cast<QMessageBox*>(modal)) {
            if (!cancel && result->icon() == QMessageBox::Information) {
                if (!result_visible.isValid()) {
                    result_visible.start();
                }
                // Allow the calibration poll interval to elapse while the
                // result dialog runs its nested event loop.
                if (result_visible.elapsed() < 200) {
                    return;
                }
            }
            finished = !cancel && result->icon() == QMessageBox::Information;
            if (!finished) {
                std::fprintf(stderr, "%s\n", qPrintable(result->text()));
            }
            result->accept();
        }
    });
    answer.start(20);
    auto* button = window.findChild<QAction*>("calibratePower");
    if (!button || !button->isEnabled()) {
        return false;
    }
    button->trigger();
    return entered_reference && finished;
}

bool displays_offset(dmr::Session& session, std::optional<double> expected)
{
    using namespace std::chrono;
    const auto end = steady_clock::now() + seconds(3);
    do {
        auto frame = session.snapshot();
        if (frame && frame->has_spectrum &&
            frame->power_calibration_offset_db == expected) {
            return true;
        }
        std::this_thread::sleep_for(milliseconds(20));
    } while (session.running() && steady_clock::now() < end);
    return false;
}
}

int main(int argc, char** argv)
{
    const auto fail = [](int line, int result) {
        std::fprintf(stderr,
                     "Calibration check failed at test_power_calibration.cpp:%d\n",
                     line);
        return result;
    };
    QTemporaryDir config;
    if (!config.isValid()) {
        return fail(__LINE__, 1);
    }
    qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
    QApplication app(argc, argv);
    QSettings settings(ReceiverConfig::config_path(), QSettings::IniFormat);
    settings.setValue("gui/if_gain_total_db", 30);
    settings.setValue("sdr/sample_rate", 300000);
    settings.sync();
    Window window(QString{});
    window.show();
    if (!test_configuration(window, settings)) {
        return fail(__LINE__, 12);
    }
    if (!run_dialogs(window, true) ||
        !settings.allKeys().filter("power_calibration/").isEmpty()) {
        return fail(__LINE__, 1);
    }
    if (!run_dialogs(window, false)) {
        return fail(__LINE__, 1);
    }
    settings.sync();

    dmr::InputProfile input;
    input.live = input.cu8 = true;
    input.rate = input.rtl.rate = 300000;
    input.rtl.channel = 438312500;
    input.rtl.if_db = 30;
    settings.beginGroup("power_calibration");
    for (const auto& key : settings.childKeys()) {
        input.power_offsets.emplace(key.toStdString(),
                                    settings.value(key).toDouble());
    }
    settings.endGroup();
    const double expected = -75. - 20 * std::log10(.125);
    if (input.power_offsets.size() != 1 ||
        std::abs(input.power_offsets.begin()->second - expected) > .2) {
        std::fprintf(stderr,
                     "Unexpected RF sweep result. Saved %zu gains.\n",
                     input.power_offsets.size());
        return fail(__LINE__, 1);
    }

    const auto offset = input.power_offsets.begin()->second;
    dmr::Session session;
    session.start(input);
    if (!displays_offset(session, offset)) {
        return fail(__LINE__, 2);
    }
    session.if_gain = 21;
    if (!displays_offset(session, {})) {
        return fail(__LINE__, 3);
    }
    session.if_gain = 30;
    if (!displays_offset(session, offset)) {
        return fail(__LINE__, 4);
    }
    session.rf_gain = 250;
    if (!displays_offset(session, {})) {
        return fail(__LINE__, 5);
    }
    session.rf_gain = 192;
    if (!displays_offset(session, offset)) {
        return fail(__LINE__, 6);
    }
    session.bandwidth = input.bandwidth + 500;
    if (!displays_offset(session, {})) {
        return fail(__LINE__, 7);
    }
    session.bandwidth = input.bandwidth;
    if (!displays_offset(session, offset)) {
        return fail(__LINE__, 8);
    }
    session.frequency = input.rtl.channel + 12500;
    if (!displays_offset(session, {})) {
        return fail(__LINE__, 9);
    }
    session.stop();
    QTemporaryDir capture_dir;
    const auto previous = QDir::currentPath();
    if (!capture_dir.isValid() || !QDir::setCurrent(capture_dir.path())) {
        return fail(__LINE__, 10);
    }
    const bool captured = test_capture(window);
    QDir::setCurrent(previous);
    if (!captured) {
        return fail(__LINE__, 11);
    }
    if (!test_receiver_selection(window, settings)) {
        return fail(__LINE__, 13);
    }
    return 0;
}
