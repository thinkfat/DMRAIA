#include "../gui/window.hpp"

#include <QElapsedTimer>
#include <QKeyEvent>
#include <QPixmap>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QThread>

#include <cstdio>

static bool fm_replay(QApplication& app, const QString& file)
{
    Window window(file);
    window.show();
    auto* action = window.findChild<QAction*>("showFmDetails");
    auto* bypass = window.findChild<QAction*>("rrcBypass");
    auto* start = window.findChild<QPushButton*>("start");
    auto* state = window.findChild<QLabel*>("receptionState");
    if (!action || !bypass || !start || !state) {
        return false;
    }
    action->trigger();
    auto* dialog = window.findChild<QDialog*>("fmDetails");
    auto* path = window.findChild<QComboBox*>("fmPath");
    auto* mean = window.findChild<QLabel*>("fmMean");
    auto* rms = window.findChild<QLabel*>("fmRms");
    auto* status = window.findChild<QLabel*>("fmStatus");
    auto* gate = window.findChild<QSpinBox*>("fmGate");
    auto* reset = window.findChild<QPushButton*>("fmReset");
    if (!dialog || !path || !mean || !rms || !status || !gate || !reset) {
        return false;
    }
    const bool wide = file.endsWith("/raw.cf32");
    const auto* model = static_cast<QStandardItemModel*>(path->model());
    if (model->item(1)->isEnabled() != wide) {
        return false;
    }
    auto wait_until = [&](const auto& ready) {
        QElapsedTimer timer;
        timer.start();
        do {
            app.processEvents();
            if (ready()) {
                return true;
            }
            QThread::msleep(5);
        } while (timer.elapsed() < 5000);
        return false;
    };
    const auto measured = [&] {
        auto fmt = QLocale();
        bool have_offset = false;
        bool have_rms = false;
        const auto offset = fmt.toDouble(mean->text(), &have_offset);
        const auto deviation = fmt.toDouble(rms->text(), &have_rms);
        return have_offset && have_rms && std::abs(offset - 1000) <= 1 &&
               std::abs(deviation - 2000 / std::sqrt(2)) <= 14.14;
    };
    if (!wait_until(measured)) {
        return false;
    }
    bypass->trigger();
    if (!measured()) { // The downstream RX pulse filter does not reset M5.
        return false;
    }
    if (wide) {
        path->setCurrentIndex(1);
        if (measured() || !wait_until(measured)) {
            return false;
        }
    }
    gate->setValue(-3);
    if (measured() || !wait_until([&] { return status->text().startsWith("Below FM gate"); })) {
        return false;
    }
    gate->setValue(-75);
    reset->click();
    if (measured() || !wait_until([&] { return state->text() == "End of file"; }) ||
        !measured()) {
        return false;
    }
    dialog->close();
    return !dialog->isVisible();
}

static bool fm_scope_replay(QApplication& app, const QString& file)
{
    Window window(file);
    window.show();
    auto* tabs = window.findChild<QTabWidget*>("analysisTabs");
    auto* status = window.findChild<QLabel*>("fmScopeStatus");
    auto* frequency = window.findChild<QLabel*>("fmScopeFrequency");
    auto* plateau = window.findChild<QLabel*>("fmScopePlateau");
    auto* plot = window.findChild<QWidget*>("fmScopePlot");
    auto* mode = window.findChild<QComboBox*>("fmScope_mode");
    auto* trigger = window.findChild<QComboBox*>("fmScope_trigger");
    auto* coupling = window.findChild<QComboBox*>("fmScope_coupling");
    auto* reconstruction = window.findChild<QComboBox*>("fmScope_reconstruction");
    auto* threshold = window.findChild<QSpinBox*>("fmScope_threshold");
    auto* arm = window.findChild<QPushButton*>("fmScopeArm");
    auto* reception = window.findChild<QLabel*>("receptionState");
    if (!tabs || !status || !frequency || !plateau || !plot || !mode ||
        !trigger || !coupling || !reconstruction || !threshold || !arm || !reception ||
        reconstruction->currentText() != "Linear") {
        return false;
    }
    tabs->setCurrentIndex(1);
    auto* input = window.findChild<QAction*>("showFmDetails");
    if (!input) {
        return false;
    }
    input->trigger();
    auto* details = window.findChild<QDialog*>("fmDetails");
    auto* path = details ? details->findChild<QComboBox*>("fmPath") : nullptr;
    if (!path) {
        return false;
    }
    path->setCurrentIndex(1);
    details->close(); // Scope still receives FM after closing the input dialog.
    mode->setCurrentIndex(2);
    trigger->setCurrentIndex(1);
    threshold->setValue(425);
    const auto wait_until = [&](const auto& ready) {
        QElapsedTimer timer;
        timer.start();
        do {
            app.processEvents();
            if (ready()) {
                return true;
            }
            QThread::msleep(5);
        } while (timer.elapsed() < 5000);
        qWarning() << status->text() << frequency->text() << plateau->text();
        return false;
    };
    if (!wait_until([&] { return status->text() == "Single trace held."; })) {
        return false;
    }
    const auto missing = QStringLiteral("—");
    const auto held = plateau->text();
    const auto values = held.split(" / ");
    if (frequency->text() != "100,00" || values.size() != 2 ||
        std::abs(QLocale().toDouble(values[0]) - 1425) > 10 ||
        std::abs(QLocale().toDouble(values[1]) + 575) > 10) {
        return false;
    }
    const auto dc = plot->grab().toImage();
    coupling->setCurrentIndex(1);
    const auto ac = plot->grab().toImage();
    if (dc == ac || plateau->text() != held) {
        return false;
    }
    reconstruction->setCurrentIndex(1);
    const auto sinc = plot->grab().toImage();
    if (sinc == ac || plateau->text() != held || frequency->text() != "100,00" ||
        status->text() != "Single trace held.") {
        return false;
    }
    reconstruction->setCurrentIndex(0);
    if (plot->grab().toImage() != ac) {
        return false;
    }
    const auto has_color = [&](const QColor& color) {
        for (int y = 0; y < ac.height(); ++y) {
            for (int x = 0; x < ac.width(); ++x) {
                if (ac.pixelColor(x, y) == color) {
                    return true;
                }
            }
        }
        return false;
    };
    if (!has_color(QColor("#63e2e8")) || !has_color(QColor("#ffb75a"))) {
        return false;
    }
    QElapsedTimer hold;
    hold.start();
    if (!wait_until([&] { return hold.elapsed() > 1400; }) || plateau->text() != held) {
        return false;
    }
    arm->click();
    if (frequency->text() != missing || !wait_until([&] {
            return status->text() == "Single trace held." && plateau->text() != held;
        })) {
        return false;
    }
    mode->setCurrentIndex(1);
    threshold->setValue(9999);
    if (!wait_until([&] { return reception->text() == "End of file"; }) ||
        frequency->text() != missing || !status->text().startsWith("Waiting for trigger")) {
        return false;
    }
    tabs->setCurrentIndex(0);
    return !plot->isVisible();
}

