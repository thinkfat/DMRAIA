#pragma once

#include "session.hpp"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <functional>

class FmScopePlot : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(FmScopePlot)

public:
    FmScopePlot()
    {
        setMinimumSize(300, 240);
        setObjectName("fmScopePlot");
    }

    void set(std::shared_ptr<const dmr::FmScopeView> view, double hz_div,
             double reference, bool ac, bool sinc)
    {
        if (scope != view) {
            sinc_bins.clear();
        }
        scope = std::move(view);
        sinc_display = sinc;
        if (scope && sinc_display && sinc_bins.empty()) {
            sinc_bins = dmr::reconstruct_fm_scope_sinc(*scope->trace);
        }
        scale = hz_div;
        center = ac || !scope ? 0 : reference;
        offset = ac && scope ? scope->metrics.dc_hz : 0;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor("#101723"));
        const QRectF grid(89, 15, width() - 137, height() - 54);
        const double left = grid.left();
        const double top = grid.top();
        const auto text_color = QColor("#c4cedc");
        constexpr int x_divisions = dmr::FmScope::divisions;
        constexpr int y_divisions = 8;
        for (int i = 0; i <= x_divisions; ++i) {
            const auto x = left + i * grid.width() / x_divisions;
            p.setPen(QColor("#344354"));
            p.drawLine(QPointF(x, top), QPointF(x, grid.bottom()));
        }
        for (int i = 0; i <= y_divisions; ++i) {
            const auto y = top + i * grid.height() / y_divisions;
            p.setPen(QColor(i == y_divisions / 2 ? "#728098" : "#344354"));
            p.drawLine(QPointF(left, y), QPointF(grid.right(), y));
            if (i % 2 == 0) {
                p.setPen(text_color);
                const auto hz = center + (y_divisions / 2 - i) * scale;
                p.drawText(QRectF(3, y - 10, left - 11, 20), Qt::AlignRight | Qt::AlignVCenter,
                           tr("%1 Hz").arg(locale().toString(hz, 'f', 0)));
            }
        }
        if (!scope) {
            return;
        }

        const auto& trace = *scope->trace;
        const auto samples = trace.hz.size();
        const auto time_zero = trace.trigger_sample.value_or(0);
        const auto x = [&](double sample) {
            return left + sample * grid.width() / (samples - 1);
        };
        const auto y = [&](float hz) {
            return grid.center().y() - (hz - offset - center) * grid.height() / (y_divisions * scale);
        };
        p.save();
        p.setClipRect(grid.adjusted(0, 0, 1, 1));
        if (trace.trigger_sample) {
            p.setPen(QPen(QColor("#ffb75a"), 1, Qt::DashLine));
            p.drawLine(QPointF(x(time_zero), top), QPointF(x(time_zero), grid.bottom()));
        }
        p.setPen(QColor("#63e2e8"));
        QPainterPath line;
        const auto& bins = sinc_display ? sinc_bins : scope->bins;
        const int subdivisions = sinc_display ? dmr::fm_scope_sinc_divisions : 1;
        const auto points = (samples - 1) * subdivisions + 1;
        for (std::size_t i = 0; i < bins.size(); ++i) {
            const auto first = i * points / bins.size();
            const auto last = (i + 1) * points / bins.size() - 1;
            const auto x_bin = x((first + last) / (2.0 * subdivisions));
            const auto& bin = bins[i];
            p.drawLine(QPointF(x_bin, y(bin.min_hz)), QPointF(x_bin, y(bin.max_hz)));
            const QPointF middle(x_bin, (y(bin.max_hz) + y(bin.min_hz)) / 2);
            if (i == 0) {
                line.moveTo(middle);
            } else {
                line.lineTo(middle);
            }
        }
        p.drawPath(line);
        p.restore();
        p.setPen(text_color);
        const double duration = double(samples - 1) / dmr::FmMeasurement::rate;
        for (int i : {0, x_divisions / 2, x_divisions}) {
            const double seconds = duration * i / x_divisions -
                                   time_zero / dmr::FmMeasurement::rate;
            const auto position = left + i * grid.width() / x_divisions;
            p.drawText(QRectF(position - 60, grid.bottom() + 5, 120, 25), Qt::AlignCenter,
                       tr("%1 s").arg(locale().toString(seconds, 'f', duration < 0.01 ? 6 : 3)));
        }
    }

