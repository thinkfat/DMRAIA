#pragma once

#include "fm_transfer_io.hpp"

#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <future>
#include <limits>
#include <memory>

struct FmTransferCapture {
    std::filesystem::path iq;
    std::filesystem::path reference;
    dmr::FmReferenceInput input;
    std::shared_ptr<const dmr::FmResidualResult> result;
};

class TransferStaticPlot : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(TransferStaticPlot)

public:
    TransferStaticPlot()
    {
        setMinimumSize(320, 220);
        setObjectName("fmTransferStaticPlot");
    }

    void set(std::shared_ptr<const dmr::FmTransferResult> result, int direction)
    {
        data = std::move(result);
        series = direction;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor("#101723"));
        const auto axis = QColor("#c4cedc");
        if (!data || data->scatter[series].empty()) {
            p.setPen(axis);
            p.drawText(rect(), Qt::AlignCenter, tr("No valid samples for this direction."));
            return;
        }

        const QRectF grid(70, 38, width() - 112, height() - 96);
        double limit = 0;
        for (const auto& bin : data->static_bins[series]) {
            if (bin.count) {
                limit = std::max({limit, std::abs(bin.low_hz), std::abs(bin.high_hz)});
            }
            if (bin.q05_y_hz) {
                limit = std::max({limit, std::abs(*bin.q05_y_hz), std::abs(*bin.q95_y_hz)});
            }
        }
        for (const auto& point : data->scatter[series]) {
            limit = std::max({limit, std::abs(double(point.x_hz)), std::abs(double(point.y_hz))});
        }
        const auto quantum = std::pow(10., std::floor(std::log10(std::max(limit, 1.))));
        limit = std::max(quantum, std::ceil(limit / quantum) * quantum);
        const auto pos = [&](double x, double y) {
            return QPointF(grid.center().x() + grid.width() * x / (2 * limit),
                           grid.center().y() - grid.height() * y / (2 * limit));
        };
        for (int i = 0; i <= 4; ++i) {
            const auto v = (i - 2) * limit / 2;
            const auto px = pos(v, -limit).x();
            const auto py = pos(-limit, v).y();
            p.setPen(QColor(i == 2 ? "#5b6d84" : "#344354"));
            p.drawLine(QPointF(px, grid.top()), QPointF(px, grid.bottom()));
            p.drawLine(QPointF(grid.left(), py), QPointF(grid.right(), py));
            const auto label = locale().toString(v, 'f', 0);
            p.setPen(axis);
            p.drawText(QRectF(px - 42, grid.bottom() + 2, 84, 20), Qt::AlignCenter, label);
            p.drawText(QRectF(0, py - 10, grid.left() - 6, 20), Qt::AlignRight | Qt::AlignVCenter, label);
        }
        p.drawText(QPointF(grid.left(), 16), tr("Measured deviation (Hz)"));
        p.drawText(QPointF(grid.left(), height() - 6), tr("Reference deviation (Hz)"));
        p.setPen(QPen(QColor("#708299"), 1, Qt::DashLine));
        p.drawLine(pos(-limit, -limit), pos(limit, limit));

        p.save();
        p.setClipRect(grid.adjusted(0, 0, 1, 1));
        p.setPen(QColor("#63e2e8"));
        for (const auto& point : data->scatter[series]) {
            p.drawPoint(pos(point.x_hz, point.y_hz));
        }
        p.setPen(QPen(QColor("#ffb75a"), 1.5));
        p.setBrush(QColor("#ffb75a"));
        for (const auto& bin : data->static_bins[series]) {
            if (bin.mean_x_hz) {
                const auto x = *bin.mean_x_hz;
                p.drawLine(pos(x, *bin.q05_y_hz), pos(x, *bin.q95_y_hz));
                p.drawEllipse(pos(x, *bin.mean_y_hz), 2.5, 2.5);
            }
        }
        p.restore();
        p.drawText(QPointF(grid.left(), 32), tr("Bin mean and 5–95% quantiles"));
    }

