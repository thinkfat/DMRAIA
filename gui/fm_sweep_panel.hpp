#pragma once

#include "fm_sweep_io.hpp"
#include "session.hpp"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <utility>

class FmSweepPlot : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(FmSweepPlot)

public:
    using Point = std::pair<double, double>;

    FmSweepPlot()
    {
        setMinimumSize(300, 180);
        setObjectName("fmSweepPlot");
    }

    void set(dmr::FmSweepMode mode, std::vector<Point> measured,
             std::vector<Point> nominal = {})
    {
        frequency = mode == dmr::FmSweepMode::frequency;
        series[0] = std::move(measured);
        series[1] = std::move(nominal);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor("#101723"));
        const QRectF grid(78, 20, width() - 115, height() - 64);
        const auto axis = QColor("#c4cedc");
        const auto text_at = [&](const QPointF& point, const QString& text) {
            p.setPen(axis);
            p.drawText(point, text);
        };
        text_at({grid.left(), 15}, frequency ? tr("Relative gain (dB)") : tr("A1 (Hz RMS)"));
        text_at({grid.left(), double(height() - 4)},
                frequency ? tr("Modulation frequency (Hz, log)") : tr("Input voltage (V RMS)"));

        if (series[0].empty() && series[1].empty()) {
            p.setPen(axis);
            p.drawRect(grid);
            p.drawText(grid, Qt::AlignCenter, tr("No comparable points yet"));
            return;
        }

        double min_x = frequency ? 20 : 0;
        double max_x = frequency ? 8000 : 0;
        double min_y = frequency ? -3 : 0;
        double max_y = frequency ? 3 : 1;
        for (const auto& points : series) {
            for (const auto& [x, y] : points) {
                min_x = std::min(min_x, x);
                max_x = std::max(max_x, x);
                min_y = std::min(min_y, y);
                max_y = std::max(max_y, y);
            }
        }
        const auto y_tick = frequency ? 5.0 : std::pow(10.0, std::floor(std::log10(max_y))) / 2;
        min_y = std::floor(min_y / y_tick) * y_tick;
        max_y = std::ceil(max_y / y_tick) * y_tick;
        if (!frequency) {
            max_x *= 1.05;
        }
        max_x = std::max(max_x, 1e-6);
        const auto position = [&](double x, double y) {
            const auto part = frequency ? std::log(x / min_x) / std::log(max_x / min_x)
                                        : x / max_x;
            return QPointF(grid.left() + part * grid.width(),
                           grid.bottom() - (y - min_y) / (max_y - min_y) * grid.height());
        };
        const auto vertical = [&](double x, const QString& label) {
            const auto pos = position(x, min_y);
            p.setPen(QColor("#344354"));
            p.drawLine(pos, QPointF(pos.x(), grid.top()));
            p.setPen(axis);
            p.drawText(QRectF(pos.x() - 34, pos.y() + 3, 68, 20), Qt::AlignCenter, label);
        };
        if (frequency) {
            for (int tick : {20, 50, 100, 250, 500, 1000, 2400, 4800, 8000}) {
                vertical(tick, locale().toString(tick));
            }
        } else {
            for (int i = 0; i <= 4; ++i) {
                const auto x = max_x * i / 4;
                vertical(x, locale().toString(x, 'g', 3));
            }
        }
        for (int i = 0; i <= 5; ++i) {
            const auto y = min_y + (max_y - min_y) * i / 5;
            const auto pos = position(min_x, y);
            p.setPen(QColor("#344354"));
            p.drawLine(pos, QPointF(grid.right(), pos.y()));
            p.setPen(axis);
            p.drawText(QRectF(0, pos.y() - 10, grid.left() - 7, 20),
                       Qt::AlignRight | Qt::AlignVCenter, locale().toString(y, 'g', 4));
        }

        if (frequency) {
            const auto zero = position(min_x, 0).y();
            p.setPen(QPen(QColor("#8192ac"), 1, Qt::DashLine));
            p.drawLine(QPointF(grid.left(), zero), QPointF(grid.right(), zero));
        }

        const std::array<QColor, 2> colors{QColor("#63e2e8"), QColor("#ffb75a")};
        for (std::size_t i = 0; i < series.size(); ++i) {
            const auto& points = series[i];
            p.setPen(QPen(colors[i], 1.5));
            p.setBrush(colors[i]);
            QPolygonF line;
            for (const auto& [x, y] : points) {
                const auto pos = position(x, y);
                line << pos;
                p.drawEllipse(pos, 3, 3);
            }
            p.drawPolyline(line);
        }
        if (!frequency) {
            int offset = 6;
            for (std::size_t i = 0; i < series.size(); ++i) {
                if (!series[i].empty()) {
                    p.setPen(colors[i]);
                    p.drawText(grid.adjusted(0, offset, -8, 0), Qt::AlignTop | Qt::AlignRight,
                               i == 0 ? tr("Measured input") : tr("Nominal input"));
                    offset += 16;
                }
            }
        }
    }

