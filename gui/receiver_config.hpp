#pragma once
#include <QCoreApplication>
#include <QSettings>
#include <QStandardPaths>
#include <QDir>
#include <stdexcept>
#include <cmath>

struct ReceiverConfig {
    int rate,offset,ppm;
    static QString configPath() {
        return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
               +"/dmr-analyzer/receiver.ini";
    }
    static ReceiverConfig load() {
        QString path=configPath();
        QSettings settings(path,QSettings::IniFormat);
        settings.beginGroup("sdr");
        auto read=[&](const QString& key,int fallback) {
            if(!settings.contains(key)) settings.setValue(key,fallback);
            bool ok=false;
            int value=settings.value(key).toInt(&ok);
            if(!ok) throw std::runtime_error(QCoreApplication::translate("ReceiverConfig","%1 – invalid value for %2").arg(path,key).toStdString());
            return value;
        };
        ReceiverConfig c{read("sample_rate",256000),read("tuner_offset_hz",96000),read("frequency_correction_ppm",0)};
        settings.sync();
        if(settings.status()!=QSettings::NoError || (c.rate!=256000 && c.rate!=1024000) ||
           std::abs(double(c.offset))+24000>=c.rate/2)
            throw std::runtime_error(QCoreApplication::translate("ReceiverConfig","Check the receiver configuration: %1").arg(path).toStdString());
        return c;
    }
};