static bool fm_spectrum_replay(QApplication& app, const QString& file)
{
    Window window(file);
    window.show();
    auto* tabs = window.findChild<QTabWidget*>("analysisTabs");
    auto* fm_tabs = window.findChild<QTabWidget*>("fmAnalysisTabs");
    auto* summary = window.findChild<QLabel*>("fmSpectrumSummary");
    auto* table = window.findChild<QTableWidget*>("fmSpectrumHarmonics");
    auto* plot = window.findChild<QWidget*>("fmSpectrumPlot");
    auto* size = window.findChild<QComboBox*>("fmSpectrumSize");
    auto* fm_input = window.findChild<QAction*>("showFmDetails");
    if (!tabs || !fm_tabs || !summary || !table || !plot || !size || !fm_input) {
        return false;
    }
    tabs->setCurrentIndex(1);
    fm_tabs->setCurrentIndex(1);
    fm_input->trigger();
    auto* dialog = window.findChild<QDialog*>("fmDetails");
    auto* path = dialog ? dialog->findChild<QComboBox*>("fmPath") : nullptr;
    if (!path) {
        return false;
    }
    path->setCurrentIndex(1);
    dialog->close();
    const auto wait_for_reading = [&] {
        QElapsedTimer timer;
        timer.start();
        do {
            app.processEvents();
            const auto* h2 = table->item(1, 3);
            const auto* h3 = table->item(2, 3);
            if (h2 && h3 && summary->text().contains("N = 10")) {
                bool h2_valid = false;
                bool h3_valid = false;
                const auto second = QLocale().toDouble(h2->text(), &h2_valid);
                const auto third = QLocale().toDouble(h3->text(), &h3_valid);
                if (h2_valid && h3_valid && std::abs(second + 26.02) < .3 &&
                    std::abs(third + 33.98) < .3) {
                    return true;
                }
            }
            QThread::msleep(5);
        } while (timer.elapsed() < 5000);
        qWarning() << summary->text();
        return false;
    };
    if (!wait_for_reading()) {
        return false;
    }
    bool marker = false;
    const auto image = plot->grab().toImage();
    for (int y = 0; y < image.height() && !marker; ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (image.pixelColor(x, y) == QColor("#ffb75a")) {
                marker = true;
                break;
            }
        }
    }
    size->setCurrentIndex(size->findData(2048));
    if (!marker || table->rowCount() != 0 || !wait_for_reading()) {
        return false;
    }
    fm_tabs->setCurrentIndex(0);
    return !plot->isVisible();
}

static bool fm_sweep_file_roundtrip(const QString& directory)
{
    dmr::FmSweep sweep;
    dmr::FmSweepInput input{dmr::FmSweepMode::frequency, dmr::FmInputLevel::measured,
                            .1, 1000, 500};
    dmr::FmSweepSource source;
    source.source = "one,pole\".cf32";
    source.format = "cf32";
    source.protocol = "dmr";
    source.input_rate = 256000;
    source.fm.path = dmr::FmPath::wide;
    source.bandwidth = {42000, 19000, 18000};
    source.fft.bins = 16384;
    source.first_iq_pair = 9876543210;
    source.fm_sample_at_first_iq_pair = 123456;
    source.rf_hz = 438500000;
    dmr::FmSpectrumReading reading;
    reading.first_sample = 24000;
    reading.end_sample = 40128;
    reading.segment = 2;
    reading.bin_hz = 48000. / 16384;
    reading.enbw_hz = 1.5 * reading.bin_hz;
    reading.usable_hz = 16700;
    reading.bandwidth_known = reading.bandwidth_limited = true;
    reading.averages = 1;
    reading.highest_harmonic = 2;
    reading.fundamental_hz = 1000;
    reading.harmonics[0].rms_hz = 1000;
    reading.harmonics[1].dbc = -40;
    reading.thd_percent = 1;
    sweep.add(dmr::fm_sweep_point(input, source, reading, "2026-12-13T00:00:00.000Z"));
    reading.fundamental_hz = 500;
    reading.harmonics[0].rms_hz = 1260;
    input.requested_hz = 500;
    sweep.add(dmr::fm_sweep_point(input, source, reading, "2026-12-13T00:00:01.000Z"));
    if (!sweep.set_reference(1)) {
        return false;
    }

    const auto json_file = directory + "/sweep.json";
    const auto json = fm_sweep_io::to_json(sweep).toJson();
    fm_sweep_io::save(json_file, json);
    const auto imported = fm_sweep_io::load(json_file);
    if (fm_sweep_io::to_json(imported).toJson() != json ||
        imported.explicit_reference() != 1 || imported.relative_db(0) != sweep.relative_db(0) ||
        imported.points()[0].h3_dbc || imported.points()[0].source.first_iq_pair != 9876543210 ||
        imported.points()[0].source.fm_sample_at_first_iq_pair != 123456) {
        return false;
    }
    const auto csv_file = directory + "/sweep.csv";
    const auto csv = fm_sweep_io::to_csv(imported);
    fm_sweep_io::save(csv_file, csv);
    QFile file(csv_file);
    if (!file.open(QIODevice::ReadOnly) || file.readAll() != csv ||
        !csv.contains("relative_db,hz_per_v") || !csv.contains("\"one,pole\"\".cf32\"") ||
        !csv.contains("0.1,1000,1000,1000,-2.")) {
        return false;
    }
    try {
        fm_sweep_io::from_json("{\"schema_version\":99}");
        return false;
    } catch (const std::runtime_error&) {
        return true;
    }
}

