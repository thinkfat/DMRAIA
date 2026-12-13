#pragma once

#include "session.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QHideEvent>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QShowEvent>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

class LevelDetails : public QDialog {
    Q_DECLARE_TR_FUNCTIONS(LevelDetails)

public:
    LevelDetails(dmr::Session& owner, QSettings& preferences, QWidget* parent)
        : QDialog(parent), session(owner), settings(preferences)
    {
        setWindowTitle(tr("Symbol level statistics"));
        setObjectName("levelDetails");
        auto* layout = new QVBoxLayout(this);
        auto* options = new QFormLayout;
        const QString window_key = QStringLiteral("gui/level_window_symbols");
        const int saved = settings.value(window_key,
            dmr::LevelAnalysis::default_window).toInt();
        for (int size : dmr::LevelAnalysis::windows) {
            window->addItem(QString::number(size), size);
        }
        window->setCurrentIndex(std::max(0, window->findData(saved)));
        window->setObjectName("levelWindow");
        options->addRow(tr("Window (symbols)"), window);
        const QString minimum_key = QStringLiteral("gui/level_minimum_count");
        minimum->setRange(1, 4096);
        minimum->setValue(settings.value(minimum_key,
            dmr::LevelAnalysis::default_minimum_count).toInt());
        minimum->setObjectName("levelMinimum");
        options->addRow(tr("Minimum symbols per level"), minimum);
        layout->addLayout(options);

        setup(tones, {tr("Level"), tr("Count"), tr("Mean (Hz)"),
                      tr("Std. dev. (Hz)"), tr("Include in fit"),
                      tr("Residual (Hz)")});
        setup(gaps, {tr("Level pair"), tr("Spacing (Hz)"),
                     tr("Spacing error (%)"), tr("Separation Q")});
        tones->setObjectName("levelTones");
        const QString mask_key = QStringLiteral("gui/level_fit_mask");
        const int mask = settings.value(mask_key,
            dmr::LevelAnalysis::all_levels).toInt();
        for (std::size_t i = 0; i < included.size(); ++i) {
            cell(tones, int(i), 0, name(i));
            included[i] = new QCheckBox;
            included[i]->setAccessibleName(tr("Include %1").arg(name(i)));
            included[i]->setChecked(mask & (1u << i));
            tones->setCellWidget(int(i), 4, included[i]);
            connect(included[i], &QCheckBox::toggled, this, [this, mask_key] {
                settings.setValue(mask_key, fit_mask());
                refresh();
            });
        }
        for (int i = 0; i < gaps->rowCount(); ++i) {
            cell(gaps, i, 0, QStringLiteral("%1 / %2").arg(name(i), name(i + 1)));
        }
        layout->addWidget(tones);
        layout->addWidget(gaps);
        summary->setWordWrap(true);
        summary->setObjectName("levelFitSummary");
        layout->addWidget(summary);
        auto* all = buttons->addButton(tr("Select all levels"),
                                       QDialogButtonBox::ActionRole);
        all->setObjectName("levelSelectAll");
        auto* reset = buttons->addButton(QDialogButtonBox::Reset);
        reset->setObjectName("levelReset");
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
        connect(all, &QPushButton::clicked, this, [this] {
            for (auto* check : included) {
                check->setChecked(true);
            }
        });
        connect(reset, &QPushButton::clicked, this, &LevelDetails::restart);
        connect(window, &QComboBox::currentIndexChanged, this, [this, window_key] {
            settings.setValue(window_key, window->currentData());
            restart();
        });
        connect(minimum, &QSpinBox::valueChanged, this, [this, minimum_key](int n) {
            settings.setValue(minimum_key, n);
            refresh();
        });
        refresh();
    }

    void update_reading(const dmr::DisplayFrame* frame, dmr::Protocol selected)
    {
        if (!isVisible()) {
            return;
        }
        protocol = selected;
        reading = frame && frame->level_request == session.level_request.load()
                      ? frame->level_window
                      : std::nullopt;
        refresh();
    }

protected:
    void showEvent(QShowEvent* event) override
    {
        QDialog::showEvent(event);
        restart();
    }