private:
    std::shared_ptr<const dmr::FmTransferResult> data;
    int series = 0;
};

class TransferDynamicPlot : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(TransferDynamicPlot)

public:
    TransferDynamicPlot()
    {
        setMinimumSize(320, 300);
        setObjectName("fmTransferDynamicPlot");
    }

    void set(std::shared_ptr<const dmr::FmTransferResult> result, int max_hz, double coherence)
    {
        data = std::move(result);
        limit_hz = max_hz;
        coherence_floor = coherence;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor("#101723"));
        const auto axis = QColor("#c4cedc");
        if (!data || data->frequency_bins.empty()) {
            p.setPen(axis);
            p.drawText(rect(), Qt::AlignCenter, tr("Run the transfer analysis first."));
            return;
        }

        const double row_height = (height() - 25) / 4.;
        const QRectF area(72, 0, width() - 107, height());
        const auto x = [&](double frequency) {
            return area.left() + area.width() * frequency / limit_hz;
        };
        const auto& bins = data->frequency_bins;
        const auto end = std::upper_bound(bins.begin(), bins.end(), limit_hz,
            [](double limit, const auto& bin) { return limit < bin.frequency_hz; });
        const auto draw = [&](int row, const QString& title, const auto& accessor,
                              double lo, double hi, QColor color) {
            p.setPen(axis);
            p.drawText(QPointF(area.left(), row * row_height + 13), title);
            const QRectF grid(area.left(), row * row_height + 17, area.width(), row_height - 22);
            if (row != 3) {
                auto minimum = std::numeric_limits<double>::infinity();
                auto maximum = -minimum;
                for (auto it = bins.begin(); it != end; ++it) {
                    if (const auto value = accessor(*it)) {
                        minimum = std::min(minimum, *value);
                        maximum = std::max(maximum, *value);
                    }
                }
                lo = std::min(lo, minimum);
                hi = std::max(hi, maximum);
            }
            const auto y = [&](double value) { return grid.bottom() - grid.height() * (value - lo) / (hi - lo); };
            for (int tick = 0; tick <= 4; ++tick) {
                const auto px = x(tick * limit_hz / 4.);
                p.setPen(QColor("#344354"));
                p.drawLine(QPointF(px, grid.top()), QPointF(px, grid.bottom()));
                if (row == 3) {
                    p.setPen(axis);
                    p.drawText(QRectF(px - 29, grid.bottom() + 3, 58, 19), Qt::AlignCenter,
                               tr("%1 kHz").arg(locale().toString(tick * (limit_hz / 4000.), 'g', 4)));
                }
            }
            for (int tick = 0; tick <= 2; ++tick) {
                const auto value = lo + tick * (hi - lo) / 2;
                p.setPen(QColor("#344354"));
                p.drawLine(QPointF(grid.left(), y(value)), QPointF(grid.right(), y(value)));
                p.setPen(axis);
                p.drawText(QRectF(0, y(value) - 8, grid.left() - 6, 16),
                           Qt::AlignRight | Qt::AlignVCenter, locale().toString(value, 'g', 4));
            }
            p.save();
            p.setClipRect(grid.adjusted(0, 0, 1, 1));
            const auto width = x(bins[1].frequency_hz) - x(0);
            for (auto it = bins.begin(); it != end; ++it) {
                if (it->quality != dmr::TransferBinQuality::valid) {
                    p.fillRect(QRectF(x(it->frequency_hz) - width / 2, grid.top(),
                                      width, grid.height()), QColor(250, 190, 110, 30));
                }
            }
            if (row == 3) {
                p.setPen(QPen(QColor("#ffb75a"), 1, Qt::DashLine));
                p.drawLine(QPointF(grid.left(), y(coherence_floor)),
                           QPointF(grid.right(), y(coherence_floor)));
            }
            p.setPen(QPen(color, 1.3));
            QPainterPath line;
            bool adjoining = false;
            for (auto it = bins.begin(); it != end; ++it) {
                if (const auto value = accessor(*it)) {
                    const QPointF point(x(it->frequency_hz), y(*value));
                    if (adjoining) {
                        line.lineTo(point);
                    } else {
                        line.moveTo(point);
                        p.drawPoint(point);
                    }
                    adjoining = true;
                } else {
                    adjoining = false;
                }
            }
            p.drawPath(line);
            p.restore();
        };
        draw(0, tr("Magnitude (dB)"), [](const auto& b) { return b.magnitude_db; }, -3, 3,
             QColor("#63e2e8"));
        draw(1, tr("Phase (°)"), [](const auto& b) { return b.phase_deg; }, -10, 10,
             QColor("#c594ef"));
        draw(2, tr("Group delay (µs)"), [](const auto& b) -> std::optional<double> {
            return b.group_delay_seconds ? std::optional<double>(*b.group_delay_seconds * 1e6)
                                         : std::nullopt;
        }, -25, 25, QColor("#a7d481"));
        draw(3, tr("Coherence"), [](const auto& b) { return b.coherence; }, 0, 1,
             QColor("#63e2e8"));
    }

