#pragma once

#include "session.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

class FmSpectrumPlot : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(FmSpectrumPlot)

public:
    FmSpectrumPlot()
    {
        setMinimumSize(300, 240);
        setObjectName("fmSpectrumPlot");
    }

    void set(std::shared_ptr<const dmr::FmSpectrumReading> next)
    {
        result = std::move(next);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor("#101723"));
        const QRectF grid(78, 20, width() - 112, height() - 62);
        constexpr auto nyquist = dmr::FmMeasurement::rate / 2.0;
        const auto x = [&](double hz) {
            return grid.left() + hz * grid.width() / nyquist;
        };
        const auto label_color = QColor("#c4cedc");
        for (int k = 0; k <= 6; ++k) {
            const auto hz = k * nyquist / 6;
            p.setPen(QColor("#344354"));
            p.drawLine(QPointF(x(hz), grid.top()), QPointF(x(hz), grid.bottom()));
            p.setPen(label_color);
            p.drawText(QRectF(x(hz) - 26, grid.bottom() + 6, 52, 23), Qt::AlignCenter,
                       tr("%1 kHz").arg(hz / 1000));
        }

        const auto level = [](double rms_squared) {
            return 10 * std::log10(std::max(rms_squared, 1e-20));
        };
        const auto top = result
            ? 20 * std::ceil(level(*std::max_element(result->bin_rms_squared_hz2.begin(),
                                                     result->bin_rms_squared_hz2.end())) / 20)
            : 60;
        const auto y = [&](double db) {
            return grid.top() + (top - db) * grid.height() / 120;
        };
        for (int k = 0; k <= 6; ++k) {
            const auto db = top - 20 * k;
            p.setPen(QColor("#344354"));
            p.drawLine(QPointF(grid.left(), y(db)), QPointF(grid.right(), y(db)));
            p.setPen(label_color);
            p.drawText(QRectF(0, y(db) - 10, grid.left() - 6, 20),
                       Qt::AlignRight | Qt::AlignVCenter,
                       tr("%1 dB").arg(locale().toString(db, 'f', 0)));
        }
        p.setPen(label_color);
        p.drawText(QPointF(grid.left(), 15), tr("dB re 1 Hz RMS"));
        if (!result) {
            return;
        }

        p.save();
        p.setClipRect(grid.adjusted(0, 0, 1, 1));
        p.fillRect(QRectF(x(result->usable_hz), grid.top(),
                          grid.right() - x(result->usable_hz), grid.height()),
                   QColor(152, 144, 130, 42));
        const auto& power = result->bin_rms_squared_hz2;
        const auto pixels = std::min(int(power.size()), int(grid.width()));
        QPainterPath trace;
        for (int i = 0; i < pixels; ++i) {
            const auto first = i * power.size() / pixels;
            const auto last = (i + 1) * power.size() / pixels;
            const auto peak = std::max_element(power.begin() + first, power.begin() + last);
            const auto point = QPointF(x((peak - power.begin()) * result->bin_hz),
                                       std::max(grid.top(), y(level(*peak))));
            if (i == 0) {
                trace.moveTo(point);
            } else {
                trace.lineTo(point);
            }
        }
        p.setPen(QColor("#63e2e8"));
        p.drawPath(trace);
        double previous_label = grid.left() - 40;
        for (int h = 1; h <= result->highest_harmonic; ++h) {
            const auto pos = x(h * *result->fundamental_hz);
            p.setPen(QPen(QColor("#ffb75a"), 1, Qt::DashLine));
            p.drawLine(QPointF(pos, grid.top()), QPointF(pos, grid.bottom()));
            if (pos - previous_label >= 27) {
                p.setPen(QColor("#ffb75a"));
                p.drawText(QPointF(pos + 3, grid.top() + 14), tr("H%1").arg(h));
                previous_label = pos;
            }
        }
        p.restore();
    }

private:
    std::shared_ptr<const dmr::FmSpectrumReading> result;
};

