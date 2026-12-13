#pragma once

#include "fm_residual_io.hpp"
#include "fm_transfer_dialog.hpp"

#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QFileDialog>
#include <QFile>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <future>
#include <memory>

class FmResidualPlot : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(FmResidualPlot)

public:
    FmResidualPlot()
    {
        setMinimumSize(420, 270);
        setObjectName("fmResidualPlot");
    }

    void set(std::shared_ptr<const dmr::FmResidualResult> next, int first,
             int samples, int comparison)
    {
        result = std::move(next);
        start = first;
        count = samples;
        rx_model = comparison == 0;
        uncorrected = comparison == 2;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor("#101723"));
        if (!result || start >= int(result->samples.size())) {
            p.setPen(QColor("#c4cedc"));
            p.drawText(rect(), Qt::AlignCenter, tr("Open IQ and its TX symbol reference."));
            return;
        }
        const int length = std::min(count, int(result->samples.size()) - start);
        const auto width_px = width() - 115;
        const double usable_height = height() - 73;
        const QRectF upper(80, 23, width_px, .64 * usable_height);
        const QRectF lower(80, upper.bottom() + 24, width_px, .36 * usable_height);
        const auto& fit = rx_model ? result->modeled : result->nominal;
        const auto prediction = [&](const dmr::FmResidualSample& sample) {
            if (uncorrected) {
                return double(sample.nominal_hz);
            }
            return dmr::fitted_reference_sample(*fit, rx_model ? sample.modeled_hz : sample.nominal_hz);
        };
        double deviation = 100;
        double residual = 1;
        for (int i = start; i < start + length; ++i) {
            const auto& sample = result->samples[i];
            if (sample.measured_valid) {
                deviation = std::max(deviation, std::abs(double(sample.measured_hz)));
            }
            if (sample.comparison_valid && fit) {
                deviation = std::max(deviation, std::abs(prediction(sample)));
                residual = std::max(residual, std::abs(sample.measured_hz - prediction(sample)));
            }
        }
        const auto scale = [](double limit) {
            const auto unit = std::pow(10, std::floor(std::log10(limit)));
            return std::ceil(limit / unit) * unit;
        };
        deviation = scale(deviation);
        residual = scale(residual);
        const auto axis = QColor("#c4cedc");
        const auto grid = [&](const QRectF& rect, double limit) {
            p.setPen(QColor("#344354"));
            p.drawRect(rect);
            p.drawLine(QPointF(rect.left(), rect.center().y()), QPointF(rect.right(), rect.center().y()));
            for (int i = 0; i <= 2; ++i) {
                const auto y = rect.top() + i * rect.height() / 2;
                p.setPen(axis);
                p.drawText(QRectF(0, y - 10, rect.left() - 6, 20),
                           Qt::AlignRight | Qt::AlignVCenter,
                           tr("%1 Hz").arg(locale().toString((1 - i) * limit, 'f', 0)));
            }
        };
        grid(upper, deviation);
        grid(lower, residual);
        const auto measurement_color = QColor("#63e2e8");
        const auto reference_color = QColor("#ffb75a");
        const auto residual_color = QColor("#c594ef");
        p.setPen(measurement_color);
        p.drawText(QPointF(upper.left(), 16), tr("Measured FM"));
        p.setPen(reference_color);
        p.drawText(QPointF(upper.left() + 115, 16), rx_model ? tr("RX-model reference")
                                                           : tr("Nominal reference"));
        p.setPen(residual_color);
        p.drawText(QPointF(lower.left(), lower.top() - 5), tr("Residual"));
        p.setPen(axis);
        for (int i = 0; i <= 2; ++i) {
            const auto x = lower.left() + i * lower.width() / 2;
            const auto ms = 1000 * (result->source_time_zero_seconds +
                                     (start + i * length / 2.0) / result->rate);
            p.drawText(QRectF(x - 58, lower.bottom() + 4, 116, 22), Qt::AlignCenter,
                       tr("%1 ms").arg(locale().toString(ms, 'f', 2)));
        }

        const int columns = std::min(length, width_px);
        const auto x = [&](int bin) { return upper.left() + bin * upper.width() / columns; };
        for (int bin = 0; bin < columns; ++bin) {
            const auto first = start + bin * length / columns;
            const auto last = start + (bin + 1) * length / columns;
            if (std::any_of(result->samples.begin() + first, result->samples.begin() + last,
                            [](const auto& s) { return !s.comparison_valid; })) {
                const auto shade = [&](const QRectF& rect) {
                    p.fillRect(QRectF(x(bin), rect.top(), x(bin + 1) - x(bin), rect.height()),
                               QColor(170, 170, 175, 45));
                };
                shade(upper);
                shade(lower);
            }
        }

        const auto draw = [&](const QRectF& rect, double limit, QColor color, const auto& value) {
            p.save();
            p.setClipRect(rect.adjusted(0, 0, 1, 1));
            p.setPen(color);
            QPainterPath line;
            bool adjoining = false;
            for (int bin = 0; bin < columns; ++bin) {
                const auto first = start + bin * length / columns;
                const auto last = start + (bin + 1) * length / columns;
                auto lo = limit;
                auto hi = -limit;
                bool valid = true;
                for (int i = first; i < last; ++i) {
                    const auto v = value(result->samples[i]);
                    if (!v) {
                        valid = false;
                        break;
                    }
                    lo = std::min(lo, *v);
                    hi = std::max(hi, *v);
                }
                if (!valid) {
                    adjoining = false;
                    continue;
                }
                const auto at = (x(bin) + x(bin + 1)) / 2;
                const auto y = [&](double hz) { return rect.center().y() - hz * rect.height() / (2 * limit); };
                p.drawLine(QPointF(at, y(lo)), QPointF(at, y(hi)));
                const QPointF point(at, y((lo + hi) / 2));
                if (adjoining) {
                    line.lineTo(point);
                } else {
                    line.moveTo(point);
                }
                adjoining = true;
            }
            p.drawPath(line);
            p.restore();
        };
        draw(upper, deviation, measurement_color, [](const auto& sample) -> std::optional<double> {
            return sample.measured_valid ? std::optional<double>(sample.measured_hz) : std::nullopt;
        });
        draw(upper, deviation, reference_color, [&](const auto& sample) -> std::optional<double> {
            return sample.comparison_valid && fit ? std::optional<double>(prediction(sample)) : std::nullopt;
        });
        draw(lower, residual, residual_color, [&](const auto& sample) -> std::optional<double> {
            return sample.comparison_valid && fit ? std::optional<double>(sample.measured_hz - prediction(sample))
                                                  : std::nullopt;
        });
    }