    void hideEvent(QHideEvent* event) override
    {
        session.request_level_analysis(0);
        QDialog::hideEvent(event);
    }

private:
    dmr::Session& session;
    QSettings& settings;
    QComboBox* window = new QComboBox;
    QSpinBox* minimum = new QSpinBox;
    QTableWidget* tones = new QTableWidget(4, 6);
    QTableWidget* gaps = new QTableWidget(3, 4);
    QLabel* summary = new QLabel;
    QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    std::array<QCheckBox*, 4> included{};
    std::optional<dmr::LevelWindow> reading;
    dmr::Protocol protocol = dmr::Protocol::dmr;

    static QString name(std::size_t i)
    {
        return QString::fromUtf8(std::array{"−3", "−1", "+1", "+3"}[i]);
    }

    static void setup(QTableWidget* table, const QStringList& headers)
    {
        table->setHorizontalHeaderLabels(headers);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->verticalHeader()->hide();
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionMode(QAbstractItemView::NoSelection);
        table->setMinimumWidth(600);
    }

    static void cell(QTableWidget* table, int row, int column, const QString& text)
    {
        auto* item = table->item(row, column);
        if (!item) {
            item = new QTableWidgetItem;
            table->setItem(row, column, item);
        }
        item->setText(text);
    }

    unsigned fit_mask() const
    {
        unsigned mask = 0;
        for (std::size_t i = 0; i < included.size(); ++i) {
            if (included[i]->isChecked()) {
                mask |= 1u << i;
            }
        }
        return mask;
    }

    void restart()
    {
        reading.reset();
        if (isVisible()) {
            session.request_level_analysis(window->currentData().toUInt());
        }
        refresh();
    }

    void refresh()
    {
        const dmr::LevelWindow empty;
        const auto& current = reading ? *reading : empty;
        const auto fit = dmr::analyze_levels(
            current.levels, dmr::nominal_inner_hz(protocol), fit_mask());
        const auto number = [this](std::optional<double> value, int precision = 2) {
            return value ? locale().toString(*value, 'f', precision)
                         : QStringLiteral("—");
        };
        bool preliminary = !current.classified;
        for (int row = 0; row < tones->rowCount(); ++row) {
            const auto& level = current.levels[row];
            const bool low = !current.classified ||
                             level.count < unsigned(minimum->value());
            preliminary |= low;
            auto count = reading ? QString::number(level.count) : QStringLiteral("—");
            if (reading && low) {
                count += QStringLiteral(" *");
            }
            cell(tones, row, 1, count);
            cell(tones, row, 2, number(level.count
                ? std::optional<double>(level.mean) : std::nullopt));
            cell(tones, row, 3, number(level.deviation()));
            cell(tones, row, 5, number(fit.residual_hz[row]));
        }
        for (int row = 0; row < gaps->rowCount(); ++row) {
            cell(gaps, row, 1, number(fit.spacing_hz[row]));
            cell(gaps, row, 2, number(fit.spacing_percent[row]));
            cell(gaps, row, 3, number(fit.separation[row]));
        }
        if (!reading) {
            summary->setText(tr("Waiting for a complete window of accepted symbols."));
            return;
        }
        QString text;
        if (fit.gain) {
            text = tr("Affine fit  ·  Offset %1 Hz  ·  Gain %2 (%3 %, %4 dB)"
                      "  ·  Nonlinearity RMS %5 Hz")
                       .arg(number(fit.offset_hz), number(fit.gain, 5),
                            number(fit.gain_percent), number(fit.gain_db),
                            number(fit.nonlinearity_rms_hz));
            if (fit.fit_count == 2) {
                text += QStringLiteral("\n") +
                        tr("Two fitted levels leave no residual degrees of freedom.");
            }
        } else {
            text = tr("Select at least two measured levels for a valid fit.");
        }
        if (preliminary) {
            text += QStringLiteral("\n") +
                    tr("* Preliminary level statistics");
        }
        summary->setText(text);
    }
};