static bool fm_sweep_replay(QApplication& app, const QString& file)
{
    Window window(file);
    window.show();
    auto* tabs = window.findChild<QTabWidget*>("analysisTabs");
    auto* table = window.findChild<QTableWidget*>("fmSweepPoints");
    auto* status = window.findChild<QLabel*>("fmSweepStatus");
    auto* target = window.findChild<QDoubleSpinBox*>("fmSweepTarget");
    auto* volts = window.findChild<QDoubleSpinBox*>("fmSweepVoltage");
    auto* settle = window.findChild<QSpinBox*>("fmSweepSettle");
    auto* mode = window.findChild<QComboBox*>("fmSweepMode");
    auto* voltage = window.findChild<QComboBox*>("fmSweepVoltageStatus");
    auto* add = window.findChild<QPushButton*>("fmSweepAdd");
    auto* repeat = window.findChild<QPushButton*>("fmSweepRepeat");
    auto* remove = window.findChild<QPushButton*>("fmSweepDelete");
    auto* reference = window.findChild<QPushButton*>("fmSweepReference");
    auto* fm_input = window.findChild<QAction*>("showFmDetails");
    if (!tabs || !table || !status || !target || !volts || !settle || !mode ||
        !voltage || !add || !repeat || !remove || !reference || !fm_input) {
        return false;
    }
    QElapsedTimer run_time;
    run_time.start();
    tabs->setCurrentIndex(2);
    fm_input->trigger();
    auto* dialog = window.findChild<QDialog*>("fmDetails");
    auto* path = dialog ? dialog->findChild<QComboBox*>("fmPath") : nullptr;
    if (!path) {
        return false;
    }
    path->setCurrentIndex(1);
    dialog->close();
    settle->setValue(0);
    voltage->setCurrentIndex(2);
    volts->setValue(0.1);

    const auto wait_for = [&](const auto& ready) {
        QElapsedTimer timer;
        timer.start();
        do {
            app.processEvents();
            if (ready()) {
                return true;
            }
            QThread::msleep(5);
        } while (timer.elapsed() < 4500);
        qWarning() << status->text() << table->rowCount();
        return false;
    };
    const auto measured = [&](int row, int column) {
        const auto* item = table->item(row, column);
        bool ok = false;
        const auto value = item ? QLocale().toDouble(item->text(), &ok) : 0;
        return ok ? value : NAN;
    };
    const auto near_value = [&](int row, int column, double expected, double tolerance) {
        const auto value = measured(row, column);
        return std::isfinite(value) && std::abs(value - expected) <= tolerance;
    };
    if (!add->isEnabled()) {
        return false;
    }
    add->click();
    if (!wait_for([&] { return table->rowCount() == 1; }) ||
        !near_value(0, 0, 1000, .3) || !near_value(0, 3, 0, .01)) {
        return false;
    }
    target->setValue(500);
    if (!wait_for([&] { return run_time.elapsed() > 2650; })) {
        return false;
    }
    add->click();
    if (!wait_for([&] { return table->rowCount() == 2; }) ||
        !near_value(1, 3, 2.041, .3) ||
        !std::isfinite(measured(1, 6))) {
        return false;
    }
    table->selectRow(1);
    reference->click();
    if (!near_value(0, 3, -2.041, .3) || !near_value(1, 3, 0, .01)) {
        return false;
    }
    const auto old_time = table->item(1, 14)->text();
    repeat->click();
    if (!wait_for([&] { return table->item(1, 14)->text() != old_time; }) ||
        table->rowCount() != 2 || !near_value(1, 3, 0, .01)) {
        return false;
    }
    table->selectRow(0);
    remove->click();
    if (table->rowCount() != 1 || !near_value(0, 0, 500, .3)) {
        return false;
    }

    mode->setCurrentIndex(1);
    voltage->setCurrentIndex(1);
    if (table->rowCount() || !add->isEnabled()) {
        return false;
    }
    add->click();
    return wait_for([&] { return table->rowCount() == 1; }) &&
           table->item(0, 1)->text().contains("nominal") &&
           table->item(0, 6)->text() == QStringLiteral("—");
}

static bool fm_reference_replay(QApplication& app, const QString& file, const QString& symbols)
{
    Window window(QString{});
    window.show();
    auto* action = window.findChild<QAction*>("showFmResidual");
    if (!action) {
        return false;
    }
    action->trigger();
    auto* dialog = window.findChild<QDialog*>("fmResidualDialog");
    auto* iq = window.findChild<QLineEdit*>("fmResidualIq");
    auto* reference = window.findChild<QLineEdit*>("fmResidualReference");
    auto* run = window.findChild<QPushButton*>("fmResidualAnalyze");
    auto* status = window.findChild<QLabel*>("fmResidualStatus");
    auto* summary = window.findChild<QLabel*>("fmResidualSummary");
    auto* comparison = window.findChild<QComboBox*>("fmResidualComparison");
    auto* plot = window.findChild<QWidget*>("fmResidualPlot");
    if (!dialog || !dialog->isVisible() || !iq || !reference || !run || !status ||
        !summary || !comparison || !plot || run->isEnabled()) {
        return false;
    }
    iq->setText(file);
    reference->setText(symbols);
    run->click();
    QElapsedTimer timer;
    timer.start();
    while (!run->isEnabled() && timer.elapsed() < 5000) {
        app.processEvents();
        QThread::msleep(5);
    }
    if (!run->isEnabled() || !summary->text().contains("RX-model fit") ||
        !status->text().contains("valid samples")) {
        qWarning() << status->text() << summary->text();
        return false;
    }
    const auto rx = plot->grab().toImage();
    comparison->setCurrentIndex(2);
    const auto nominal = plot->grab().toImage();
    if (rx == nominal || !summary->text().contains("Time alignment only")) {
        return false;
    }
    bool measured = false, fitted = false, residual = false;
    for (int y = 0; y < rx.height(); ++y) {
        for (int x = 0; x < rx.width(); ++x) {
            const auto color = rx.pixelColor(x, y);
            measured |= color == QColor("#63e2e8");
            fitted |= color == QColor("#ffb75a");
            residual |= color == QColor("#c594ef");
        }
    }
    dialog->close();
    return measured && fitted && residual;
}