private:
    std::shared_ptr<const dmr::FmResidualResult> result;
    int start = 0;
    int count = 960;
    bool rx_model = true;
    bool uncorrected = false;
};

class FmResidualDialog : public QDialog {
    Q_DECLARE_TR_FUNCTIONS(FmResidualDialog)

public:
    FmResidualDialog(QSettings& preferences, QWidget* parent)
        : QDialog(parent), settings(preferences)
    {
        setWindowTitle(tr("FM reference and residual"));
        setObjectName("fmResidualDialog");
        resize(900, 600);
        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout;
        layout->addLayout(form);
        bind_file(form, iq, tr("Recorded IQ"), tr("Open IQ file"), {});
        bind_file(form, reference, tr("TX symbol CSV"), tr("Open TX symbol reference"), tr("CSV files (*.csv)"));
        iq->setObjectName("fmResidualIq");
        reference->setObjectName("fmResidualReference");
        auto* controls = new QHBoxLayout;
        layout->addLayout(controls);
        run->setObjectName("fmResidualAnalyze");
        cancel_button->setObjectName("fmResidualCancel");
        run->setAutoDefault(false);
        transfer_button->setObjectName("fmResidualTransfer");
        for (auto* button : {run, cancel_button, export_button, transfer_button}) {
            controls->addWidget(button);
        }
        layout->addWidget(plot, 1);
        auto* navigation = new QHBoxLayout;
        comparison->addItems({tr("RX-model comparison"), tr("Nominal affine comparison"),
                              tr("Uncorrected nominal comparison")});
        comparison->setObjectName("fmResidualComparison");
        for (int ms : {20, 100, 500, 2000, 10000}) {
            span->addItem(tr("%1 ms").arg(ms), ms);
        }
        navigation->addWidget(comparison);
        navigation->addWidget(span);
        navigation->addWidget(position, 1);
        layout->addLayout(navigation);
        summary->setObjectName("fmResidualSummary");
        summary->setWordWrap(true);
        layout->addWidget(summary);
        status->setObjectName("fmResidualStatus");
        status->setWordWrap(true);
        layout->addWidget(status);

        timer.setInterval(30);
        connect(&timer, &QTimer::timeout, this, &FmResidualDialog::poll);
        connect(run, &QPushButton::clicked, this, &FmResidualDialog::analyze);
        connect(cancel_button, &QPushButton::clicked, this, [this] {
            cancel->store(true);
            status->setText(tr("Cancelling…"));
        });
        connect(export_button, &QPushButton::clicked, this, &FmResidualDialog::export_data);
        connect(transfer_button, &QPushButton::clicked, this, [this] {
            if (!transfer_dialog) {
                transfer_dialog = std::make_unique<FmTransferDialog>(settings, this);
            }
            transfer_dialog->use(analysis);
            transfer_dialog->show();
            transfer_dialog->raise();
            transfer_dialog->activateWindow();
        });
        connect(position, &QSlider::valueChanged, this, &FmResidualDialog::redraw);
        connect(span, &QComboBox::currentIndexChanged, this, &FmResidualDialog::redraw);
        connect(comparison, &QComboBox::currentIndexChanged, this, &FmResidualDialog::redraw);
        connect(iq, &QLineEdit::textChanged, this, &FmResidualDialog::controls_enabled);
        connect(reference, &QLineEdit::textChanged, this, &FmResidualDialog::controls_enabled);
        controls_enabled();
    }