class FmSpectrumPanel : public QWidget {
    Q_DECLARE_TR_FUNCTIONS(FmSpectrumPanel)

public:
    FmSpectrumPanel(dmr::Session& owner, QSettings& preferences,
                    std::function<void()> open_input)
        : session(owner), settings(preferences)
    {
        auto* layout = new QVBoxLayout(this);
        layout->addWidget(plot, 2);
        auto* forms = new QHBoxLayout;
        auto* left = new QFormLayout;
        auto* right = new QFormLayout;
        for (auto* form : {left, right}) {
            form->setRowWrapPolicy(QFormLayout::WrapLongRows);
            forms->addLayout(form, 1);
        }
        layout->addLayout(forms);

        for (int n = 512; n <= 16384; n *= 2) {
            size->addItem(QString::number(n), n);
        }
        size->setObjectName("fmSpectrumSize");
        const auto selected = size->findData(settings.value(key("size"), 4096).toInt());
        size->setCurrentIndex(selected < 0 ? size->findData(4096) : selected);
        left->addRow(tr("FFT length"), size);
        window->addItems({tr("Rectangular"), tr("Hann"), tr("Hamming"),
                          tr("Blackman"), tr("Blackman–Harris")});
        window->setCurrentIndex(std::clamp(settings.value(key("window"), 1).toInt(), 0, 4));
        left->addRow(tr("Window"), window);
        average->setRange(1, dmr::FmSpectrumConfig::max_averages);
        average->setValue(settings.value(key("averages"), 1).toInt());
        left->addRow(tr("Power averages"), average);
        dc->setChecked(settings.value(key("removeDc"), true).toBool());
        left->addRow(tr("Remove DC"), dc);

        automatic->setChecked(settings.value(key("automatic"), true).toBool());
        right->addRow(tr("Auto fundamental"), automatic);
        frequency->setRange(1, 23999);
        frequency->setDecimals(2);
        frequency->setValue(settings.value(key("fundamental"), 1000).toDouble());
        frequency->setEnabled(!automatic->isChecked());
        right->addRow(tr("Manual fundamental (Hz)"), frequency);
        order->setRange(2, dmr::FmSpectrumConfig::max_harmonics);
        order->setValue(settings.value(key("harmonics"), 10).toInt());
        right->addRow(tr("Highest harmonic"), order);
        auto* input = new QPushButton(tr("FM input…"));
        connect(input, &QPushButton::clicked, this, std::move(open_input));
        right->addRow(input);

        summary->setObjectName("fmSpectrumSummary");
        summary->setWordWrap(true);
        layout->addWidget(summary);
        table->setObjectName("fmSpectrumHarmonics");
        table->setColumnCount(4);
        table->setHorizontalHeaderLabels({tr("Harmonic"), tr("Frequency (Hz)"),
                                          tr("Amplitude (Hz RMS)"), tr("Level (dBc)")});
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->verticalHeader()->hide();
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionMode(QAbstractItemView::NoSelection);
        layout->addWidget(table, 1);
        set_empty();
        const auto changed = [this] {
            settings.setValue(key("size"), size->currentData());
            settings.setValue(key("window"), window->currentIndex());
            settings.setValue(key("averages"), average->value());
            settings.setValue(key("removeDc"), dc->isChecked());
            settings.setValue(key("automatic"), automatic->isChecked());
            settings.setValue(key("fundamental"), frequency->value());
            settings.setValue(key("harmonics"), order->value());
            frequency->setEnabled(!automatic->isChecked());
            configure();
        };
        for (auto* box : {size, window}) {
            connect(box, &QComboBox::currentIndexChanged, this, changed);
        }
        for (auto* box : {dc, automatic}) {
            connect(box, &QCheckBox::toggled, this, changed);
        }
        for (auto* box : {average, order}) {
            box->setKeyboardTracking(false);
            connect(box, &QSpinBox::valueChanged, this, changed);
        }
        frequency->setKeyboardTracking(false);
        connect(frequency, &QDoubleSpinBox::valueChanged, this, changed);
    }