static bool fm_transfer_replay(QApplication& app, const QString& file, const QString& symbols)
{
    Window window(QString{});
    window.show();
    auto* action = window.findChild<QAction*>("showFmResidual");
    if (!action) {
        return false;
    }
    action->trigger();
    auto* iq = window.findChild<QLineEdit*>("fmResidualIq");
    auto* reference = window.findChild<QLineEdit*>("fmResidualReference");
    auto* align = window.findChild<QPushButton*>("fmResidualAnalyze");
    auto* transfer = window.findChild<QPushButton*>("fmResidualTransfer");
    if (!iq || !reference || !align || !transfer || transfer->isEnabled()) {
        return false;
    }
    iq->setText(file);
    reference->setText(symbols);
    align->click();
    const auto wait_for = [&](const auto& ready) {
        QElapsedTimer timer;
        timer.start();
        do {
            app.processEvents();
            if (ready()) {
                return true;
            }
            QThread::msleep(5);
        } while (timer.elapsed() < 5000);
        return false;
    };
    if (!wait_for([&] { return transfer->isEnabled(); })) {
        return false;
    }
    transfer->click();
    auto* dialog = window.findChild<QDialog*>("fmTransferDialog");
    auto* stat = window.findChild<QTableWidget*>("fmTransferStaticBins");
    auto* dynamic = window.findChild<QTableWidget*>("fmTransferFrequencyBins");
    auto* direction = window.findChild<QComboBox*>("fmTransferDirection");
    auto* tabs = window.findChild<QTabWidget*>("fmTransferTabs");
    auto* plot = window.findChild<QWidget*>("fmTransferDynamicPlot");
    auto* status = window.findChild<QLabel*>("fmTransferStatus");
    if (!dialog || !stat || !dynamic || !direction || !tabs || !plot || !status ||
        !wait_for([&] { return stat->rowCount() > 0 && dynamic->rowCount() > 1; })) {
        return false;
    }
    const auto static_count = [&] {
        int n = 0;
        for (int i = 0; i < stat->rowCount(); ++i) {
            n += QLocale().toInt(stat->item(i, 1)->text());
        }
        return n;
    };
    const auto full = static_count();
    direction->setCurrentIndex(1);
    if (static_count() <= 0 || static_count() >= full) {
        return false;
    }
    tabs->setCurrentIndex(1);
    app.processEvents();
    bool valid = false, excluded = false;
    for (int row = 1; row < dynamic->rowCount(); ++row) {
        const auto quality = dynamic->item(row, 6)->text();
        const auto magnitude = dynamic->item(row, 2)->text();
        valid |= quality == "Valid" && magnitude != QStringLiteral("—");
        excluded |= quality == "Weak reference" && magnitude == QStringLiteral("—");
    }
    if (!valid || !excluded) {
        return false;
    }
    const auto image = plot->grab().toImage();
    bool trace = false;
    for (int y = 0; y < image.height() && !trace; ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (image.pixelColor(x, y) == QColor("#63e2e8")) {
                trace = true;
                break;
            }
        }
    }
    dialog->close();
    return trace;
}

static bool cohort_raster()
{
    Plots plots(dmr::PlotScale{});
    plots.resize(646, 486);
    auto frame = std::make_shared<dmr::DisplayFrame>();
    frame->eye_pixels.assign(480 * 300, 0xffaa2299u);
    frame->cohort_eye_pixels.assign(480 * 300, 0xff22bb88u);
    frame->histogram[120] = 35;
    frame->cohort.emplace();
    frame->cohort->histogram[40] = 35;
    const uint64_t request = dmr::Session::cohort_enabled | 1;
    frame->cohort_request = request;
    auto visible = [&](const QColor& color, bool eye_panel = true) {
        const auto image = plots.grab().toImage();
        const int half = image.width() / 2;
        for (int y = image.height() / 2; y < image.height(); ++y) {
            for (int x = eye_panel ? 0 : half; x < (eye_panel ? half : image.width()); ++x) {
                if (image.pixelColor(x, y) == color) {
                    return true;
                }
            }
        }
        return false;
    };
    plots.set(frame, request);
    const QColor histogram("#45d2da");
    if (!visible(QColor("#22bb88")) || !visible(QColor("#ffb454")) ||
        !visible(histogram, false)) {
        return false;
    }
    plots.set(frame, request + 1);
    if (visible(QColor("#22bb88")) || visible(QColor("#aa2299")) ||
        visible(histogram, false)) {
        return false;
    }
    plots.set(frame, dmr::Session::cohort_enabled);
    return visible(QColor("#aa2299")) && visible(histogram, false);
}

