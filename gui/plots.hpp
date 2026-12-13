#pragma once
#include "session.hpp"
#include "waterfall_3d.hpp"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QImage>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRegion>
#include <QStringList>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <cstddef>

class Plots : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(Plots)
    std::shared_ptr<const dmr::DisplayFrame> frame;
    QImage water;
    QImage eye;
    uint64_t cohort_request = 0;
    bool cohort_filtered = false;
    std::unique_ptr<Waterfall3D> waterfall_3d;
    bool waterfall_3d_enabled = false;
    QRect waterfall_area;
    const QColor border{"#0c1320"};
    const QColor bg{"#101823"};
    const QColor grid{"#344352"};
    const QColor ink{"#dce8f4"};
    const QColor trace{"#45d2da"};
    const QColor obw_marker{"#ffb454"};
    static constexpr int panel_margin = 5;
    static constexpr int x_tick_half_width = 23;
    static constexpr int x_axis_title_offset = 25;
    static constexpr int x_axis_title_height = 19;
    static constexpr int x_axis_title_bottom =
        x_axis_title_offset + x_axis_title_height;
    static const QList<QRgb>& waterfall_colors()
    {
        static const auto colors = [] {
            QList<QRgb> result;
            for (const auto& rgb : dmr::Spectrum::palette()) {
                result.append(qRgb(rgb[0], rgb[1], rgb[2]));
            }
            return result;
        }();
        return colors;
    }
    QRectF axes(QPainter& p,
                QRectF panel,
                const QString& title,
                const QString& unit,
                QStringList xs,
                QStringList ys,
                int footer = 0,
                int y_label_width = 38)
    {
        p.fillRect(panel, bg);
        p.setPen(ink);
        p.drawText(panel.adjusted(1, 4, -1, -1),
                   Qt::AlignHCenter | Qt::AlignTop,
                   title);
        auto r = panel.adjusted(
            y_label_width + 3, 31, -x_tick_half_width, -43 - footer);
        for (int i = 0; i < xs.size(); ++i) {
            double x = r.left() + r.width() * i / (xs.size() - 1);
            p.setPen(grid);
            p.drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
            p.setPen(ink);
            p.drawText(QRectF(x - x_tick_half_width,
                              r.bottom() + 7,
                              2 * x_tick_half_width,
                              18),
                       Qt::AlignCenter,
                       xs[i]);
        }
        for (int i = 0; i < ys.size(); ++i) {
            double y = r.top() + r.height() * i / (ys.size() - 1);
            p.setPen(grid);
            p.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
            p.setPen(ink);
            p.drawText(QRectF(panel.left(), y - 9, y_label_width, 18),
                       Qt::AlignRight | Qt::AlignVCenter,
                       ys[i]);
        }
        p.drawText(QRectF(r.left(),
                          r.bottom() + x_axis_title_offset,
                          r.width(),
                          x_axis_title_height),
                   Qt::AlignCenter,
                   unit);
        return r;
    }

public:
    explicit Plots(dmr::PlotScale scale)
        : scale(scale)
    {
        // Qt chooses the native surface when the main window first opens.
        // Headless Qt plugins cannot host a QOpenGLWidget.
        const auto platform = QGuiApplication::platformName();
        if (platform != QStringLiteral("offscreen") &&
            platform != QStringLiteral("minimal")) {
            waterfall_3d = std::make_unique<Waterfall3D>(this);
            waterfall_3d->hide();
        }
        setMouseTracking(true);
    }

private:
    const dmr::PlotScale scale;
    std::optional<QPointF> cursor_point;
    std::optional<double> hover_level(const QRectF& area) const
    {
        if (!cursor_point || !frame || frame->water_power.empty() ||
            area.isEmpty() || !area.contains(*cursor_point)) {
            return {};
        }
        // Map logical screen pixel centres through the same nearest-neighbour
        // transformation as the displayed image. Clip to populated history.
        double sum = 0;
        int count = 0;
        for (int y = -5; y < 5; ++y) {
            double v = (area.bottom() - (std::floor(cursor_point->y()) + y + .5)) /
                       area.height();
            if (v < 0 || v >= 1) {
                continue;
            }
            const auto& row =
                *frame->water_power[std::size_t(v * frame->water_power.size())];
            for (int x = -5; x < 5; ++x) {
                double u =
                    (std::floor(cursor_point->x()) + x + .5 - area.left()) /
                    area.width();
                if (u < 0 || u >= 1) {
                    continue;
                }
                sum += row[std::size_t(u * row.size())];
                ++count;
            }
        }
        if (!count) {
            return {};
        }
        return 10 * std::log10(std::max(1e-30, sum / count));
    }
    double spectrum_top(double half_bandwidth) const
    {
        if (!frame || !frame->has_spectrum) {
            return -50;
        }
        double peak = scale.noise_floor;
        const int bins = int(frame->spectrum.size());
        for (int i = 0; i < bins; ++i) {
            if (std::abs(dmr::Spectrum::frequency(i, bins)) <= half_bandwidth) {
                peak = std::max(peak, double(frame->spectrum[i]));
            }
        }
        return std::clamp(peak + 8., scale.noise_floor + 10., 0.);
    }