private:
    std::shared_ptr<const dmr::FmTransferResult> data;
    int limit_hz = 6000;
    double coherence_floor = .8;
};

class FmTransferDialog : public QDialog {
    Q_DECLARE_TR_FUNCTIONS(FmTransferDialog)

public:
    FmTransferDialog(QSettings& preferences, QWidget* parent)
        : QDialog(parent), settings(preferences)
    {
        setObjectName("fmTransferDialog");
        setWindowTitle(tr("FM transfer characteristic"));
        resize(950, 710);
        auto* layout = new QVBoxLayout(this);
        layout->addWidget(source_label);
        auto* forms = new QHBoxLayout;
        auto* left = new QFormLayout;
        auto* right = new QFormLayout;
        forms->addLayout(left, 1);
        forms->addLayout(right, 1);
        layout->addLayout(forms);
        reference->addItems({tr("Receiver model"), tr("Nominal")});
        reference->setCurrentIndex(std::clamp(settings.value(key("reference"), 0).toInt(), 0, 1));
        static_bins->setRange(8, 256);
        static_bins->setValue(settings.value(key("staticBins"), 48).toInt());
        for (int n = 512; n <= 16384; n *= 2) {
            fft_size->addItem(QString::number(n), n);
        }
        const auto selected = fft_size->findData(settings.value(key("fftSize"), 512).toInt());
        fft_size->setCurrentIndex(std::max(selected, 0));
        coherence->setRange(.05, 1);
        coherence->setDecimals(2);
        coherence->setSingleStep(.05);
        coherence->setValue(settings.value(key("coherence"), .8).toDouble());
        left->addRow(tr("Reference"), reference);
        left->addRow(tr("Static bin count"), static_bins);
        right->addRow(tr("Welch FFT length"), fft_size);
        right->addRow(tr("Minimum coherence"), coherence);
        auto* actions = new QHBoxLayout;
        layout->addLayout(actions);
        for (auto* button : {run, cancel_button, save}) {
            button->setAutoDefault(false);
            actions->addWidget(button);
        }
        run->setObjectName("fmTransferAnalyze");
        status->setObjectName("fmTransferStatus");
        status->setWordWrap(true);
        layout->addWidget(status);

        auto* tabs = new QTabWidget;
        tabs->setObjectName("fmTransferTabs");
        layout->addWidget(tabs, 1);
        auto* static_page = new QWidget;
        auto* static_layout = new QVBoxLayout(static_page);
        direction->addItems({tr("All samples"), tr("Rising edges"), tr("Falling edges")});
        direction->setObjectName("fmTransferDirection");
        static_layout->addWidget(direction);
        static_layout->addWidget(static_plot, 2);
        model_summary->setWordWrap(true);
        model_summary->setObjectName("fmTransferFitSummary");
        static_layout->addWidget(model_summary);
        configure_table(static_table, {tr("Reference range (Hz)"), tr("Count"), tr("Mean (Hz)"),
                                      tr("Std. dev. (Hz)"), tr("P05 (Hz)"), tr("Median (Hz)"),
                                      tr("P95 (Hz)")});
        static_table->setObjectName("fmTransferStaticBins");
        static_layout->addWidget(static_table, 1);
        tabs->addTab(static_page, tr("Static characteristic"));

        auto* dynamic_page = new QWidget;
        auto* dynamic_layout = new QVBoxLayout(dynamic_page);
        auto* zoom_form = new QFormLayout;
        for (int hz : {3000, 6000, 12000, 24000}) {
            zoom->addItem(tr("%1 kHz").arg(hz / 1000), hz);
        }
        zoom->setCurrentIndex(1);
        zoom_form->addRow(tr("Frequency range"), zoom);
        dynamic_layout->addLayout(zoom_form);
        dynamic_summary->setWordWrap(true);
        dynamic_summary->setObjectName("fmTransferDynamicSummary");
        dynamic_layout->addWidget(dynamic_summary);
        dynamic_layout->addWidget(dynamic_plot, 2);
        configure_table(dynamic_table, {tr("Frequency (Hz)"), tr("Reference PSD (Hz²/Hz)"),
                       tr("Magnitude (dB)"), tr("Phase (°)"), tr("Group delay (µs)"),
                       tr("Coherence"), tr("Quality")});
        dynamic_table->setObjectName("fmTransferFrequencyBins");
        dynamic_layout->addWidget(dynamic_table, 1);
        tabs->addTab(dynamic_page, tr("Dynamic response"));

        timer.setInterval(30);
        connect(&timer, &QTimer::timeout, this, &FmTransferDialog::poll);
        connect(run, &QPushButton::clicked, this, &FmTransferDialog::analyze);
        connect(cancel_button, &QPushButton::clicked, this, [this] {
            cancel->store(true);
            status->setText(tr("Cancelling…"));
        });
        connect(save, &QPushButton::clicked, this, &FmTransferDialog::export_data);
        connect(direction, &QComboBox::currentIndexChanged, this, &FmTransferDialog::update_static);
        connect(zoom, &QComboBox::currentIndexChanged, this, &FmTransferDialog::update_dynamic);
        const auto changed = [this] {
            if (data) {
                stale = true;
                status->setText(tr("Settings changed. Analyze transfer to apply them."));
                controls();
            }
        };
        connect(reference, &QComboBox::currentIndexChanged, this, changed);
        connect(fft_size, &QComboBox::currentIndexChanged, this, changed);
        connect(static_bins, &QSpinBox::valueChanged, this, changed);
        connect(coherence, &QDoubleSpinBox::valueChanged, this, changed);
        controls();
    }

