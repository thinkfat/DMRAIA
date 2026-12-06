#pragma once
#include "rtl_input.hpp"
#include "messages.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>

inline QStringList receiverIdentity(const dmr::RtlDevice& device) {
    if(device.usb.serial.empty()) return {};
    return {QString::fromStdString(device.usb.manufacturer),QString::fromStdString(device.usb.product),
            QString::fromStdString(device.usb.serial)};
}

class ReceiverDialog : public QDialog {
    Q_DECLARE_TR_FUNCTIONS(ReceiverDialog)
    QListWidget* list=new QListWidget;
    QLabel* status=new QLabel;
    QDialogButtonBox* buttons=new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel);
    std::vector<dmr::RtlDevice> receivers;
    QStringList preferred;

    void showReceivers(std::vector<dmr::RtlDevice> devices,const QString& error={}) {
        receivers=std::move(devices);
        list->clear();
        int preferred_row=-1;
        int matches=0;
        for(const auto& receiver:receivers){
            const auto serial=QString::fromStdString(receiver.usb.serial);
            QStringList description{tr("Device %1").arg(receiver.index)};
            for(const auto* field:{&receiver.name,&receiver.usb.manufacturer,&receiver.usb.product}){
                const auto text=QString::fromStdString(*field);
                if(!text.isEmpty() && !description.contains(text)) description<<text;
            }
            if(!serial.isEmpty()) description<<tr("Serial: %1").arg(serial);
            if(!preferred.isEmpty() && receiverIdentity(receiver)==preferred){
                preferred_row=list->count();
                ++matches;
            }
            list->addItem(description.join(QStringLiteral(" · ")));
        }
        status->setText(!error.isEmpty() ? error :
                        receivers.empty() ? tr("No RTL-SDR receivers found.") : QString{});
        status->setVisible(!status->text().isEmpty());
        if(matches==1) list->setCurrentRow(preferred_row);
        else if(receivers.size()==1) list->setCurrentRow(0);
        buttons->button(QDialogButtonBox::Apply)->setEnabled(list->currentRow()>=0);
    }

    void refresh() {
        try {showReceivers(dmr::RtlInput::devices());}
        catch(const std::exception& e){showReceivers({},sessionMessage(e.what()));}
    }
public:
    std::optional<dmr::RtlDevice> selected;
    bool hasUniqueIdentity() const {
        if(!selected) return false;
        const auto identity=receiverIdentity(*selected);
        return !identity.isEmpty() && std::count_if(receivers.begin(),receivers.end(),[&](const auto& device){
            return receiverIdentity(device)==identity;
        })==1;
    }
    explicit ReceiverDialog(QStringList identity,QWidget* parent):QDialog(parent),preferred(std::move(identity)) {
        setObjectName("receiverSelection");
        setWindowTitle(tr("Select RTL-SDR receiver"));
        resize(620,220);
        auto* layout=new QVBoxLayout(this);
        list->setObjectName("rtlReceivers");
        layout->addWidget(list);
        status->setTextFormat(Qt::PlainText);
        status->setWordWrap(true);
        layout->addWidget(status);
        auto* reload=buttons->addButton(tr("Refresh"),QDialogButtonBox::ActionRole);
        layout->addWidget(buttons);
        connect(reload,&QPushButton::clicked,this,&ReceiverDialog::refresh);
        connect(list,&QListWidget::currentRowChanged,this,[this](int row){
            buttons->button(QDialogButtonBox::Apply)->setEnabled(row>=0);
        });
        auto apply=[this]{
            const int row=list->currentRow();
            if(row<0) return;
            selected=receivers[row];
            accept();
        };
        connect(buttons->button(QDialogButtonBox::Apply),&QPushButton::clicked,this,apply);
        connect(list,&QListWidget::itemDoubleClicked,this,apply);
        connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
        refresh();
    }
};