public:
    bool set_waterfall_3d(bool enabled)
    {
        if (!waterfall_3d) {
            return !enabled;
        }
        if (enabled) {
            waterfall_3d->setGeometry(waterfall_area);
            waterfall_3d->set_frame(frame);
            waterfall_3d->show();
            if (!waterfall_3d->ready()) {
                waterfall_3d->hide();
                waterfall_3d->set_frame({});
                return false;
            }
        } else {
            waterfall_3d->hide();
            waterfall_3d->set_frame({});
        }
        waterfall_3d_enabled = enabled;
        update();
        return true;
    }

    void set(std::shared_ptr<const dmr::DisplayFrame> next, uint64_t request = 0)
    {
        if (frame == next && cohort_request == request) {
            return;
        }
        cohort_request = request;
        cohort_filtered = (request & dmr::Session::cohort_enabled) &&
                          dmr::CohortSelection::decode(request).filtered();
        // Release views before their backing snapshot. All pixels remain immutable.
        eye = {};
        water = {};
        frame = std::move(next);
        if (frame) {
            const auto* pixels = cohort_filtered
                ? (frame->cohort_request == request ? &frame->cohort_eye_pixels : nullptr)
                : &frame->eye_pixels;
            if (pixels && !pixels->empty()) {
                eye = QImage(
                    reinterpret_cast<const uchar*>(pixels->data()),
                    480,
                    300,
                    480 * 4,
                    QImage::Format_RGB32);
            }
            if (frame->water_rows) {
                water = QImage(frame->water_levels.data(),
                               dmr::Spectrum::width,
                               int(frame->water_rows),
                               dmr::Spectrum::width,
                               QImage::Format_Indexed8);
                water.setColorTable(waterfall_colors());
            }
        }
        if (waterfall_3d_enabled) {
            waterfall_3d->set_frame(frame);
        }
        update();
    }