    ~FmTransferDialog() override
    {
        if (job.valid()) {
            cancel->store(true);
            job.wait();
        }
    }

    void use(std::shared_ptr<const FmTransferCapture> next)
    {
        if (job.valid() || capture == next) {
            return;
        }
        capture = std::move(next);
        auto label = tr("Source %1").arg(QString::fromStdString(capture->iq.filename().string()));
        if (capture->input.symbol_source == dmr::FmReferenceSource::receiver_decisions) {
            label += tr(" · Receiver decisions");
        }
        source_label->setText(label);
        analyze();
    }

protected:
    void closeEvent(QCloseEvent* event) override
    {
        if (job.valid() && !exporting) {
            cancel->store(true);
        }
        QDialog::closeEvent(event);
    }

private:
    static QString key(const char* setting)
    {
        return QStringLiteral("gui/fm_transfer/") + QString::fromLatin1(setting);
    }

    static void configure_table(QTableWidget* table, const QStringList& headings)
    {
        table->setColumnCount(headings.size());
        table->setHorizontalHeaderLabels(headings);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->verticalHeader()->hide();
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    }

    static void fill_row(QTableWidget* table, int row, const QStringList& values)
    {
        for (int col = 0; col < values.size(); ++col) {
            auto* item = new QTableWidgetItem(values[col]);
            item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            table->setItem(row, col, item);
        }
    }