static bool cohort_replay(QApplication& app, const QStringList& args)
{
    Window window(args[2]);
    window.show();
    auto* action = window.findChild<QAction*>("showCohortDetails");
    auto* seek = window.findChild<QAction*>("seekReplay");
    auto* bypass = window.findChild<QAction*>("rrcBypass");
    auto* state = window.findChild<QLabel*>("receptionState");
    auto* start = window.findChild<QPushButton*>("start");
    if (!action || !seek || !bypass || !state || !start) {
        return false;
    }
    action->trigger();
    auto* table = window.findChild<QTableWidget*>("cohortMatrix");
    auto* scope = window.findChild<QComboBox*>("cohortSlot");
    auto* current = window.findChild<QComboBox*>("cohortCurrent");
    auto* metric = window.findChild<QComboBox*>("cohortMetric");
    auto* counts = window.findChild<QLabel*>("cohortCounts");
    auto* reset = window.findChild<QPushButton*>("cohortReset");
    auto* clear = window.findChild<QPushButton*>("cohortAny");
    if (!table || !scope || !current || !metric || !counts || !reset || !clear) {
        return false;
    }
    auto wait_until = [&](const auto& ready) {
        QElapsedTimer timer;
        timer.start();
        do {
            app.processEvents();
            if (ready()) {
                return true;
            }
            QThread::msleep(5);
        } while (timer.elapsed() < 5000);
        return false;
    };
    const auto eof = [&] { return state->text() == QStringLiteral("End of file"); };
    const auto transition_count = [&] {
        qulonglong total = 0;
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                total += table->item(row, col)->data(Qt::UserRole).toULongLong();
            }
        }
        return total;
    };
    if (!wait_until(eof) || transition_count() != args[3].toULongLong()) {
        return false;
    }
    metric->setCurrentIndex(1);
    if (table->item(0, 0)->text().startsWith(QStringLiteral("—"))) {
        return false;
    }
    metric->setCurrentIndex(2);
    if (table->item(0, 0)->text().startsWith(QStringLiteral("—"))) {
        return false;
    }
    metric->setCurrentIndex(3);
    if (table->item(0, 0)->text().startsWith(QStringLiteral("—"))) {
        return false;
    }
    const bool dmr = args[4].toULongLong() > 0;
    if (dmr != scope->isVisible()) {
        return false;
    }
    for (int slot = 1; dmr && slot <= 2; ++slot) {
        scope->setCurrentIndex(slot);
        current->setCurrentIndex(4);
        if (transition_count() || !counts->text().startsWith("Waiting")) {
            return false;
        }
        start->click();
        if (!wait_until(eof) || transition_count() != args[3 + slot].toULongLong() ||
            !counts->text().startsWith(QStringLiteral("Matches %1 ·")
                .arg(QLocale().toString(args[5 + slot].toULongLong())))) {
            return false;
        }
    }
    reset->click();
    if (transition_count()) {
        return false;
    }
    clear->click();
    if (scope->currentIndex() || current->currentIndex()) {
        return false;
    }
    start->click();
    if (!wait_until([&] { return transition_count() > 0 &&
                                state->text() == QStringLiteral("Replay"); })) {
        return false;
    }
    bypass->trigger();
    if (transition_count()) {
        return false;
    }
    start->click();
    if (transition_count()) {
        return false;
    }
    auto* filter = window.findChild<QAction*>(dmr ? "receiveRrc" : "receiveM17Rrc");
    if (!filter) {
        return false;
    }
    filter->trigger();
    start->click();
    if (!wait_until([&] { return transition_count() > 0 && seek->isEnabled() &&
                                state->text() == QStringLiteral("Replay"); })) {
        return false;
    }
    QTimer::singleShot(0, &window, [&] {
        auto* jump = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        if (jump) {
            jump->setDoubleValue(args[8].toDouble());
            jump->accept();
        }
    });
    seek->trigger();
    return wait_until(eof) && transition_count() == 0;
}

static bool plot_margins()
{
    Plots plots(dmr::PlotScale{});
    if (QGuiApplication::platformName() == QStringLiteral("offscreen") &&
        plots.set_waterfall_3d(true)) {
        return false;
    }
    plots.resize(646, 486);
    const auto image = plots.grab().toImage();
    const auto pixel = [&](int x, int y) {
        const auto scale = image.devicePixelRatio();
        return image.pixelColor(int((x + .5) * scale), int((y + .5) * scale));
    };
    for (int x : {0, 326}) {
        for (int y : {0, 246}) {
            const auto background = pixel(x + 5, y + 5);
            if (pixel(x + 4, y + 5) == background ||
                pixel(x + 5, y + 4) == background ||
                pixel(x + 315, y + 5) == background ||
                pixel(x + 5, y + 235) == background) {
                return false;
            }
        }
    }
    return true;
}

static bool m17_replay(QApplication& app, const QString& file)
{
    Window window(file);
    window.show();
    const auto* protocol = window.findChild<QAction*>("protocolM17");
    const auto* filter = window.findChild<QAction*>("receiveM17Rrc");
    const auto* source = window.findChild<QComboBox*>("source");
    const auto* callsign = window.findChild<QLabel*>("m17Source");
    const auto* destination = window.findChild<QLabel*>("m17Destination");
    const auto* crc = window.findChild<QLabel*>("m17Crc");
    const auto* type = window.findChild<QLabel*>("syncPattern");
    const auto* state = window.findChild<QLabel*>("receptionState");
    const auto* dmr_slot = window.findChild<QLabel*>("ts2");
    const auto* losses = window.findChild<QLabel*>("m17LostFrames");
    const auto* ber = window.findChild<QLabel*>("voiceBer");
    const auto* tone = window.findChild<QLabel*>("lowerOuterTone");
    const auto* packet_crc = window.findChild<QLabel*>("m17PacketCrc");
    const auto* message = window.findChild<QLabel*>("m17Message");
    const auto* data = window.findChild<QLabel*>("m17StreamData");
    if (!protocol || !filter || !source || !callsign || !destination || !crc ||
        !type || !state || !dmr_slot || !losses || !ber || !tone ||
        !packet_crc || !message || !data) {
        return false;
    }
    QElapsedTimer timeout;
    timeout.start();
    do {
        app.processEvents();
        if (state->text() == QStringLiteral("End of file")) {
            const bool common = protocol->isChecked() && filter->isChecked() &&
                source->currentText().contains("48 kS/s") &&
                callsign->isVisible() && !dmr_slot->isVisible();
            if (file.endsWith("/bert.cf32")) {
                return common && type->text() == "BERT" &&
                       losses->text() == "1" && ber->text() == "0,00";
            }
            if (file.endsWith("/sms.cf32")) {
                return common && packet_crc->isVisible() &&
                       packet_crc->text() == "Valid" && message->isVisible() &&
                       message->text() ==
                           QStringLiteral("Grüße, 73 de SP5WWP — 日本語 🙂");
            }
            if (file.endsWith("/bad-sms.cf32")) {
                return common && packet_crc->isVisible() &&
                       packet_crc->text() == "Invalid" && !message->isVisible();
            }
            if (file.endsWith("/mixed.cf32")) {
                return common && data->isVisible() &&
                       data->text() == "08090a0b0c0d0e0f";
            }
            return common && callsign->text() == "N0CALL" &&
                   destination->text() == "M17-M17 C" && crc->text() == "Valid" &&
                   losses->text() == "0" && type->text() == "End of transmission" &&
                   tone->text() != QStringLiteral("—");
        }
        QThread::msleep(5);
    } while (timeout.elapsed() < 5000);
    return false;
}

