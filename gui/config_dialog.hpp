#pragma once
#include "display_config.hpp"
#include "receiver_config.hpp"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

#include <cstddef>

class ConfigDialog : public QDialog {
    Q_DECLARE_TR_FUNCTIONS(ConfigDialog)
    QSettings& settings;
    QTabWidget* tabs = new QTabWidget;
    QSpinBox* rate = new QSpinBox;
    QSpinBox* offset = new QSpinBox;
    QSpinBox* ppm = new QSpinBox;
    std::array<QSpinBox*, display_config::integers.size()> display{};
    QComboBox* bins = new QComboBox;
    QComboBox* window = new QComboBox;
    QGroupBox* manual = new QGroupBox(tr("Use a manual correction"));
    QDoubleSpinBox* level = new QDoubleSpinBox;
    QDoubleSpinBox* rf = new QDoubleSpinBox;
    QSpinBox* iff = new QSpinBox;
    std::optional<double> original_offset;
    double displayed_offset = 0;
    QLabel* error = new QLabel;
    QDialogButtonBox* buttons =
        new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel |
                             QDialogButtonBox::RestoreDefaults);

    ReceiverConfig receiver() const
    {
        return {rate->value(), offset->value(), ppm->value()};
    }
    void validate()
    {
        const auto config = receiver();
        QString message;
        if (!dmr::RawFrontend::valid_rate(config.rate)) {
            message = tr(
                "Enter a sample rate from 225,001 to 300,000 or 900,001 to 3,200,000 S/s.");
        } else if (!dmr::RawFrontend::valid_offset(config.rate,
                                                   config.offset)) {
            message = tr(
                "The tuner offset magnitude plus 24 kHz must be below half the sample rate.");
        }
        buttons->button(QDialogButtonBox::Save)->setEnabled(message.isEmpty());
        error->setText(message);
        error->setVisible(!message.isEmpty());
    }
    void defaults()
    {
        switch (tabs->currentIndex()) {
        case 0:
            rate->setValue(ReceiverConfig::default_rate);
            offset->setValue(ReceiverConfig::default_offset(rate->value()));
            ppm->setValue(0);
            break;
        case 1:
            for (std::size_t i = 0; i < display.size(); ++i) {
                display[i]->setValue(display_config::integers[i]->initial);
            }
            bins->setCurrentIndex(
                bins->findData(dmr::SpectrumConfig::default_bins));
            window->setCurrentIndex(int(dmr::FftWindow::hann));
            break;
        case 2:
            manual->setChecked(false);
            level->setValue(0);
            rf->setValue(rf->minimum());
            iff->setValue(iff->minimum());
            break;
        }
    }
    void save()
    {
        const auto config = receiver();
        if (!config.valid()) {
            return;
        }
        settings.setValue("sdr/sample_rate", config.rate);
        settings.setValue("sdr/tuner_offset_hz", config.offset);
        settings.setValue("sdr/frequency_correction_ppm", config.ppm);
        for (std::size_t i = 0; i < display.size(); ++i) {
            settings.setValue(display_config::integers[i]->key,
                              display[i]->value());
        }
        settings.setValue(display_config::bins_key, bins->currentData());
        settings.setValue(display_config::window_key,
                          display_config::windows[window->currentIndex()]);
        if (manual->isChecked()) {
            settings.setValue(display_config::offset_key,
                              level->value() == displayed_offset
                                  ? original_offset.value_or(level->value())
                                  : level->value());
        } else {
            settings.remove(display_config::offset_key);
        }
        if (manual->isChecked() && rf->value() != rf->minimum()) {
            settings.setValue(display_config::rf_key, rf->value());
        } else {
            settings.remove(display_config::rf_key);
        }
        if (manual->isChecked() && iff->value() != iff->minimum()) {
            settings.setValue(display_config::if_key, iff->value());
        } else {
            settings.remove(display_config::if_key);
        }
        settings.sync();
        if (settings.status() == QSettings::NoError) {
            accept();
        } else {
            error->setText(tr("Could not save the configuration to %1.")
                               .arg(settings.fileName()));
            error->show();
        }
    }