    QString number(std::optional<double> value, int digits = 2) const
    {
        return value ? locale().toString(*value, 'f', digits) : QStringLiteral("—");
    }

    QString quality(dmr::TransferBinQuality value) const
    {
        using Q = dmr::TransferBinQuality;
        switch (value) {
        case Q::valid: return tr("Valid");
        case Q::dc: return tr("DC omitted");
        case Q::insufficient_segments: return tr("Too few windows");
        case Q::weak_reference: return tr("Weak reference");
        case Q::low_coherence: return tr("Low coherence");
        }
        return {};
    }

    QString describe_model(const std::optional<dmr::TransferStaticModel>& model) const
    {
        if (!model) {
            return tr("Fit unavailable");
        }
        const auto& x = *model;
        return tr("Offset %1 Hz, gain %2, quadratic %3 /Hz · fit %4 Hz RMS · validation %5 Hz RMS · %6 validation samples unsupported")
            .arg(number(x.coefficients[0]), number(x.coefficients[1], 4),
                 number(x.coefficients[2], 7), number(x.fit_rms_hz), number(x.validation_rms_hz),
                 locale().toString(qulonglong(x.unsupported_validation_count)));
    }

    void update_static()
    {
        const auto selected = direction->currentIndex();
        static_plot->set(data, selected);
        static_table->setRowCount(0);
        if (!data) {
            model_summary->clear();
            return;
        }
        model_summary->setText(tr("All-sample linear fit · %1\nAll-sample quadratic fit · %2")
                                   .arg(describe_model(data->linear), describe_model(data->quadratic)));
        const auto& bins = data->static_bins[selected];
        static_table->setRowCount(bins.size());
        for (std::size_t row = 0; row < bins.size(); ++row) {
            const auto& b = bins[row];
            fill_row(static_table, row, {tr("%1 … %2").arg(number(b.low_hz), number(b.high_hz)),
                 locale().toString(qulonglong(b.count)), number(b.mean_y_hz), number(b.stddev_y_hz),
                 number(b.q05_y_hz), number(b.median_y_hz), number(b.q95_y_hz)});
        }
    }

    void update_dynamic()
    {
        const auto limit = zoom->currentData().toInt();
        dynamic_plot->set(data, limit, config.minimum_coherence);
        dynamic_table->setRowCount(0);
        if (!data) {
            dynamic_summary->clear();
            return;
        }
        const auto end = std::upper_bound(data->frequency_bins.begin(), data->frequency_bins.end(),
            limit, [](double hz, const auto& bin) { return hz < bin.frequency_hz; });
        const auto bins = end - data->frequency_bins.begin();
        const auto valid = std::count_if(data->frequency_bins.begin(), end,
            [](const auto& b) { return b.quality == dmr::TransferBinQuality::valid; });
        dynamic_summary->setText(tr("%1 Welch windows · %2 / %3 usable bins in view · removed alignment delay %4 samples")
            .arg(qulonglong(data->dynamic_segments)).arg(valid).arg(bins)
            .arg(number(data->removed_delay_samples, 3)));
        dynamic_table->setRowCount(bins);
        for (int i = 0; i < bins; ++i) {
            const auto& b = data->frequency_bins[i];
            const auto delay = b.group_delay_seconds ? std::optional<double>(*b.group_delay_seconds * 1e6)
                                                     : std::nullopt;
            fill_row(dynamic_table, i, {number(b.frequency_hz),
                locale().toString(b.reference_psd, 'g', 4), number(b.magnitude_db),
                number(b.phase_deg), number(delay), number(b.coherence, 3), quality(b.quality)});
        }
    }