private:
    std::shared_ptr<const dmr::FmScopeView> scope;
    std::vector<dmr::FmScopeBin> sinc_bins;
    bool sinc_display = false;
    double scale = 500;
    double center = 0;
    double offset = 0;
};

class FmScopePanel : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(FmScopePanel)

public:
    FmScopePanel(dmr::Session& owner, QSettings& preferences, std::function<void()> open_input)
        : session(owner), settings(preferences)
    {
        auto* layout = new QVBoxLayout(this);
        layout->addWidget(plot, 1);

        auto* controls = new QWidget;
        auto* control_layout = new QVBoxLayout(controls);
        auto* forms = new QHBoxLayout;
        auto* display = new QFormLayout;
        auto* acquisition = new QFormLayout;
        for (auto* form : {display, acquisition}) {
            form->setRowWrapPolicy(QFormLayout::WrapLongRows);
            form->setVerticalSpacing(3);
            forms->addLayout(form, 1);
        }
        for (int us : {50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000,
                       50000, 100000, 200000, 500000, 1000000}) {
            if (us < 1000) {
                timebase->addItem(tr("%1 µs/div").arg(us), us);
            } else if (us < 1000000) {
                timebase->addItem(tr("%1 ms/div").arg(us / 1000), us);
            } else {
                timebase->addItem(tr("1 s/div"), us);
            }
        }
        const int time_index = timebase->findData(
            settings.value("gui/fm_scope/time", 10000).toInt());
        timebase->setCurrentIndex(time_index < 0 ? timebase->findData(10000) : time_index);
        timebase->setObjectName("fmScopeTime");
        display->addRow(tr("Timebase"), timebase);
        connect(timebase, &QComboBox::currentIndexChanged, this, [this] {
            settings.setValue("gui/fm_scope/time", timebase->currentData());
            configure();
        });
        spin(display, scale, tr("Vertical scale (Hz/div)"), "scale", 10, 24000, 500, false);
        combo(display, offset_mode, tr("Offset reference"), "offsetMode",
              {tr("Auto"), tr("Manual")}, false);
        spin(display, offset, tr("Manual offset (Hz)"), "offset", -24000, 24000, 0, false);
        combo(display, coupling, tr("Coupling"), "coupling", {tr("DC"), tr("AC")}, false);
        combo(display, reconstruction, tr("Reconstruction"), "reconstruction",
              {tr("Linear"), tr("Sinc")}, false);
        auto* input = new QPushButton(tr("FM input…"));
        connect(input, &QPushButton::clicked, this, std::move(open_input));
        display->addRow(input);

        combo(acquisition, trigger, tr("Trigger"), "trigger",
              {tr("Free Run"), tr("Rising"), tr("Falling")}, true);
        combo(acquisition, mode, tr("Capture"), "mode",
              {tr("Continuous"), tr("Normal"), tr("Single")}, true);
        spin(acquisition, threshold, tr("Threshold (Hz)"), "threshold", -24000, 24000, 0, true);
        threshold->setToolTip(tr("Threshold is relative to the channel center in both coupling modes."));
        spin(acquisition, hysteresis, tr("Hysteresis (Hz)"), "hysteresis", 0, 24000, 50, true);
        spin(acquisition, pretrigger, tr("Pretrigger (%)"), "pretrigger", 0, 90, 25, true);
        spin(acquisition, holdoff, tr("Holdoff (ms)"), "holdoff", 0, 10000, 0, true);
        spin(acquisition, averages, tr("Trigger averages"), "averages", 1, 64, 1, true);
        auto* arm = new QPushButton(tr("Arm / Reset"));
        arm->setObjectName("fmScopeArm");
        connect(arm, &QPushButton::clicked, this, &FmScopePanel::configure);
        acquisition->addRow(arm);
        control_layout->addLayout(forms);

        auto* results = new QHBoxLayout;
        auto* trace_metrics = new QFormLayout;
        auto* square_metrics = new QFormLayout;
        for (auto* form : {trace_metrics, square_metrics}) {
            form->setRowWrapPolicy(QFormLayout::WrapLongRows);
            form->setVerticalSpacing(3);
            results->addLayout(form, 1);
        }
        add_metrics(trace_metrics, {tr("Reference (Hz)"), tr("Peak deviation + / − (Hz)"),
                                   tr("Peak-to-peak (Hz)"), tr("AC RMS (Hz)"),
                                   tr("DC mean (Hz)"), tr("Frequency (Hz)")}, trace_labels);
        add_metrics(square_metrics, {tr("High / low plateau (Hz)"), tr("Rise / fall (µs)"),
                                     tr("Overshoot / undershoot (%)"), tr("Settle high / low (µs)"),
                                     tr("High / low slope (Hz/s)"), tr("High / low droop (Hz)")},
                    square_labels);
        square_labels.front()->setObjectName("fmScopePlateau");
        trace_labels.back()->setObjectName("fmScopeFrequency");
        control_layout->addLayout(results);
        status->setObjectName("fmScopeStatus");
        status->setWordWrap(true);
        auto* scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setWidget(controls);
        layout->addWidget(scroll, 1);
        layout->addWidget(status);
        update_controls();
        refresh();
    }

    void set_active(bool enabled)
    {
        active = enabled;
        configure();
    }

    bool is_active() const
    {
        return active;
    }

    void update_reading(const dmr::DisplayFrame* frame)
    {
        if (!active) {
            return;
        }
        const bool current = frame && frame->fm_request == session.fm_request.load() &&
                             frame->scope_request == session.scope_request.load();
        const auto incoming = current ? frame->scope : nullptr;
        const auto fm = current && frame->fm ? &*frame->fm : nullptr;
        bool limited = false;
        if (fm && incoming) {
            const auto& m = incoming->metrics;
            limited = dmr::check_fm_bandwidth(frame->scope_input, fm->bandwidth,
                                              m.dc_hz, m.low_hz, m.high_hz).limited;
        }
        const bool unknown = fm && !fm->bandwidth.rf_half_range_hz;
        const bool signal = fm && fm->signal;
        if (scope != incoming || limited != band_limited || unknown != band_unknown ||
            signal != fm_signal) {
            scope = incoming;
            band_limited = limited;
            band_unknown = unknown;
            fm_signal = signal;
            refresh();
        }
    }