private:
    bool frequency = true;
    std::array<std::vector<Point>, 2> series;
};

class FmSweepPanel : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(FmSweepPanel)

public:
    FmSweepPanel(dmr::Session& owner, QSettings& preferences, std::function<void()> open_input)
        : session(owner), settings(preferences)
    {
        auto* layout = new QVBoxLayout(this);
        layout->addWidget(plot, 2);
        auto* forms = new QHBoxLayout;
        layout->addLayout(forms);
        auto* left = new QFormLayout;
        auto* right = new QFormLayout;
        for (auto* form : {left, right}) {
            form->setRowWrapPolicy(QFormLayout::WrapLongRows);
            forms->addLayout(form, 1);
        }

        mode->addItems({tr("Frequency response"), tr("Level sweep")});
        level->addItems({tr("Unrecorded"), tr("Nominal"), tr("Measured externally")});
        mode->setObjectName("fmSweepMode");
        level->setObjectName("fmSweepVoltageStatus");
        mode->setCurrentIndex(std::clamp(settings.value("gui/fm_sweep/mode", 0).toInt(), 0, 1));
        level->setCurrentIndex(std::clamp(settings.value("gui/fm_sweep/level", 0).toInt(), 0, 2));
        target->setRange(1, 23999);
        target->setDecimals(2);
        target->setValue(settings.value("gui/fm_sweep/target", 1000).toDouble());
        target->setObjectName("fmSweepTarget");
        suggestions->setObjectName("fmSweepSuggestions");
        volts->setDecimals(6);
        volts->setRange(0.000001, 1000);
        volts->setValue(settings.value("gui/fm_sweep/voltage", 0.1).toDouble());
        volts->setObjectName("fmSweepVoltage");
        settle->setRange(0, 30000);
        settle->setValue(settings.value("gui/fm_sweep/settle", 500).toInt());
        settle->setObjectName("fmSweepSettle");
        left->addRow(tr("Sweep type"), mode);
        left->addRow(tr("Target modulation (Hz)"), target);
        left->addRow(tr("In-band suggestions"), suggestions);
        left->addRow(tr("Settling time (ms)"), settle);
        right->addRow(tr("Input voltage status"), level);
        right->addRow(tr("Input voltage (V RMS)"), volts);
        auto* input = new QPushButton(tr("FM input…"));
        connect(input, &QPushButton::clicked, this, std::move(open_input));
        right->addRow(input);

        auto* capture_actions = new QGridLayout;
        auto* file_actions = new QHBoxLayout;
        layout->addLayout(capture_actions);
        layout->addLayout(file_actions);
        capture_actions->addWidget(add, 0, 0);
        capture_actions->addWidget(cancel, 0, 1);
        capture_actions->addWidget(repeat, 1, 0);
        capture_actions->addWidget(remove, 1, 1);
        auto* files = new QToolButton;
        files->setText(tr("Sweep files"));
        files->setPopupMode(QToolButton::InstantPopup);
        auto* menu = new QMenu(files);
        files->setMenu(menu);
        export_json = menu->addAction(tr("Export JSON…"));
        export_csv = menu->addAction(tr("Export CSV…"));
        import_json = menu->addAction(tr("Import JSON…"));
        file_actions->addWidget(set_reference);
        file_actions->addWidget(auto_reference);
        file_actions->addWidget(files);
        add->setObjectName("fmSweepAdd");
        repeat->setObjectName("fmSweepRepeat");
        remove->setObjectName("fmSweepDelete");
        set_reference->setObjectName("fmSweepReference");
        cancel->setObjectName("fmSweepCancel");
        status->setObjectName("fmSweepStatus");
        reference_label->setWordWrap(true);
        status->setWordWrap(true);
        layout->addWidget(reference_label);
        layout->addWidget(status);

        table->setObjectName("fmSweepPoints");
        table->setColumnCount(15);
        table->setHorizontalHeaderLabels({
            tr("Measured Hz"), tr("Input V RMS"), tr("A1 Hz RMS"), tr("Gain dB"),
            tr("THD %"), tr("Quality"), tr("Hz RMS/V RMS"), tr("AC RMS Hz"), tr("Peak +/− Hz"),
            tr("H2 dBc"), tr("H3 dBc"), tr("N"),
            tr("Carrier offset Hz"), tr("Usable Hz"), tr("UTC time")
        });
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        table->verticalHeader()->hide();
        layout->addWidget(table, 1);
        refresh_suggestions(0, false);
        refresh();

        const auto change = [this] {
            settings.setValue("gui/fm_sweep/mode", mode->currentIndex());
            settings.setValue("gui/fm_sweep/level", level->currentIndex());
            settings.setValue("gui/fm_sweep/target", target->value());
            settings.setValue("gui/fm_sweep/voltage", volts->value());
            settings.setValue("gui/fm_sweep/settle", settle->value());
            refresh();
        };
        for (auto* box : {mode, level}) {
            connect(box, &QComboBox::currentIndexChanged, this, change);
        }
        connect(target, &QDoubleSpinBox::valueChanged, this, change);
        connect(volts, &QDoubleSpinBox::valueChanged, this, change);
        connect(settle, &QSpinBox::valueChanged, this, change);
        connect(suggestions, &QComboBox::activated, this, [this](int index) {
            if (index > 0) {
                target->setValue(suggestions->itemData(index).toDouble());
                suggestions->setCurrentIndex(0);
            }
        });
        connect(table, &QTableWidget::itemSelectionChanged, this, [this] { update_actions(); });
        connect(add, &QPushButton::clicked, this, [this] { arm(current_input(), {}); });
        connect(repeat, &QPushButton::clicked, this, [this] {
            if (const auto row = selected()) {
                arm(sweep.points()[*row].input, row);
            }
        });
        connect(cancel, &QPushButton::clicked, this, [this] {
            pending.reset();
            status->setText(tr("Capture cancelled."));
            update_actions();
        });
        connect(remove, &QPushButton::clicked, this, [this] {
            if (const auto row = selected()) {
                sweep.remove(*row);
                refresh();
            }
        });
        connect(set_reference, &QPushButton::clicked, this, [this] {
            if (!sweep.set_reference(selected())) {
                status->setText(tr("Select a valid frequency-response point for the reference."));
            }
            refresh();
        });
        connect(auto_reference, &QPushButton::clicked, this, [this] {
            sweep.set_reference({});
            refresh();
        });
        connect(export_json, &QAction::triggered, this, [this] { export_file(false); });
        connect(export_csv, &QAction::triggered, this, [this] { export_file(true); });
        connect(import_json, &QAction::triggered, this, [this] { import_file(); });
    }

    void set_active(bool enabled)
    {
        if (active == enabled) {
            return;
        }
        active = enabled;
        pending.reset();
        configure_fft();
        if (active) {
            status->setText(tr("Set the source tone and input voltage, then capture a point."));
        }
        update_actions();
    }

    void update_reading()
    {
        if (!active) {
            return;
        }
        const auto next = session.fm_sweep_snapshot();
        if (next.reading) {
            refresh_suggestions(next.reading->usable_hz, next.reading->bandwidth_known);
        } else if (next.source && next.source->bandwidth.rf_half_range_hz) {
            const auto& source = *next.source;
            const auto limit = std::min(*source.bandwidth.rf_half_range_hz - source.fm.peak_hz,
                                        source.bandwidth.baseband_limit_hz);
            refresh_suggestions(limit, true);
        } else {
            refresh_suggestions(0, false);
        }
        if (pending && next.source && next.reading) {
            if (pending->source != next.source) {
                pending->source = next.source;
                pending->capture = dmr::FmSweepCapture(pending->input.settle_ms, next.reading.get());
            } else if (pending->capture.ready(*next.reading)) {
                auto point = dmr::fm_sweep_point(
                    pending->input, *next.source, *next.reading,
                    QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs).toStdString());
                const auto message = quality(point);
                if (pending->repeat) {
                    sweep.replace(*pending->repeat, std::move(point));
                } else {
                    sweep.add(std::move(point));
                }
                pending.reset();
                status->setText(tr("Point captured · %1").arg(message));
                refresh();
            }
        }
        if (pending && !session.running()) {
            pending.reset();
            status->setText(tr("Reception ended before a settled measurement was available."));
        }
        update_actions();
    }

