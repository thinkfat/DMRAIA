#pragma once

#include "session.hpp"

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
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

#include <functional>
#include <utility>

class CohortDetails : public QDialog {
    Q_DECLARE_TR_FUNCTIONS(CohortDetails)

public:
    CohortDetails(dmr::Session& owner, QSettings& preferences,
                  std::function<void()> changed, QWidget* parent)
        : QDialog(parent), session(owner), settings(preferences),
          on_change(std::move(changed))
    {
        setWindowTitle(tr("Symbol transition matrix"));
        setObjectName("cohortDetails");

        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout;
        const QStringList levels{QStringLiteral("−3"), QStringLiteral("−1"),
                                 QStringLiteral("+1"), QStringLiteral("+3")};
        for (auto* control : {prior, current, next}) {
            control->addItem(tr("Any"));
            control->addItems(levels);
            connect(control, &QComboBox::currentIndexChanged, this, [this] {
                restart();
            });
        }
        prior->setObjectName("cohortPrevious");
        current->setObjectName("cohortCurrent");
        next->setObjectName("cohortNext");
        form->addRow(tr("Previous symbol"), prior);
        form->addRow(tr("Current symbol"), current);
        form->addRow(tr("Next symbol"), next);
        scope->setObjectName("cohortSlot");
        scope->addItems({tr("All timeslots"), QStringLiteral("TS1"),
                         QStringLiteral("TS2")});
        form->addRow(scope_label, scope);
        connect(scope, &QComboBox::currentIndexChanged, this, [this] { restart(); });

        metric->setObjectName("cohortMetric");
        metric->addItems({tr("Count"), tr("Mean (Hz)"), tr("Residual (Hz)"),
                          tr("Std. dev. (Hz)")});
        metric->setCurrentIndex(qBound(0, settings.value(
            QStringLiteral("gui/cohort_metric"), 0).toInt(), 3));
        form->addRow(tr("Matrix value"), metric);
        connect(metric, &QComboBox::currentIndexChanged, this, [this](int value) {
            settings.setValue(QStringLiteral("gui/cohort_metric"), value);
            refresh();
        });
        layout->addLayout(form);

        auto* axes = new QLabel(tr("Previous ↓   Current →"));
        layout->addWidget(axes);
        matrix->setObjectName("cohortMatrix");
        matrix->setHorizontalHeaderLabels(levels);
        matrix->setVerticalHeaderLabels(levels);
        matrix->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        matrix->verticalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        matrix->setEditTriggers(QAbstractItemView::NoEditTriggers);
        matrix->setSelectionMode(QAbstractItemView::NoSelection);
        matrix->setMinimumSize(320, 155);
        for (int row = 0; row < 4; ++row) {
            for (int column = 0; column < 4; ++column) {
                auto* cell = new QTableWidgetItem;
                cell->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                matrix->setItem(row, column, cell);
            }
        }
        layout->addWidget(matrix);
        auto* quality = new QLabel(tr("* Fewer than 30 observations"));
        layout->addWidget(quality);
        summary->setObjectName("cohortCounts");
        summary->setWordWrap(true);
        layout->addWidget(summary);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close |
                                            QDialogButtonBox::Reset);
        auto* reset = buttons->button(QDialogButtonBox::Reset);
        reset->setObjectName("cohortReset");
        auto* all = buttons->addButton(tr("Clear filters"),
                                        QDialogButtonBox::ActionRole);
        all->setObjectName("cohortAny");
        connect(all, &QPushButton::clicked, this, [this] {
            for (auto* control : {prior, current, next, scope}) {
                const QSignalBlocker blocker(control);
                control->setCurrentIndex(0);
            }
            restart();
        });
        connect(reset, &QPushButton::clicked, this, &CohortDetails::restart);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
        layout->addWidget(buttons);
        refresh();
    }

    void set_protocol(dmr::Protocol protocol)
    {
        const bool show_slots = protocol == dmr::Protocol::dmr;
        scope_label->setVisible(show_slots);
        scope->setVisible(show_slots);
        if (!show_slots && scope->currentIndex()) {
            const QSignalBlocker blocker(scope);
            scope->setCurrentIndex(0);
            restart();
        }
    }

    void update_reading(const dmr::DisplayFrame* frame, uint64_t request)
    {
        if (isVisible()) {
            reading = frame && frame->cohort_request == request ? frame->cohort
                                                               : std::nullopt;
            refresh();
        }
    }

    void restart()
    {
        if (isVisible()) {
            session.request_cohort(selection(), true);
            reading.reset();
            refresh();
            on_change();
        }
    }

protected:
    void showEvent(QShowEvent* event) override
    {
        QDialog::showEvent(event);
        restart();
    }

    void hideEvent(QHideEvent* event) override
    {
        session.request_cohort({}, false);
        QDialog::hideEvent(event);
        on_change();
    }

private:
    dmr::Session& session;
    QSettings& settings;
    std::function<void()> on_change;
    QComboBox* prior = new QComboBox;
    QComboBox* current = new QComboBox;
    QComboBox* next = new QComboBox;
    QComboBox* scope = new QComboBox;
    QComboBox* metric = new QComboBox;
    QLabel* scope_label = new QLabel(tr("Timeslot"));
    QTableWidget* matrix = new QTableWidget(4, 4);
    QLabel* summary = new QLabel;
    std::optional<dmr::CohortReading> reading;

    dmr::CohortSelection selection() const
    {
        return {prior->currentIndex(), current->currentIndex(),
                next->currentIndex(), scope->currentIndex()};
    }

    void refresh()
    {
        const auto fmt = locale();
        const auto presentation = metric->currentIndex();
        for (int row = 0; row < 4; ++row) {
            for (int column = 0; column < 4; ++column) {
                auto* item = matrix->item(row, column);
                QString text = QStringLiteral("—");
                std::size_t count = 0;
                if (reading) {
                    const auto& cell = reading->matrix[row][column];
                    count = cell.count;
                    if (!presentation) {
                        text = fmt.toString(qulonglong(count));
                    } else if (count) {
                        const auto value = presentation == 1
                            ? std::optional<double>(cell.mean)
                            : presentation == 2
                                ? std::optional<double>(
                                      cell.mean - reading->unconditional[column].mean)
                                : cell.deviation();
                        if (value) {
                            text = fmt.toString(*value, 'f', 2);
                        }
                    }
                    if (count < 30) {
                        text += QStringLiteral(" *");
                    }
                }
                item->setText(text);
                item->setData(Qt::UserRole, qulonglong(count));
                item->setToolTip(tr("Count %1").arg(fmt.toString(qulonglong(count))));
            }
        }
        if (!reading) {
            summary->setText(tr("Waiting for symbol observations."));
        } else if (selection().filtered()) {
            summary->setText(tr("Matches %1 · Histogram %2 · Eye traces %3")
                .arg(fmt.toString(qulonglong(reading->matches)),
                     fmt.toString(qulonglong(reading->histogram_samples)),
                     fmt.toString(qulonglong(reading->trace_count))));
        } else {
            summary->setText(tr("Eye and histogram show all decisions."));
        }
    }
};