static bool level_replay(QApplication& app, const QString& file)
{
    Window window(file);
    window.show();
    auto* action = window.findChild<QAction*>("showLevelDetails");
    if (!action) {
        return false;
    }
    action->trigger();
    auto* dialog = window.findChild<QDialog*>("levelDetails");
    if (!dialog || !dialog->isVisible()) {
        return false;
    }
    auto* tones = dialog->findChild<QTableWidget*>("levelTones");
    auto* summary = dialog->findChild<QLabel*>("levelFitSummary");
    auto* quality = dialog->findChild<QSpinBox*>("levelMinimum");
    auto* size = dialog->findChild<QComboBox*>("levelWindow");
    auto* reset = dialog->findChild<QPushButton*>("levelReset");
    auto* all = dialog->findChild<QPushButton*>("levelSelectAll");
    if (!tones || !summary || !quality || !size || !reset || !all ||
        quality->value() != 30 || size->currentData().toInt() != 256) {
        return false;
    }
    QElapsedTimer timeout;
    timeout.start();
    while (!summary->text().contains("Affine fit") && timeout.elapsed() < 5000) {
        app.processEvents();
        QThread::msleep(5);
    }
    if (!summary->text().contains("Affine fit") ||
        tones->item(0, 2)->text() == QStringLiteral("—")) {
        return false;
    }
    for (int row : {0, 1}) {
        auto* check = qobject_cast<QCheckBox*>(tones->cellWidget(row, 4));
        if (!check) {
            return false;
        }
        check->setChecked(false);
    }
    if (!summary->text().contains("no residual degrees") ||
        tones->item(0, 5)->text() == QStringLiteral("—")) {
        return false;
    }
    all->click();
    quality->setValue(4096);
    if (!tones->item(0, 1)->text().endsWith('*')) {
        return false;
    }
    size->setCurrentIndex(1);
    reset->click();
    const bool cleared = tones->item(0, 2)->text() == QStringLiteral("—");
    dialog->close();
    return cleared && !dialog->isVisible();
}