public:
    ConfigDialog(QSettings& settings, QWidget* parent)
        : QDialog(parent),
          settings(settings)
    {
        setObjectName("configuration");
        setWindowTitle(tr("Edit configuration"));
        auto* layout = new QVBoxLayout(this);
        layout->addWidget(tabs);

        auto* receiver_page = new QWidget;
        auto* receiver_form = new QFormLayout(receiver_page);
        rate->setObjectName("sampleRate");
        rate->setRange(dmr::RawFrontend::min_rate, dmr::RawFrontend::max_rate);
        offset->setObjectName("tunerOffset");
        offset->setRange(-dmr::RawFrontend::max_rate / 2,
                         dmr::RawFrontend::max_rate / 2);
        ppm->setRange(ReceiverConfig::min_ppm, ReceiverConfig::max_ppm);
        rate->setValue(
            settings.value("sdr/sample_rate", ReceiverConfig::default_rate)
                .toInt());
        offset->setValue(
            settings
                .value("sdr/tuner_offset_hz",
                       ReceiverConfig::default_offset(rate->value()))
                .toInt());
        ppm->setValue(
            settings.value("sdr/frequency_correction_ppm", 0).toInt());
        receiver_form->addRow(tr("Sample rate (S/s)"), rate);
        receiver_form->addRow(tr("Tuner offset (Hz)"), offset);
        receiver_form->addRow(tr("Frequency correction (ppm)"), ppm);
        tabs->addTab(receiver_page, tr("Receiver"));

        auto* display_page = new QWidget;
        auto* display_form = new QFormLayout(display_page);
        const std::array labels{tr("Update interval (ms)"),
                                tr("Waterfall and spectrum floor (dBFS/Hz)"),
                                tr("Spectrum and waterfall bandwidth (Hz)"),
                                tr("Deviation half range (Hz)"),
                                tr("Histogram maximum count"),
                                tr("Eye traces")};
        for (std::size_t i = 0; i < display.size(); ++i) {
            const auto& spec = *display_config::integers[i];
            display[i] = new QSpinBox;
            display[i]->setRange(spec.minimum, spec.maximum);
            display[i]->setValue(spec.load(settings));
            display_form->addRow(labels[i], display[i]);
        }
        for (int size : display_config::bins) {
            bins->addItem(QString::number(size), size);
        }
        window->addItems({tr("Rectangular"),
                          tr("Hann"),
                          tr("Hamming"),
                          tr("Blackman"),
                          tr("Blackman–Harris")});
        const auto fft = display_config::spectrum(settings);
        bins->setCurrentIndex(bins->findData(fft.bins));
        window->setCurrentIndex(int(fft.window));
        display_form->addRow(tr("FFT bins"), bins);
        display_form->addRow(tr("FFT window"), window);
        tabs->addTab(display_page, tr("Display"));

        auto* calibration_page = new QWidget;
        auto* calibration_layout = new QVBoxLayout(calibration_page);
        manual->setCheckable(true);
        auto* calibration_form = new QFormLayout(manual);
        level->setDecimals(6);
        level->setRange(display_config::min_offset, display_config::max_offset);
        rf->setDecimals(1);
        rf->setRange((display_config::min_rf - 1) / 10.,
                     display_config::max_rf / 10.);
        rf->setSpecialValueText(tr("Any gain"));
        iff->setRange(display_config::min_if - 1, display_config::max_if);
        iff->setSpecialValueText(tr("Any gain"));
        const auto correction = display_config::calibration(settings);
        original_offset = correction.offset_db;
        manual->setChecked(bool(correction.offset_db));
        level->setValue(correction.offset_db.value_or(0.));
        displayed_offset = level->value();
        rf->setValue(correction.reference_gain.rf_tenths.value_or(
                         display_config::min_rf - 1) /
                     10.);
        iff->setValue(correction.reference_gain.if_db.value_or(
            display_config::min_if - 1));
        calibration_form->addRow(tr("Power offset (dB)"), level);
        calibration_form->addRow(tr("Reference RF gain (dB)"), rf);
        calibration_form->addRow(tr("Reference IF gain (dB)"), iff);
        calibration_layout->addWidget(manual);
        calibration_layout->addStretch();
        tabs->addTab(calibration_page, tr("Manual calibration"));

        auto* notice = new QLabel(tr(
            "Receiver changes apply on the next Start. Display and manual calibration changes apply after restarting the application."));
        notice->setWordWrap(true);
        error->setWordWrap(true);
        layout->addWidget(notice);
        layout->addWidget(error);
        layout->addWidget(buttons);
        connect(rate, &QSpinBox::valueChanged, this, &ConfigDialog::validate);
        connect(offset, &QSpinBox::valueChanged, this, &ConfigDialog::validate);
        connect(
            buttons, &QDialogButtonBox::accepted, this, &ConfigDialog::save);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(buttons->button(QDialogButtonBox::RestoreDefaults),
                &QPushButton::clicked,
                this,
                &ConfigDialog::defaults);
        validate();
    }
};