    void set_active(bool enabled)
    {
        if (active == enabled) {
            return;
        }
        active = enabled;
        configure();
    }

    void update_reading()
    {
        if (!active) {
            return;
        }
        auto next = session.fm_spectrum_snapshot();
        if (next == reading) {
            return;
        }
        reading = std::move(next);
        plot->set(reading);
        if (reading) {
            show_reading(*reading);
        } else {
            set_empty();
        }
    }

private:
    static QString key(const char* setting)
    {
        return QStringLiteral("gui/fm_spectrum/") + QString::fromLatin1(setting);
    }

    void configure()
    {
        std::optional<dmr::FmSpectrumConfig> config;
        if (active) {
            config = dmr::FmSpectrumConfig{
                size->currentData().toInt(), dmr::FftWindow(window->currentIndex()),
                average->value(), dc->isChecked(),
                automatic->isChecked() ? 0 : frequency->value(), order->value()};
        }
        session.request_fm_spectrum(config);
        reading.reset();
        plot->set(nullptr);
        set_empty();
    }

    void set_empty()
    {
        summary->setText(tr("Waiting for a complete in-gate FFT window."));
        table->setRowCount(0);
    }

    void show_reading(const dmr::FmSpectrumReading& value)
    {
        const auto number = [&](std::optional<double> v) {
            return v ? locale().toString(*v, 'f', 2) : QStringLiteral("—");
        };
        const auto band = value.bandwidth_known
            ? tr("Usable up to %1 Hz").arg(number(value.usable_hz))
            : tr("Estimated upper limit %1 Hz · source RF bandwidth unknown").arg(number(value.usable_hz));
        auto text = tr("%1 · ENBW %2 Hz · %3 frame(s) averaged")
                        .arg(band, number(value.enbw_hz)).arg(value.averages);
        if (value.fundamental_hz) {
            text += tr("\nFundamental %1 Hz · A1 %2 Hz RMS · THD %3 % · N = %4")
                        .arg(number(value.fundamental_hz), number(value.harmonics[0].rms_hz),
                             number(value.thd_percent)).arg(value.highest_harmonic);
        } else {
            text += tr("\nNo reliable fundamental in the measurable range.");
        }
        if (value.bandwidth_limited) {
            text += tr(" · Bandwidth limited");
        }
        summary->setText(text);
        table->setRowCount(order->value());
        for (int i = 0; i < order->value(); ++i) {
            const auto& harmonic = value.harmonics[i];
            const std::optional<double> hz = value.fundamental_hz
                ? std::optional<double>(*value.fundamental_hz * (i + 1)) : std::nullopt;
            const auto cells = QStringList{tr("H%1").arg(i + 1), number(hz),
                                           number(harmonic.rms_hz), number(harmonic.dbc)};
            for (int col = 0; col < cells.size(); ++col) {
                auto* item = table->item(i, col);
                if (!item) {
                    item = new QTableWidgetItem;
                    item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                    table->setItem(i, col, item);
                }
                if (item->text() != cells[col]) {
                    item->setText(cells[col]);
                }
            }
        }
    }

    dmr::Session& session;
    QSettings& settings;
    FmSpectrumPlot* plot = new FmSpectrumPlot;
    QComboBox* size = new QComboBox;
    QComboBox* window = new QComboBox;
    QSpinBox* average = new QSpinBox;
    QCheckBox* dc = new QCheckBox;
    QCheckBox* automatic = new QCheckBox;
    QDoubleSpinBox* frequency = new QDoubleSpinBox;
    QSpinBox* order = new QSpinBox;
    QLabel* summary = new QLabel;
    QTableWidget* table = new QTableWidget;
    std::shared_ptr<const dmr::FmSpectrumReading> reading;
    bool active = false;
};
