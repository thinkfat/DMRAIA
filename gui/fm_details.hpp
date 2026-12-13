#pragma once

#include "session.hpp"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHideEvent>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>

#include <functional>
#include <utility>

class FmDetails : public QDialog {
    Q_DECLARE_TR_FUNCTIONS(FmDetails)

public:
    FmDetails(dmr::Session& owner, QSettings& preferences,
              std::function<void()> changed, QWidget* parent)
        : QDialog(parent), session(owner), settings(preferences),
          on_change(std::move(changed))
    {
        setWindowTitle(tr("FM measurements"));
        setObjectName("fmDetails");
        auto* form = new QFormLayout(this);
        path->addItems({tr("Narrow"), tr("Wide")});
        path->setObjectName("fmPath");
        form->addRow(tr("FM input"), path);
        path->setCurrentIndex(settings.value("gui/fm_wide", false).toBool() ? 1 : 0);
        connect(path, &QComboBox::currentIndexChanged, this, [this](int value) {
            settings.setValue("gui/fm_wide", value != 0);
            restart();
        });
        bind(form, peak, tr("Expected peak deviation (Hz)"), "gui/fm_peak_hz",
             0, 48000, 2000, "fmPeak");
        bind(form, modulation, tr("Highest modulation frequency (Hz)"),
             "gui/fm_modulation_hz", 0, 48000, 1000, "fmModulation");
        bind(form, gate, tr("FM power gate (dBFS)"), "gui/fm_gate_dbfs",
             -140, 0, -75, "fmGate");

        form->addRow(tr("Measurement rate"), new QLabel(tr("48 kS/s")));
        form->addRow(tr("Nominal IQ bandwidth"), bandwidth);
        form->addRow(tr("RF planning half-range"), rf_range);
        form->addRow(tr("Frequency from channel center (Hz)"), mean);
        form->addRow(tr("RMS deviation (Hz)"), rms);
        form->addRow(tr("Dropped FM samples"), dropped);
        mean->setObjectName("fmMean");
        rms->setObjectName("fmRms");
        status->setObjectName("fmStatus");
        status->setWordWrap(true);
        form->addRow(status);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close |
                                            QDialogButtonBox::Reset);
        auto* reset = buttons->button(QDialogButtonBox::Reset);
        reset->setObjectName("fmReset");
        connect(reset, &QPushButton::clicked, this, &FmDetails::restart);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
        form->addRow(buttons);
        update_reading(nullptr, 0);
    }

    void set_scope_active(bool active)
    {
        if (scope_active == active) {
            return;
        }
        scope_active = active;
        if (!isVisible()) {
            if (active) {
                restart();
            } else {
                session.request_fm(std::nullopt);
            }
        }
    }

    void set_wide_available(bool available)
    {
        auto* model = static_cast<QStandardItemModel*>(path->model());
        if (model->item(1)->isEnabled() == available) {
            return;
        }
        model->item(1)->setEnabled(available);
        const auto choice = available && settings.value("gui/fm_wide", false).toBool();
        if (path->currentIndex() != choice) {
            const QSignalBlocker blocker(path);
            path->setCurrentIndex(choice);
            restart();
        }
    }

    void update_reading(const dmr::DisplayFrame* frame, uint64_t request)
    {
        const auto missing = QStringLiteral("—");
        bandwidth->setText(missing);
        rf_range->setText(missing);
        mean->setText(missing);
        rms->setText(missing);
        dropped->setText(missing);
        if (!frame || frame->fm_request != request || !frame->fm) {
            status->setText(tr("Waiting for FM samples."));
            return;
        }
        const auto& reading = *frame->fm;
        const auto fmt = locale();
        const auto hz = [&](int value) { return tr("%1 Hz").arg(fmt.toString(value)); };
        if (reading.bandwidth.iq_bandwidth_hz) {
            bandwidth->setText(hz(*reading.bandwidth.iq_bandwidth_hz));
        }
        if (reading.bandwidth.rf_half_range_hz) {
            rf_range->setText(hz(*reading.bandwidth.rf_half_range_hz));
        }
        dropped->setText(fmt.toString(qulonglong(reading.dropped_samples)));
        if (!reading.window) {
            status->setText(reading.signal ? tr("Collecting a measurement window.")
                                           : tr("Below FM gate or settling."));
            return;
        }
        const auto& result = *reading.window;
        if (result.bandwidth_limited) {
            status->setText(tr("Requested or measured FM exceeds the usable bandwidth."));
            return;
        }
        mean->setText(fmt.toString(*result.mean_hz, 'f', 2));
        rms->setText(fmt.toString(*result.rms_hz, 'f', 2));
        status->setText(reading.bandwidth.rf_half_range_hz
                            ? tr("Measuring FM.")
                            : tr("Measuring FM. The source RF bandwidth is unknown."));
    }

protected:
    void showEvent(QShowEvent* event) override
    {
        QDialog::showEvent(event);
        if (!scope_active) {
            restart();
        }
    }

    void hideEvent(QHideEvent* event) override
    {
        if (!scope_active) {
            session.request_fm(std::nullopt);
        }
        QDialog::hideEvent(event);
        on_change();
    }

private:
    dmr::Session& session;
    QSettings& settings;
    std::function<void()> on_change;
    bool scope_active = false;
    QComboBox* path = new QComboBox;
    QSpinBox* peak = new QSpinBox;
    QSpinBox* modulation = new QSpinBox;
    QSpinBox* gate = new QSpinBox;
    QLabel* bandwidth = new QLabel;
    QLabel* rf_range = new QLabel;
    QLabel* mean = new QLabel;
    QLabel* rms = new QLabel;
    QLabel* dropped = new QLabel;
    QLabel* status = new QLabel;

    void bind(QFormLayout* form, QSpinBox* box, const QString& label,
              const QString& key, int low, int high, int fallback, const char* name)
    {
        box->setRange(low, high);
        box->setValue(settings.value(key, fallback).toInt());
        box->setObjectName(name);
        form->addRow(label, box);
        connect(box, &QSpinBox::valueChanged, this, [this, key](int value) {
            settings.setValue(key, value);
            restart();
        });
    }

    void restart()
    {
        if (isVisible() || scope_active) {
            session.request_fm(dmr::FmSettings{
                path->currentIndex() ? dmr::FmPath::wide : dmr::FmPath::narrow,
                peak->value(), modulation->value(), gate->value()});
            on_change();
        }
    }
};