private:
    struct Pending {
        dmr::FmSweepInput input;
        std::optional<std::size_t> repeat;
        dmr::FmSweepCapture capture;
        std::shared_ptr<const dmr::FmSweepSource> source;
    };

    dmr::FmSweepInput current_input() const
    {
        const auto type = dmr::FmInputLevel(level->currentIndex());
        return {dmr::FmSweepMode(mode->currentIndex()), type,
                type == dmr::FmInputLevel::unrecorded ? std::nullopt :
                                                       std::optional<double>(volts->value()),
                target->value(), settle->value()};
    }

    void configure_fft()
    {
        dmr::FmSpectrumConfig config;
        config.bins = 16384; // Automatic detection includes the 20 Hz proposal.
        session.request_fm_spectrum(active ? std::optional<dmr::FmSpectrumConfig>(config) :
                                             std::nullopt);
    }

    std::optional<std::size_t> selected() const
    {
        const auto* item = table->item(table->currentRow(), 0);
        return item ? std::optional<std::size_t>(item->data(Qt::UserRole).toULongLong()) :
                      std::nullopt;
    }

    void arm(const dmr::FmSweepInput& input, std::optional<std::size_t> row)
    {
        if (!session.running() || pending || !dmr::valid_fm_sweep_input(input)) {
            return;
        }
        pending.emplace(Pending{input, row, dmr::FmSweepCapture(input.settle_ms, nullptr), {}});
        configure_fft();
        status->setText(tr("Waiting for a complete window after settling…"));
        update_actions();
    }

    void refresh_suggestions(double usable_hz, bool known)
    {
        unsigned mask = 0;
        for (std::size_t i = 0; i < dmr::fm_sweep_frequencies.size(); ++i) {
            if (known && dmr::fm_sweep_frequencies[i] + 3 < usable_hz) {
                mask |= 1u << i;
            }
        }
        if (suggestion_mask == mask) {
            return;
        }
        suggestion_mask = mask;
        suggestions->clear();
        suggestions->addItem(mask ? tr("Select a frequency…") : tr("Known passband required"));
        for (std::size_t i = 0; i < dmr::fm_sweep_frequencies.size(); ++i) {
            if (mask & (1u << i)) {
                const auto hz = dmr::fm_sweep_frequencies[i];
                suggestions->addItem(tr("%1 Hz").arg(locale().toString(hz)), hz);
            }
        }
    }

    QString number(std::optional<double> value, int digits = 2) const
    {
        return value ? locale().toString(*value, 'f', digits) : QStringLiteral("—");
    }

    QString quality(const dmr::FmSweepPoint& row) const
    {
        switch (row.quality) {
        case dmr::FmSweepQuality::no_tone: return tr("No reliable tone");
        case dmr::FmSweepQuality::frequency_mismatch: return tr("Frequency mismatch");
        case dmr::FmSweepQuality::tone_out_of_band: return tr("Tone outside usable band");
        case dmr::FmSweepQuality::valid:
            if (row.bandwidth_limited && !row.bandwidth_known) {
                return tr("Bandwidth limited · RF bandwidth unknown");
            }
            if (row.bandwidth_limited) {
                return tr("Bandwidth limited");
            }
            return row.bandwidth_known ? tr("Valid") : tr("RF bandwidth unknown");
        }
        return {};
    }

    QString voltage(const dmr::FmSweepPoint& row) const
    {
        if (!row.input.voltage_rms) {
            return QStringLiteral("—");
        }
        return row.input.level_type == dmr::FmInputLevel::nominal
                   ? tr("%1 nominal").arg(number(row.input.voltage_rms, 6))
                   : number(row.input.voltage_rms, 6);
    }

    QStringList cells(const dmr::FmSweepPoint& row, std::size_t index) const
    {
        return {number(row.frequency_hz), voltage(row), number(row.fundamental_rms_hz),
                number(sweep.relative_db(index)), number(row.thd_percent), quality(row),
                number(row.measured_hz_per_volt()), number(row.ac_rms_hz),
                tr("%1 / %2").arg(number(row.peak_positive_hz), number(row.peak_negative_hz)),
                number(row.h2_dbc), number(row.h3_dbc), QString::number(row.highest_harmonic),
                number(row.carrier_hz), number(row.usable_hz), QString::fromStdString(row.utc)};
    }

    void refresh()
    {
        const auto input = current_input();
        const auto keep = selected();
        const QSignalBlocker blocker(table);
        table->setRowCount(0);
        std::vector<FmSweepPlot::Point> measured, nominal;
        for (std::size_t i = 0; i < sweep.points().size(); ++i) {
            const auto& point = sweep.points()[i];
            if (point.input.mode != input.mode) {
                continue;
            }
            const auto row = table->rowCount();
            table->insertRow(row);
            const auto values = cells(point, i);
            for (int col = 0; col < values.size(); ++col) {
                auto* item = new QTableWidgetItem(values[col]);
                item->setData(Qt::UserRole, qulonglong(i));
                if (col != 5 && col != 14) {
                    item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                }
                table->setItem(row, col, item);
            }
            if (keep == i) {
                table->selectRow(row);
            }
            if (input.mode == dmr::FmSweepMode::frequency) {
                if (const auto gain = sweep.relative_db(i)) {
                    measured.emplace_back(*point.frequency_hz, *gain);
                }
            } else if (point.quality == dmr::FmSweepQuality::valid &&
                       point.input.voltage_rms && point.fundamental_rms_hz &&
                       std::abs(point.input.requested_hz - input.requested_hz) < 0.01) {
                auto& series = point.input.level_type == dmr::FmInputLevel::nominal ? nominal : measured;
                series.emplace_back(*point.input.voltage_rms, *point.fundamental_rms_hz);
            }
        }
        std::sort(measured.begin(), measured.end());
        std::sort(nominal.begin(), nominal.end());
        plot->set(input.mode, std::move(measured), std::move(nominal));
        const auto ref = sweep.reference_row();
        if (input.mode == dmr::FmSweepMode::level) {
            reference_label->setText(tr("Level plot for target %1 Hz").arg(number(input.requested_hz)));
        } else if (ref) {
            reference_label->setText(tr("Reference %1 Hz · %2 Hz RMS · %3")
                .arg(number(sweep.points()[*ref].frequency_hz),
                     number(sweep.points()[*ref].fundamental_rms_hz),
                     sweep.explicit_reference() ? tr("Selected") : tr("Automatic")));
        } else {
            reference_label->setText(tr("Reference defaults to the 1 kHz point when available."));
        }
        update_actions();
    }

    void update_actions()
    {
        const auto input = current_input();
        const auto row = selected();
        const bool available = active && !pending;
        const bool frequency = input.mode == dmr::FmSweepMode::frequency;
        const bool voltage_entered = input.level_type != dmr::FmInputLevel::unrecorded;
        for (auto* control : {static_cast<QWidget*>(mode), static_cast<QWidget*>(target),
                              static_cast<QWidget*>(settle), static_cast<QWidget*>(level)}) {
            control->setEnabled(available);
        }
        suggestions->setEnabled(available && suggestion_mask != 0);
        volts->setEnabled(available && voltage_entered);
        add->setToolTip(!frequency && !voltage_entered ?
                        tr("Level sweeps require a nominal or measured input voltage.") : QString{});
        add->setEnabled(available && session.running() && dmr::valid_fm_sweep_input(input));
        repeat->setEnabled(available && row.has_value() && session.running());
        remove->setEnabled(available && row.has_value());
        cancel->setEnabled(pending.has_value());
        set_reference->setEnabled(available && frequency && row.has_value());
        auto_reference->setEnabled(available && frequency && sweep.explicit_reference().has_value());
        export_json->setEnabled(available && !sweep.points().empty());
        export_csv->setEnabled(export_json->isEnabled());
        import_json->setEnabled(available);
    }

    void export_file(bool csv)
    {
        auto file = QFileDialog::getSaveFileName(this, tr("Export sweep"),
            csv ? "fm-sweep.csv" : "fm-sweep.json", csv ? tr("CSV files (*.csv)") : tr("JSON files (*.json)"));
        if (file.isEmpty()) {
            return;
        }
        try {
            fm_sweep_io::save(file, csv ? fm_sweep_io::to_csv(sweep) : fm_sweep_io::to_json(sweep).toJson());
        } catch (const std::exception& error) {
            QMessageBox::warning(this, tr("Export sweep"), QString::fromUtf8(error.what()));
        }
    }

    void import_file()
    {
        const auto file = QFileDialog::getOpenFileName(this, tr("Import sweep"), {}, tr("JSON files (*.json)"));
        if (file.isEmpty()) {
            return;
        }
        if (!sweep.points().empty() && QMessageBox::question(
                this, tr("Import sweep"), tr("Replace the current sweep with the imported data?")) != QMessageBox::Yes) {
            return;
        }
        try {
            sweep = fm_sweep_io::load(file);
            status->setText(tr("Sweep imported."));
            refresh();
        } catch (const std::exception& error) {
            QMessageBox::warning(this, tr("Import sweep"), tr("Invalid sweep file. %1")
                                     .arg(QString::fromUtf8(error.what())));
        }
    }

    dmr::Session& session;
    QSettings& settings;
    dmr::FmSweep sweep;
    std::optional<Pending> pending;
    bool active = false;
    unsigned suggestion_mask = ~0u;
    FmSweepPlot* plot = new FmSweepPlot;
    QComboBox* mode = new QComboBox;
    QComboBox* level = new QComboBox;
    QComboBox* suggestions = new QComboBox;
    QDoubleSpinBox* target = new QDoubleSpinBox;
    QDoubleSpinBox* volts = new QDoubleSpinBox;
    QSpinBox* settle = new QSpinBox;
    QPushButton* add = new QPushButton(tr("Capture point"));
    QPushButton* repeat = new QPushButton(tr("Repeat point"));
    QPushButton* remove = new QPushButton(tr("Delete point"));
    QPushButton* cancel = new QPushButton(tr("Cancel capture"));
    QPushButton* set_reference = new QPushButton(tr("Use as reference"));
    QPushButton* auto_reference = new QPushButton(tr("Auto reference"));
    QAction* export_json = nullptr;
    QAction* export_csv = nullptr;
    QAction* import_json = nullptr;
    QLabel* status = new QLabel;
    QLabel* reference_label = new QLabel;
    QTableWidget* table = new QTableWidget;
};