    ~FmResidualDialog() override
    {
        if (job.valid()) {
            cancel->store(true);
            job.wait();
        }
    }

    void offer_recording(const QString& path)
    {
        if (!job.valid() && iq->text().isEmpty()) {
            iq->setText(path);
        }
    }

protected:
    void closeEvent(QCloseEvent* event) override
    {
        if (job.valid()) {
            cancel->store(true);
        }
        QDialog::closeEvent(event);
    }

private:
    using Analysis = FmTransferCapture;

    static std::filesystem::path filename(const QString& name)
    {
        return QFile::encodeName(name).constData();
    }

    void bind_file(QFormLayout* form, QLineEdit* edit, const QString& label,
                   const QString& title, const QString& filter)
    {
        auto* row = new QHBoxLayout;
        auto* browse = new QPushButton(tr("Browse…"));
        browse->setAutoDefault(false);
        connect(browse, &QPushButton::clicked, this, [this, edit, title, filter] {
            const auto selected = QFileDialog::getOpenFileName(this, title, edit->text(), filter);
            if (!selected.isEmpty()) {
                edit->setText(selected);
            }
        });
        row->addWidget(edit, 1);
        row->addWidget(browse);
        form->addRow(label, row);
    }

    void analyze()
    {
        if (job.valid()) {
            return;
        }
        cancel = std::make_shared<std::atomic<bool>>(false);
        analysis.reset();
        summary->clear();
        redraw();
        status->setText(tr("Aligning the FM reference…"));
        job = std::async(std::launch::async,
            [capture = filename(iq->text()), symbols = filename(reference->text()), stop = cancel] {
                auto input = dmr::read_fm_reference(symbols);
                auto result = dmr::analyze_fm_reference(capture, input, [&] { return stop->load(); });
                auto shared = std::make_shared<const dmr::FmResidualResult>(std::move(result));
                return std::make_shared<const Analysis>(Analysis{capture, symbols, std::move(input), shared});
            });
        controls_enabled();
        timer.start();
    }