private:
    dmr::Session& session;
    QSettings& settings;
    FmScopePlot* plot = new FmScopePlot;
    QComboBox* timebase = new QComboBox;
    QComboBox* offset_mode = new QComboBox;
    QComboBox* coupling = new QComboBox;
    QComboBox* reconstruction = new QComboBox;
    QComboBox* trigger = new QComboBox;
    QComboBox* mode = new QComboBox;
    QSpinBox* scale = new QSpinBox;
    QSpinBox* offset = new QSpinBox;
    QSpinBox* threshold = new QSpinBox;
    QSpinBox* hysteresis = new QSpinBox;
    QSpinBox* pretrigger = new QSpinBox;
    QSpinBox* holdoff = new QSpinBox;
    QSpinBox* averages = new QSpinBox;
    std::array<QLabel*, 6> trace_labels{};
    std::array<QLabel*, 6> square_labels{};
    QLabel* status = new QLabel;
    std::shared_ptr<const dmr::FmScopeView> scope;
    bool active = false;
    bool band_limited = false;
    bool band_unknown = false;
    bool fm_signal = false;

    void spin(QFormLayout* form, QSpinBox* box, const QString& label,
              const QString& name, int min, int max, int fallback, bool capture)
    {
        const auto key = "gui/fm_scope/" + name;
        box->setObjectName("fmScope_" + name);
        box->setRange(min, max);
        box->setKeyboardTracking(false);
        box->setValue(settings.value(key, fallback).toInt());
        form->addRow(label, box);
        connect(box, &QSpinBox::valueChanged, this, [this, key, capture](int value) {
            settings.setValue(key, value);
            if (capture) {
                configure();
            } else {
                refresh();
            }
        });
    }

    void combo(QFormLayout* form, QComboBox* box, const QString& label,
               const QString& name, const QStringList& items, bool capture)
    {
        const auto key = "gui/fm_scope/" + name;
        box->setObjectName("fmScope_" + name);
        box->addItems(items);
        box->setCurrentIndex(std::clamp(settings.value(key, 0).toInt(), 0, box->count() - 1));
        form->addRow(label, box);
        connect(box, &QComboBox::currentIndexChanged, this, [this, key, capture](int value) {
            settings.setValue(key, value);
            if (capture) {
                configure();
            } else {
                update_controls();
                refresh();
            }
        });
    }

    void add_metrics(QFormLayout* form, const QStringList& names, std::array<QLabel*, 6>& rows)
    {
        for (std::size_t i = 0; i < rows.size(); ++i) {
            rows[i] = new QLabel;
            form->addRow(names[i], rows[i]);
        }
    }

    void update_controls()
    {
        offset->setEnabled(offset_mode->currentIndex() != 0);
        const bool edge = trigger->currentIndex() != 0;
        for (auto* box : {threshold, hysteresis, pretrigger, holdoff}) {
            box->setEnabled(edge);
        }
        averages->setEnabled(edge && mode->currentIndex() != int(dmr::FmCaptureMode::single));
    }

    void configure()
    {
        std::optional<dmr::FmScopeConfig> config;
        if (active) {
            config = dmr::FmScopeConfig{
                timebase->currentData().toInt(), dmr::FmTrigger(trigger->currentIndex()),
                dmr::FmCaptureMode(mode->currentIndex()), threshold->value(), hysteresis->value(),
                pretrigger->value(), holdoff->value(), averages->value()};
        }
        session.request_scope(config);
        scope.reset();
        band_limited = false;
        band_unknown = false;
        fm_signal = false;
        update_controls();
        refresh();
    }

    void refresh()
    {
        const auto reference = offset_mode->currentIndex() ? double(offset->value())
                                                          : (scope ? scope->metrics.dc_hz : 0);
        plot->set(scope, scale->value(), reference, coupling->currentIndex() != 0,
                  reconstruction->currentIndex() != 0);
        const auto missing = QStringLiteral("—");
        for (const auto& rows : {trace_labels, square_labels}) {
            for (auto* label : rows) {
                label->setText(missing);
            }
        }
        if (!scope) {
            status->setText(fm_signal && trigger->currentIndex()
                                ? tr("Waiting for trigger or complete trace.")
                                : tr("Waiting for a complete in-gate trace."));
            return;
        }
        QString message;
        if (mode->currentIndex() == int(dmr::FmCaptureMode::single)) {
            message = tr("Single trace held.");
        } else if (scope->trace->trigger_sample) {
            message = tr("Triggered · %1 trace(s) averaged").arg(scope->trace->averages);
        } else {
            message = tr("Free-running trace.");
        }
        if (!fm_signal && mode->currentIndex() != int(dmr::FmCaptureMode::single)) {
            message += ' ' + tr("Below FM gate or settling. Showing the last complete trace.");
        }
        if (band_limited) {
            status->setText(message + ' ' + tr("Requested or measured FM exceeds the usable bandwidth."));
            return;
        }
        if (band_unknown) {
            message += ' ' + tr("The source RF bandwidth is unknown.");
        }
        status->setText(message);
        const auto number = [this](double value) { return locale().toString(value, 'f', 2); };
        const auto format = [&](std::optional<double> value, double factor) {
            return value ? number(*value * factor) : missing;
        };
        const auto pair = [&](std::optional<double> a, std::optional<double> b, double factor = 1) {
            return tr("%1 / %2").arg(format(a, factor), format(b, factor));
        };
        const auto& m = scope->metrics;
        trace_labels[0]->setText(number(reference));
        trace_labels[1]->setText(pair(m.high_hz - reference, m.low_hz - reference));
        trace_labels[2]->setText(number(m.high_hz - m.low_hz));
        trace_labels[3]->setText(number(m.ac_rms_hz));
        trace_labels[4]->setText(number(m.dc_hz));
        trace_labels[5]->setText(format(m.frequency_hz, 1));
        square_labels[0]->setText(pair(m.high_plateau_hz, m.low_plateau_hz));
        square_labels[1]->setText(pair(m.rise_s, m.fall_s, 1000000));
        square_labels[2]->setText(pair(m.overshoot_percent, m.undershoot_percent));
        square_labels[3]->setText(pair(m.high_settle_s, m.low_settle_s, 1000000));
        square_labels[4]->setText(pair(m.high_slope_hz_s, m.low_slope_hz_s));
        square_labels[5]->setText(pair(m.high_droop_hz, m.low_droop_hz));
    }
};