int main(int argc, char** argv)
{
    const auto fail = [](int line) {
        std::fprintf(stderr, "Qt replay check failed at test_qt.cpp:%d\n", line);
        return 1;
    };
    QTemporaryDir config;
    if (!config.isValid()) {
        return fail(__LINE__);
    }
    qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
    QApplication app(argc, argv);
    QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));
    if (argc == 4 && QString::fromLocal8Bit(argv[1]) == "--fm-transfer") {
        return fm_transfer_replay(app, QString::fromLocal8Bit(argv[2]),
                                  QString::fromLocal8Bit(argv[3])) ? 0 : fail(__LINE__);
    }
    if (argc == 4 && QString::fromLocal8Bit(argv[1]) == "--fm-reference") {
        return fm_reference_replay(app, QString::fromLocal8Bit(argv[2]),
                                   QString::fromLocal8Bit(argv[3])) ? 0 : fail(__LINE__);
    }
    if (argc == 3 && QString::fromLocal8Bit(argv[1]) == "--fm-sweep") {
        return fm_sweep_file_roundtrip(config.path()) &&
               fm_sweep_replay(app, QString::fromLocal8Bit(argv[2])) ? 0 : fail(__LINE__);
    }
    if (argc == 3 && QString::fromLocal8Bit(argv[1]) == "--fm-spectrum") {
        return fm_spectrum_replay(app, QString::fromLocal8Bit(argv[2])) ? 0 : fail(__LINE__);
    }
    if (argc == 3 && QString::fromLocal8Bit(argv[1]) == "--fm-scope") {
        return fm_scope_replay(app, QString::fromLocal8Bit(argv[2])) ? 0 : fail(__LINE__);
    }
    if (argc == 3 && QString::fromLocal8Bit(argv[1]) == "--fm") {
        return fm_replay(app, QString::fromLocal8Bit(argv[2])) ? 0 : fail(__LINE__);
    }
    if (argc == 3 && QString::fromLocal8Bit(argv[1]) == "--m17") {
        return m17_replay(app, QString::fromLocal8Bit(argv[2])) ? 0
                                                               : fail(__LINE__);
    }
    if (argc == 3 && QString::fromLocal8Bit(argv[1]) == "--levels") {
        return level_replay(app, QString::fromLocal8Bit(argv[2])) ? 0
                                                                 : fail(__LINE__);
    }
    if (argc == 9 && QString::fromLocal8Bit(argv[1]) == "--cohort") {
        return cohort_raster() && cohort_replay(app, app.arguments()) ? 0
                                                                      : fail(__LINE__);
    }
    if (!plot_margins()) {
        return fail(__LINE__);
    }
    auto initial = ReceiverConfig::load();
    if (initial.rate != 256000 || initial.offset != 96000 || initial.ppm != 0) {
        return fail(__LINE__);
    }
    QSettings settings(ReceiverConfig::config_path(), QSettings::IniFormat);
    settings.setValue("sdr/frequency_correction_ppm", -17);
    settings.setValue("sdr/sample_rate", 1024000);
    settings.setValue("sdr/tuner_offset_hz", 100000);
    // The reference recording has a noise floor above the live default trigger.
    settings.setValue("gui/threshold_dbfs", -42);
    settings.setValue("display/spectrum_bins", 8192);
    settings.setValue("display/spectrum_window", "blackman");
    const auto bandwidth = display_config::spectrum_bandwidth.key;
    if (display_config::load(settings).spectrum.bandwidth_hz != 25000) {
        return fail(__LINE__);
    }
    settings.setValue(bandwidth, 48001);
    if (display_config::load(settings).spectrum.bandwidth_hz != 25000) {
        return fail(__LINE__);
    }
    settings.setValue(bandwidth, 12500);
    if (display_config::load(settings).spectrum.bandwidth_hz != 12500) {
        return fail(__LINE__);
    }
    settings.setValue("display/update_interval_ms", 100);
    settings.sync();
    auto edited = ReceiverConfig::load();
    if (edited.rate != 1024000 || edited.offset != 100000 ||
        edited.ppm != -17) {
        return fail(__LINE__);
    }
    if (argc != 2) {
        return 2;
    }
    Window window(QString::fromLocal8Bit(argv[1]));
    window.show();
    auto* state = window.findChild<QLabel*>("receptionState");
    auto* sync = window.findChild<QLabel*>("syncStatus");
    auto* elapsed = window.findChild<QLabel*>("elapsedTime");
    auto* snr = window.findChild<QLabel*>("channelSnr");
    auto* ber = window.findChild<QLabel*>("syncBer");
    auto* voice_ber = window.findChild<QLabel*>("voiceBer");
    auto* gate = window.findChild<QSpinBox*>("triggerThreshold");
    auto* ts2 = window.findChild<QLabel*>("ts2");
    auto* replay_info = window.findChild<QGroupBox*>("receptionInfo");
    auto* tone = window.findChild<QLabel*>("lowerOuterTone");
    auto* upper_tone = window.findChild<QLabel*>("upperOuterTone");
    auto* asymmetry = window.findChild<QLabel*>("pairAsymmetry");
    auto* select = window.findChild<QComboBox*>("timeslot");
    auto* source = window.findChild<QComboBox*>("source");
    auto* device = window.findChild<QToolButton*>("selectReceiver");
    auto* button = window.findChild<QPushButton*>("start");
    auto* rrc_bypass = window.findChild<QAction*>("rrcBypass");
    auto* rrc = window.findChild<QAction*>("receiveRrc");
    auto* rc = window.findChild<QAction*>("receiveRc");
    if (!device || source->isEnabled() || device->isEnabled() ||
        button->text() != "Stop" || !rrc_bypass || rrc_bypass->isChecked() ||
        !rrc_bypass->isEnabled() || !rrc || !rrc->isChecked() ||
        !rrc->isEnabled() || !rc || rc->isChecked() || !rc->isEnabled()) {
        return fail(__LINE__);
    }
    if (!tone || !upper_tone || !asymmetry || !sync || !elapsed || !snr ||
        !ber || !voice_ber || !gate || !replay_info ||
        replay_info->title() != "Replay information" ||
        ts2->parentWidget() != replay_info ||
        !ts2->alignment().testFlag(Qt::AlignRight)) {
        return fail(__LINE__);
    }
    button->click();
    if (!source->isEnabled() || button->text() != "Start" ||
        !rrc_bypass->isEnabled()) {
        return fail(__LINE__);
    }
    button->click();
    QElapsedTimer t;
    t.start();
    bool switched = false;
    bool heard = false;
    enum class ClockCheck {
        initial,
        measuring,
        interrupted,
        holding,
        resuming,
        verified
    };
    auto clock_check = ClockCheck::initial;
    QElapsedTimer hold;
    QString held_time;
    QString last_snr = QStringLiteral("—");
    QString last_ber = QStringLiteral("—");
    bool snr_updated_after_resume = false;
    const int threshold = gate->value();
    while (t.elapsed() < 32000) {
        app.processEvents();
        QThread::msleep(10);
        const bool measuring = sync->text() == "Sync locked · measuring";
        const auto displayed_ber = ber->text();
        if (displayed_ber != last_ber) {
            bool ber_ok = false;
            const auto percent =
                window.locale().toDouble(displayed_ber, &ber_ok);
            if (!measuring || !ber_ok || percent < 0. || percent > 100.) {
                return fail(__LINE__);
            }
            last_ber = displayed_ber;
        }
        const auto displayed_snr = snr->text();
        if (displayed_snr != last_snr) {
            bool snr_ok = false;
            window.locale().toDouble(displayed_snr, &snr_ok);
            if (!measuring || !snr_ok) {
                std::fprintf(
                    stderr,
                    "Channel SNR changed without a valid measurement\n");
                return fail(__LINE__);
            }
            last_snr = displayed_snr;
            if (clock_check == ClockCheck::resuming ||
                clock_check == ClockCheck::verified) {
                snr_updated_after_resume = true;
            }
        }
        bool elapsed_ok = false;
        const auto seconds =
            window.locale().toDouble(elapsed->text(), &elapsed_ok);
        if (measuring && (clock_check == ClockCheck::initial ||
                          clock_check == ClockCheck::resuming)) {
            if (!elapsed_ok || seconds > .2) {
                return fail(__LINE__);
            }
            clock_check = clock_check == ClockCheck::initial
                              ? ClockCheck::measuring
                              : ClockCheck::verified;
        }
        if (measuring && clock_check == ClockCheck::measuring && elapsed_ok &&
            seconds >= .4 && last_snr != QStringLiteral("—")) {
            gate->setValue(0);
            clock_check = ClockCheck::interrupted;
        }
        if (!measuring && clock_check == ClockCheck::interrupted) {
            if (!elapsed_ok || seconds < .4) {
                return fail(__LINE__);
            }
            held_time = elapsed->text();
            hold.start();
            clock_check = ClockCheck::holding;
        }
        if (clock_check == ClockCheck::holding) {
            if (measuring || elapsed->text() != held_time) {
                return fail(__LINE__);
            }
            if (hold.elapsed() >= 350) {
                gate->setValue(threshold);
                clock_check = ClockCheck::resuming;
            }
        }
        if (ts2->text().contains("2636678")) {
            heard = true;
        }
        if (heard && !switched) {
            select->setCurrentIndex(1);
            switched = true;
        }
        if (state->text() == "End of file") {
            if (clock_check != ClockCheck::verified ||
                !snr_updated_after_resume || last_ber == QStringLiteral("—") ||
                voice_ber->text() != QStringLiteral("—") || !switched ||
                !ts2->text().contains("2636678") || window.grab().isNull()) {
                return fail(__LINE__);
            }
            bool tone_ok = false;
            bool upper_tone_ok = false;
            bool asymmetry_ok = false;
            const auto tone_value =
                window.locale().toDouble(tone->text(), &tone_ok);
            const auto upper_tone_value =
                window.locale().toDouble(upper_tone->text(), &upper_tone_ok);
            window.locale().toDouble(asymmetry->text(), &asymmetry_ok);
            if (!tone_ok || tone_value >= 0 || !upper_tone_ok ||
                upper_tone_value <= 0 || tone->y() != upper_tone->y() ||
                tone->x() >= upper_tone->x() || !asymmetry_ok ||
                !tone->alignment().testFlag(Qt::AlignRight)) {
                return fail(__LINE__);
            }
            auto* table = tone->parentWidget();
            const auto* table_layout =
                qobject_cast<QGridLayout*>(table->layout());
            const auto* replay_layout =
                qobject_cast<QGridLayout*>(replay_info->layout());
            const auto* sidebar = table->parentWidget();
            if (!table_layout || !replay_layout || !sidebar ||
                !sidebar->layout() ||
                table_layout->contentsMargins() !=
                    replay_layout->contentsMargins() ||
                table_layout->horizontalSpacing() !=
                    replay_layout->horizontalSpacing() ||
                table_layout->verticalSpacing() !=
                    replay_layout->verticalSpacing() ||
                replay_layout->columnStretch(0) != 1 ||
                replay_layout->columnStretch(1) != 3) {
                return fail(__LINE__);
            }
            const int item = table_layout->indexOf(asymmetry);
            if (item < 0) {
                return fail(__LINE__);
            }
            int row;
            int column;
            int row_span;
            int column_span;
            table_layout->getItemPosition(
                item, &row, &column, &row_span, &column_span);
            const auto* label_item = table_layout->itemAtPosition(row, 0);
            const auto* description =
                label_item ? qobject_cast<QLabel*>(label_item->widget())
                           : nullptr;
            if (!description) {
                return fail(__LINE__);
            }
            QLabel unbroken(
                QString(description->text()).remove(QChar::SoftHyphen));
            unbroken.setFont(description->font());
            unbroken.setWordWrap(true);
            if (description->minimumSizeHint().width() >=
                unbroken.minimumSizeHint().width()) {
                return fail(__LINE__);
            }
            const auto margins = sidebar->layout()->contentsMargins();
            auto fills_sidebar = [&] {
                const int available_width =
                    sidebar->width() - margins.left() - margins.right();
                return table->width() == available_width &&
                       table->width() >= table->minimumSizeHint().width();
            };
            app.processEvents();
            const int wide_table_width = table->width();
            if (table_layout->horizontalSpacing() != 2 ||
                table_layout->verticalSpacing() != 1 || !fills_sidebar()) {
                return fail(__LINE__);
            }
#ifdef Q_OS_MACOS
            // Leave room for the macOS font metrics and scrollbar.
            window.resize(760, 520);
#else
            window.resize(680, 520);
#endif
            app.processEvents();
            const auto* scroll = window.findChild<QScrollArea*>();
            if (!fills_sidebar() || table->width() >= wide_table_width ||
                !scroll || scroll->horizontalScrollBar()->maximum() != 0) {
                std::fprintf(
                    stderr,
                    "Sidebar width %d, measurement table width %d, horizontal scroll %d\n",
                    sidebar->width(),
                    table->width(),
                    scroll ? scroll->horizontalScrollBar()->maximum() : -1);
                return fail(__LINE__);
            }
            const QSize saved_size = window.size();
            rrc_bypass->trigger();
            if (!rrc_bypass->isChecked() || rrc->isChecked()) {
                return fail(__LINE__);
            }
            rc->trigger();
            if (!rc->isChecked() || rrc_bypass->isChecked()) {
                return fail(__LINE__);
            }
            window.close();
            Window restored(QString{});
            restored.show();
            app.processEvents();
            auto* start = restored.findChild<QPushButton*>("start");
            auto* restored_rc = restored.findChild<QAction*>("receiveRc");
            auto* restored_bypass = restored.findChild<QAction*>("rrcBypass");
            if (restored.size() != saved_size ||
                restored.findChild<QComboBox*>("timeslot")->currentIndex() !=
                    1 ||
                restored.findChild<QLineEdit*>("inputFile")->text() !=
                    QString::fromLocal8Bit(argv[1]) ||
                !start || !start->hasFocus() || !restored_rc ||
                !restored_bypass || !restored_rc->isChecked() ||
                !restored_rc->isEnabled()) {
                return fail(__LINE__);
            }
            QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QApplication::sendEvent(QApplication::focusWidget(), &enter);
            if (start->text() != "Stop" || !restored_bypass->isEnabled()) {
                return fail(__LINE__);
            }
            restored_bypass->trigger();
            return start->text() == "Stop" && restored_bypass->isChecked() &&
                           !restored_rc->isChecked()
                       ? 0
                       : fail(__LINE__);
        }
    }
    std::fprintf(stderr, "Qt replay: %s\n", qPrintable(state->text()));
    return fail(__LINE__);
}