    void export_data()
    {
        if (job.valid() || !analysis) {
            return;
        }
        const auto directory = QFileDialog::getExistingDirectory(this, tr("Export FM residual"));
        if (directory.isEmpty()) {
            return;
        }
        cancel = std::make_shared<std::atomic<bool>>(false);
        status->setText(tr("Exporting FM residual…"));
        job = std::async(std::launch::async,
            [out = filename(directory), data = analysis, stop = cancel] {
                dmr::export_fm_residual(out, data->iq, data->reference, data->input, *data->result,
                                        [&] { return stop->load(); });
                return std::shared_ptr<const Analysis>{};
            });
        controls_enabled();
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
            if (result && !cancel->load()) {
                analysis = std::move(result);
                const auto& r = *analysis->result;
                redraw();
                if (r.nominal && r.modeled) {
                    position->setValue(int(std::find_if(r.samples.begin(), r.samples.end(),
                        [](const auto& s) { return s.comparison_valid; }) - r.samples.begin()));
                    const auto valid = tr("%1 valid samples · grey areas are excluded")
                                           .arg(locale().toString(qulonglong(r.valid)));
                    status->setText(analysis->input.symbol_source == dmr::FmReferenceSource::receiver_decisions
                        ? tr("Receiver decisions · %1").arg(valid) : valid);
                } else {
                    status->setText(tr("No reliable alignment. Check symbol timing and valid signal intervals."));
                }
                redraw();
            } else if (cancel->load()) {
                status->setText(tr("Cancelled."));
            } else {
                status->setText(tr("FM residual exported."));
            }
        } catch (const std::exception& error) {
            status->setText(cancel->load() ? tr("Cancelled.") : QString::fromUtf8(error.what()));
        }
        controls_enabled();
    }

    void redraw()
    {
        const auto result = analysis ? analysis->result : nullptr;
        const auto samples = span->currentData().toInt() * dmr::FmMeasurement::rate / 1000;
        const auto size = result ? int(result->samples.size()) : 0;
        position->setRange(0, std::max(0, size - samples));
        const auto mode = comparison->currentIndex();
        plot->set(result, position->value(), samples, mode);
        if (!result || !result->nominal || !result->modeled) {
            summary->clear();
            return;
        }
        const auto& fit = mode == 0 ? *result->modeled : *result->nominal;
        const auto fmt = [&](double value, int digits = 2) {
            return locale().toString(value, 'f', digits);
        };
        const auto percent = [&](double rms) { return fmt(100 * rms / result->inner_hz); };
        const auto metrics =
            tr("Uncorrected %1 Hz (%2%) · Nominal fit %3 Hz (%4%) · RX-model fit %5 Hz (%6% of inner deviation)")
                .arg(fmt(result->uncorrected_rms_hz), percent(result->uncorrected_rms_hz),
                     fmt(result->nominal->rms_hz), percent(result->nominal->rms_hz),
                     fmt(result->modeled->rms_hz), percent(result->modeled->rms_hz));
        const auto parameters = mode == 2
            ? tr("\nTime alignment only · delay %1 samples").arg(fmt(fit.delay_samples, 3))
            : tr("\nSelected fit · delay %1 samples · offset %2 Hz · gain %3 · correlation %4")
                 .arg(fmt(fit.delay_samples, 3), fmt(fit.offset_hz), fmt(fit.gain, 5),
                      fmt(fit.correlation, 4));
        summary->setText(metrics + parameters);
    }

    void controls_enabled()
    {
        const bool busy = job.valid();
        run->setEnabled(!busy && !iq->text().isEmpty() && !reference->text().isEmpty());
        cancel_button->setEnabled(busy);
        export_button->setEnabled(!busy && bool(analysis));
        transfer_button->setEnabled(!busy && analysis && analysis->result->valid > 0);
    }

    QSettings& settings;
    std::unique_ptr<FmTransferDialog> transfer_dialog;
    std::future<std::shared_ptr<const Analysis>> job;
    std::shared_ptr<std::atomic<bool>> cancel;
    std::shared_ptr<const Analysis> analysis;
    QTimer timer;
    FmResidualPlot* plot = new FmResidualPlot;
    QLineEdit* iq = new QLineEdit;
    QLineEdit* reference = new QLineEdit;
    QPushButton* run = new QPushButton(tr("Analyze IQ"));
    QPushButton* cancel_button = new QPushButton(tr("Cancel"));
    QPushButton* export_button = new QPushButton(tr("Export…"));
    QPushButton* transfer_button = new QPushButton(tr("Transfer characteristic…"));
    QComboBox* comparison = new QComboBox;
    QComboBox* span = new QComboBox;
    QSlider* position = new QSlider(Qt::Horizontal);
    QLabel* summary = new QLabel;
    QLabel* status = new QLabel;
};