    void analyze()
    {
        if (job.valid() || !capture) {
            return;
        }
        data.reset();
        stale = false;
        config.reference = reference->currentIndex() == 0 ? dmr::TransferReference::receiver_model
                                                         : dmr::TransferReference::nominal;
        config.static_bins = static_bins->value();
        config.fft_size = fft_size->currentData().toInt();
        config.minimum_coherence = coherence->value();
        settings.setValue(key("reference"), reference->currentIndex());
        settings.setValue(key("staticBins"), config.static_bins);
        settings.setValue(key("fftSize"), config.fft_size);
        settings.setValue(key("coherence"), config.minimum_coherence);
        update_static();
        update_dynamic();
        cancel = std::make_shared<std::atomic<bool>>(false);
        exporting = false;
        job = std::async(std::launch::async, [source = capture->result, cfg = config, stop = cancel] {
            return std::make_shared<const dmr::FmTransferResult>(
                dmr::analyze_fm_transfer(*source, cfg, [&] { return stop->load(); }));
        });
        status->setText(tr("Estimating the FM transfer characteristic…"));
        controls();
        timer.start();
    }

    void export_data()
    {
        if (!data || job.valid()) {
            return;
        }
        const auto dir = QFileDialog::getExistingDirectory(this, tr("Export FM transfer"));
        if (dir.isEmpty()) {
            return;
        }
        cancel = std::make_shared<std::atomic<bool>>(false);
        exporting = true;
        job = std::async(std::launch::async,
            [out = std::filesystem::path(QFile::encodeName(dir).constData()),
             source = capture, cfg = config, result = data] {
                dmr::export_fm_transfer(out, source->iq, source->reference, source->input,
                                        *source->result, cfg, *result);
                return std::shared_ptr<const dmr::FmTransferResult>{};
            });
        status->setText(tr("Exporting FM transfer…"));
        controls();
        timer.start();
    }

    void poll()
    {
        if (job.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready) {
            return;
        }
        timer.stop();
        try {
            auto result = job.get();
            if (cancel->load()) {
                status->setText(tr("Cancelled."));
            } else if (result) {
                data = std::move(result);
                update_static();
                update_dynamic();
                status->setText(tr("%1 valid samples · dynamic response is the best linear approximation")
                                    .arg(locale().toString(qulonglong(data->valid_samples))));
            } else {
                status->setText(tr("FM transfer exported."));
            }
        } catch (const std::exception& error) {
            status->setText(cancel->load() ? tr("Cancelled.") : QString::fromUtf8(error.what()));
        }
        controls();
    }

    void controls()
    {
        const bool busy = job.valid();
        reference->setEnabled(!busy);
        static_bins->setEnabled(!busy);
        fft_size->setEnabled(!busy);
        coherence->setEnabled(!busy);
        run->setEnabled(!busy && bool(capture));
        cancel_button->setEnabled(busy && !exporting);
        save->setEnabled(!busy && !stale && bool(data));
    }

    QSettings& settings;
    QTimer timer;
    dmr::FmTransferConfig config;
    bool exporting = false;
    bool stale = false;
    std::shared_ptr<const FmTransferCapture> capture;
    std::shared_ptr<const dmr::FmTransferResult> data;
    std::shared_ptr<std::atomic<bool>> cancel;
    std::future<std::shared_ptr<const dmr::FmTransferResult>> job;
    QComboBox* reference = new QComboBox;
    QSpinBox* static_bins = new QSpinBox;
    QComboBox* fft_size = new QComboBox;
    QDoubleSpinBox* coherence = new QDoubleSpinBox;
    QComboBox* direction = new QComboBox;
    QComboBox* zoom = new QComboBox;
    QLabel* source_label = new QLabel;
    QLabel* status = new QLabel;
    QLabel* model_summary = new QLabel;
    QLabel* dynamic_summary = new QLabel;
    QTableWidget* static_table = new QTableWidget;
    QTableWidget* dynamic_table = new QTableWidget;
    TransferStaticPlot* static_plot = new TransferStaticPlot;
    TransferDynamicPlot* dynamic_plot = new TransferDynamicPlot;
    QPushButton* run = new QPushButton(tr("Analyze transfer"));
    QPushButton* cancel_button = new QPushButton(tr("Cancel"));
    QPushButton* save = new QPushButton(tr("Export…"));
};