protected:
    void mouseMoveEvent(QMouseEvent* e) override
    {
        cursor_point = e->position();
        update();
    }
    void leaveEvent(QEvent*) override
    {
        cursor_point.reset();
        update();
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        double w = (width() - 6) / 2.;
        double h = (height() - 6) / 2.;
        QRegion plot_contents;
        auto panel = [&](double x, double y) {
            const QRectF outer(x, y, w, h);
            p.fillRect(outer, border);
            const auto inner = outer.adjusted(
                panel_margin, panel_margin, -panel_margin, -panel_margin);
            plot_contents += inner.toRect();
            return inner;
        };
        const auto spectrum_panel = panel(0, 0);
        const auto waterfall_panel = panel(w + 6, 0);
        const auto eye_panel = panel(0, h + 6);
        const auto histogram_panel = panel(w + 6, h + 6);
        p.setClipRegion(plot_contents);
        const double bandwidth = scale.spectrum.bandwidth_hz;
        const double half_bandwidth = bandwidth / 2;
        QStringList freq;
        for (int tick = -2; tick <= 2; ++tick) {
            freq << locale().toString(tick * bandwidth / 4000, 'g', 4);
        }
        // Keep the spectrum geometry and palette in digital units. Apply the
        // calibration only to the values presented on the absolute power scale.
        const auto calibration = frame ? frame->power_calibration_offset_db
                                       : scale.calibration.offset_for({});
        const double offset = calibration.value_or(0.);
        const QString power_unit = calibration ? "dBm" : "dBFS";
        const QString density_unit = power_unit + "/Hz";
        const auto format = [&](double value, int precision) {
            return std::isfinite(value)
                       ? locale().toString(value, 'f', precision)
                       : QStringLiteral("—");
        };
        const auto* readings = frame && frame->spectrum_readings
                                   ? &*frame->spectrum_readings
                                   : nullptr;
        const auto* bands = readings && readings->bands ? &*readings->bands
                                                        : nullptr;
        QString metrics =
            tr("Channel power (±%L1 kHz)  %2 %3")
                .arg(6.25)
                .arg(readings ? format(readings->channel_dbfs + offset, 1)
                              : QStringLiteral("—"),
                     power_unit);
        if (bands) {
            metrics +=
                tr("\nOBW99 (±10 kHz)  %1 kHz    ACP lower / upper  %2 / %3 dBc"
                   "\nOut-of-channel power (noise-corrected)  %4 dBc")
                    .arg(format(bands->obw() / 1000, 2),
                         format(bands->lower_acp, 1),
                         format(bands->upper_acp, 1),
                         format(bands->out_of_channel, 1));
            if (bands->floor_limited) {
                metrics += "    [" + tr("ACP near noise floor") + "]";
            }
        }
        const int metricFlags =
            Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap;
        const double top = spectrum_top(half_bandwidth);
        const int floor = scale.noise_floor;
        const int first_tick = floor / 10 * 10;
        const int tick_count = (-50 - first_tick) / 10 + 1;
        const int label_height = p.fontMetrics().height() + 2;
        const auto waterfall_label = [&](int db) {
            return calibration ? locale().toString(db + offset, 'g', 6)
                               : QString::number(db);
        };
        const int label_width =
            std::max(
                {p.fontMetrics().horizontalAdvance("−300"),
                 p.fontMetrics().horizontalAdvance(waterfall_label(first_tick)),
                 p.fontMetrics().horizontalAdvance(waterfall_label(-50))}) +
            6;
        const double tick_spacing =
            std::max(1.,
                     (waterfall_panel.width() - 41 - x_tick_half_width) * 10 /
                         (-50 - floor));
        const int label_rows =
            std::min(tick_count, int(std::ceil(label_width / tick_spacing)));
        const int metrics_width = std::max(1, int(spectrum_panel.width()) - 16);
        const int footer = std::max(
            18 + (label_rows + 1) * label_height,
            p.fontMetrics()
                    .boundingRect(
                        QRect(0, 0, metrics_width, 1000), metricFlags, metrics)
                    .height() +
                8);
        const auto spectrum_label = [&](double db) {
            const double level = db + offset;
            return std::abs(level) < 1000 ? locale().toString(level, 'f', 1)
                                          : locale().toString(level, 'g', 6);
        };
        const QStringList spectrum_labels = {
            spectrum_label(top),
            spectrum_label((top + floor) / 2),
            calibration ? spectrum_label(floor) : QString::number(floor)};
        int spectrum_label_width = 38;
        if (calibration) {
            for (const auto& label : spectrum_labels) {
                spectrum_label_width =
                    std::max(spectrum_label_width,
                             p.fontMetrics().horizontalAdvance(label));
            }
        }
        auto a = axes(p,
                      spectrum_panel,
                      tr("Channel spectrum · %1").arg(density_unit),
                      tr("Channel offset (kHz)"),
                      freq,
                      spectrum_labels,
                      footer,
                      spectrum_label_width);
        p.drawText(QRectF(spectrum_panel.left() + 8,
                          spectrum_panel.bottom() - footer,
                          metrics_width,
                          footer),
                   metricFlags,
                   metrics);
        const double history_seconds = (dmr::Spectrum::history - 1) *
                                       scale.spectrum.bins /
                                       double(dmr::Spectrum::rate);
        QStringList ages;
        if (!waterfall_3d_enabled) {
            for (double seconds : {history_seconds, history_seconds / 2, 0.}) {
                ages << locale().toString(std::round(seconds * 10) / 10) + " s";
            }
        }
        auto b = axes(p,
                      waterfall_panel,
                      waterfall_3d_enabled ? tr("3D Waterfall") : tr("Waterfall"),
                      tr("Channel offset (kHz)"),
                      freq,
                      ages,
                      footer);
        if (b.toRect() != waterfall_area) {
            waterfall_area = b.toRect();
            if (waterfall_3d_enabled) {
                QTimer::singleShot(0, this, [this] {
                    if (waterfall_3d_enabled) {
                        waterfall_3d->setGeometry(waterfall_area);
                    }
                });
            }
        }
        static const QImage legend = [] {
            QImage bar(256, 1, QImage::Format_Indexed8);
            bar.setColorTable(waterfall_colors());
            for (int i = 0; i < 256; ++i) {
                bar.setPixel(i, 0, i);
            }
            return bar;
        }();
        QRectF bar(
            b.left(), b.bottom() + x_axis_title_bottom + 2, b.width(), 10);
        p.drawImage(bar, legend);
        const auto level_x = [&](double db) {
            return bar.left() +
                   bar.width() *
                       std::clamp((db - floor) / (-50 - floor), 0., 1.);
        };
        p.setPen(ink);
        for (int i = 0; i < tick_count; ++i) {
            const int db = first_tick + 10 * i;
            const double x = level_x(db);
            p.drawLine(QPointF(x, bar.bottom()), QPointF(x, bar.bottom() + 4));
            const double y = bar.bottom() + 5 + (i % label_rows) * label_height;
            const double label_left =
                std::clamp(x - label_width / 2.,
                           waterfall_panel.left(),
                           std::max(waterfall_panel.left(),
                                    waterfall_panel.right() - label_width));
            p.drawText(QRectF(label_left, y, label_width, label_height),
                       Qt::AlignCenter,
                       waterfall_label(db));
        }
        const double populated_height =
            b.height() * water.height() / dmr::Spectrum::history;
        const QRectF populated(b.left(), b.bottom() - populated_height,
                               b.width(), populated_height);
        auto level = waterfall_3d_enabled ? std::nullopt : hover_level(populated);
        QString readout = density_unit;
        if (level) {
            double x = level_x(*level);
            p.setPen(QPen(Qt::black, 3));
            p.drawLine(QPointF(x, bar.top() - 1), QPointF(x, bar.bottom() + 1));
            p.setPen(QPen(Qt::white, 1));
            p.drawLine(QPointF(x, bar.top() - 1), QPointF(x, bar.bottom() + 1));
            readout = spectrum_label(*level) + " " + density_unit;
        }
        p.setPen(ink);
        p.drawText(QRectF(bar.left(),
                          bar.bottom() + 5 + label_rows * label_height,
                          bar.width(),
                          label_height),
                   Qt::AlignCenter,
                   readout);
        QStringList time_ticks;
        const auto times = cohort_filtered ? std::array{-.208, -.104, 0., .104, .208}
                                           : std::array{0., .104, .208, .313, .417};
        for (double ms : times) {
            time_ticks << locale().toString(ms);
        }
        auto c = axes(p,
                      eye_panel,
                      cohort_filtered ? tr("Cohort eye · Hz") : tr("4FSK eye diagram · Hz"),
                      cohort_filtered ? tr("Time from decision (ms)") : tr("Time (ms)"),
                      time_ticks,
                      {QString::number(scale.deviation_hz),
                       "0",
                       QString::number(-scale.deviation_hz)},
                      20);
        if (cursor_point && !c.isEmpty() && c.contains(*cursor_point)) {
            const double fraction = (cursor_point->y() - c.top()) / c.height();
            const int hz =
                int(std::lround((1 - 2 * fraction) * scale.deviation_hz));
            p.drawText(
                QRectF(
                    c.left(), c.bottom() + x_axis_title_bottom, c.width(), 19),
                Qt::AlignCenter,
                locale().toString(hz) + " Hz");
        }
        unsigned peak = scale.histogram_max;
        auto d = axes(p,
                      histogram_panel,
                      cohort_filtered ? tr("Cohort levels · Count")
                                      : tr("Decision levels · Count"),
                      tr("Frequency deviation (kHz)"),
                      {locale().toString(-scale.deviation_hz / 1000.),
                       "0",
                       locale().toString(scale.deviation_hz / 1000.)},
                      {QString::number(peak), "0"},
                      20);
        if (cursor_point && !d.isEmpty() && d.contains(*cursor_point)) {
            const double fraction = (cursor_point->x() - d.left()) / d.width();
            const int hz =
                int(std::lround((2 * fraction - 1) * scale.deviation_hz));
            p.drawText(
                QRectF(
                    d.left(), d.bottom() + x_axis_title_bottom, d.width(), 19),
                Qt::AlignCenter,
                locale().toString(hz) + " Hz");
        }
        const auto spectrum_x = [&](double hz) {
            return a.left() + a.width() * (hz + half_bandwidth) / bandwidth;
        };
        p.save();
        p.setClipRect(a, Qt::IntersectClip);
        const auto marker = [&](double hz) {
            if (std::abs(hz) <= half_bandwidth) {
                const double x = spectrum_x(hz);
                p.drawLine(QPointF(x, a.top()), QPointF(x, a.bottom()));
            }
        };
        p.setPen(QPen(QColor("#9aaec3"), 1));
        marker(-6250);
        marker(6250);
        if (bands) {
            p.setPen(QPen(obw_marker, 1, Qt::DashLine));
            marker(bands->obw_lower_hz);
            marker(bands->obw_upper_hz);
        }
        if (frame && frame->has_spectrum) {
            QPainterPath path;
            bool first = true;
            const int bins = int(frame->spectrum.size());
            for (int i = 0; i < bins; ++i) {
                double f = dmr::Spectrum::frequency(i, bins);
                if (std::abs(f) > half_bandwidth) {
                    continue;
                }
                QPointF pos(spectrum_x(f),
                            a.bottom() - a.height() *
                                             (frame->spectrum[i] - floor) /
                                             (top - floor));
                if (first) {
                    path.moveTo(pos);
                    first = false;
                } else {
                    path.lineTo(pos);
                }
            }
            p.setPen(trace);
            p.drawPath(path);
        }
        if (bands) {
            const double center = (bands->obw_lower_hz + bands->obw_upper_hz) / 2;
            if (std::abs(center) <= half_bandwidth) {
                const auto label = QStringLiteral("OBW99");
                const auto font = p.fontMetrics();
                const double width = font.horizontalAdvance(label);
                p.setPen(obw_marker);
                p.drawText(QRectF(spectrum_x(center) - width / 2,
                                  a.top() + 5, width, font.height()),
                           Qt::AlignHCenter | Qt::AlignTop, label);
            }
        }
        p.restore();
        if (!frame) {
            return;
        }
        p.fillRect(b, QColor(9, 16, 30));
        if (!waterfall_3d_enabled && !water.isNull()) {
            p.save();
            p.translate(populated.bottomLeft());
            p.scale(1, -1);
            p.drawImage(QRectF(QPointF(), populated.size()), water);
            p.restore();
        }
        if (!eye.isNull()) {
            p.drawImage(c, eye);
        }
        if (cohort_filtered) {
            p.setPen(QPen(obw_marker, 1, Qt::DashLine));
            p.drawLine(QPointF(c.center().x(), c.top()),
                       QPointF(c.center().x(), c.bottom()));
        } else if (!eye.isNull()) {
            p.setPen(QPen(grid, 1, Qt::DashLine));
            for (double pos : {.25, .75}) {
                p.drawLine(QPointF(c.x() + pos * c.width(), c.top()),
                           QPointF(c.x() + pos * c.width(), c.bottom()));
            }
        }
        const auto* levels = &frame->histogram;
        if (cohort_filtered) {
            levels = frame->cohort_request == cohort_request && frame->cohort
                ? &frame->cohort->histogram : nullptr;
        }
        for (int i = 0; levels && i < 160; ++i) {
            double height =
                d.height() * std::min(peak, (*levels)[i]) / peak;
            p.fillRect(QRectF(d.left() + i * d.width() / 160,
                              d.bottom() - height,
                              d.width() / 160 + .25,
                              height),
                       trace);
        }
        const auto& tones = frame->modulation.tones;
        if (!tones) {
            return;
        }
        const double half_range = scale.deviation_hz;
        for (std::size_t i = 0; i < tones->hz.size(); ++i) {
            const double hz = tones->hz[i] - frame->plot_center_hz;
            if (std::abs(hz) > half_range) {
                continue;
            }
            const double fraction = (hz + half_range) / (2 * half_range);
            const bool inner = i == 1 || i == 2;
            p.setPen(QPen(QColor(inner ? "#ffe083" : "#ff9bb7"),
                          1,
                          inner ? Qt::DashLine : Qt::SolidLine));
            const double x = d.left() + fraction * d.width();
            p.drawLine(QPointF(x, d.top()), QPointF(x, d.bottom()));
            if (!eye.isNull()) {
                const double y = c.bottom() - fraction * c.height();
                p.drawLine(QPointF(c.left(), y), QPointF(c.right(), y));
            }
        }
    }
};
