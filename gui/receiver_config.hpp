#pragma once
#include "raw_frontend.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QStandardPaths>

#include <stdexcept>

struct ReceiverConfig {
    int rate;
    int offset;
    int ppm;
    static constexpr int default_rate = 256000;
    static constexpr int min_ppm = -100000;
    static constexpr int max_ppm = 100000;
    static int default_offset(int rate)
    {
        return dmr::RawFrontend::valid_offset(rate, 96000) ? 96000 : 80000;
    }
    bool valid() const
    {
        return dmr::RawFrontend::valid_rate(rate) &&
               dmr::RawFrontend::valid_offset(rate, offset) && ppm >= min_ppm &&
               ppm <= max_ppm;
    }
    static QString config_path()
    {
        const auto config_home = qEnvironmentVariable("XDG_CONFIG_HOME");
        if (QDir::isAbsolutePath(config_home)) {
            return QDir(config_home).filePath("dmr-analyzer/receiver.ini");
        }
        return QStandardPaths::writableLocation(
                   QStandardPaths::GenericConfigLocation) +
               "/dmr-analyzer/receiver.ini";
    }
    static ReceiverConfig load()
    {
        QString path = config_path();
        QSettings settings(path, QSettings::IniFormat);
        settings.beginGroup("sdr");
        auto read = [&](const QString& key, int fallback) {
            if (!settings.contains(key)) {
                settings.setValue(key, fallback);
            }
            bool ok = false;
            int value = settings.value(key).toInt(&ok);
            if (!ok) {
                throw std::runtime_error(
                    QCoreApplication::translate("ReceiverConfig",
                                                "%1 – invalid value for %2")
                        .arg(path, key)
                        .toStdString());
            }
            return value;
        };
        const int rate = read("sample_rate", default_rate);
        ReceiverConfig c{rate,
                         read("tuner_offset_hz", default_offset(rate)),
                         read("frequency_correction_ppm", 0)};
        settings.sync();
        if (settings.status() != QSettings::NoError || !c.valid()) {
            throw std::runtime_error(
                QCoreApplication::translate(
                    "ReceiverConfig", "Check the receiver configuration: %1")
                    .arg(path)
                    .toStdString());
        }
        return c;
    }
};
