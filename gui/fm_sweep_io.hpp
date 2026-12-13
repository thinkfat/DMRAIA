#pragma once

#include "fm_sweep.hpp"
#include "version.hpp"

#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <cmath>
#include <stdexcept>

namespace fm_sweep_io {
inline constexpr int schema_version = 1;

inline QString mode_name(dmr::FmSweepMode mode)
{
    return mode == dmr::FmSweepMode::frequency ? "frequency" : "level";
}

inline QString level_name(dmr::FmInputLevel level)
{
    switch (level) {
    case dmr::FmInputLevel::nominal: return "nominal";
    case dmr::FmInputLevel::measured: return "measured";
    case dmr::FmInputLevel::unrecorded: return "unrecorded";
    }
    throw std::invalid_argument("Invalid sweep input level");
}

inline QString quality_name(dmr::FmSweepQuality quality)
{
    switch (quality) {
    case dmr::FmSweepQuality::valid: return "valid";
    case dmr::FmSweepQuality::no_tone: return "no_tone";
    case dmr::FmSweepQuality::frequency_mismatch: return "frequency_mismatch";
    case dmr::FmSweepQuality::tone_out_of_band: return "tone_out_of_band";
    }
    throw std::invalid_argument("Invalid sweep quality");
}

template<class T>
QJsonValue number(std::optional<T> value)
{
    return value ? QJsonValue(double(*value)) : QJsonValue(QJsonValue::Null);
}

inline QJsonObject source_json(const dmr::FmSweepSource& source)
{
    return {
        {"source", QString::fromStdString(source.source)},
        {"format", QString::fromStdString(source.format)},
        {"protocol", QString::fromStdString(source.protocol)},
        {"input_rate", source.input_rate},
        {"first_iq_pair", qint64(source.first_iq_pair)},
        {"fm_sample_at_first_iq_pair", qint64(source.fm_sample_at_first_iq_pair)},
        {"rf_hz", number(source.rf_hz)},
        {"tuner_offset_hz", source.tuner_offset_hz},
        {"rf_gain_tenths_db", number(source.rf_gain_tenths)},
        {"if_gain_db", number(source.if_gain_db)},
        {"power_offset_db", number(source.power_offset_db)},
        {"fm_path", source.fm.path == dmr::FmPath::wide ? "wide" : "narrow"},
        {"gate_dbfs", source.fm.gate_dbfs},
        {"expected_peak_hz", source.fm.peak_hz},
        {"expected_modulation_hz", source.fm.modulation_hz},
        {"iq_bandwidth_hz", number(source.bandwidth.iq_bandwidth_hz)},
        {"rf_half_range_hz", number(source.bandwidth.rf_half_range_hz)},
        {"baseband_limit_hz", source.bandwidth.baseband_limit_hz},
        {"fft_size", source.fft.bins},
        {"fft_window", QString::fromLatin1(dmr::fft_window_name(source.fft.window))},
        {"fft_averages", source.fft.averages},
        {"fft_remove_dc", source.fft.remove_dc},
        {"fft_fundamental_hz", source.fft.fundamental_hz},
        {"fft_harmonics", source.fft.harmonics}
    };
}

inline QJsonObject point_json(const dmr::FmSweepPoint& point)
{
    return {
        {"mode", mode_name(point.input.mode)},
        {"voltage_status", level_name(point.input.level_type)},
        {"voltage_rms_v", number(point.input.voltage_rms)},
        {"requested_hz", point.input.requested_hz},
        {"settle_ms", point.input.settle_ms},
        {"utc", QString::fromStdString(point.utc)},
        {"first_sample_48k", qint64(point.first_sample)},
        {"end_sample_48k", qint64(point.end_sample)},
        {"segment", qint64(point.segment)},
        {"bin_hz", point.bin_hz},
        {"enbw_hz", point.enbw_hz},
        {"usable_hz", point.usable_hz},
        {"carrier_offset_hz", point.carrier_hz},
        {"ac_rms_hz", point.ac_rms_hz},
        {"peak_positive_hz", point.peak_positive_hz},
        {"peak_negative_hz", point.peak_negative_hz},
        {"highest_harmonic", point.highest_harmonic},
        {"averages", point.averages},
        {"rf_bandwidth_known", point.bandwidth_known},
        {"bandwidth_limited", point.bandwidth_limited},
        {"quality", quality_name(point.quality)},
        {"frequency_hz", number(point.frequency_hz)},
        {"fundamental_rms_hz", number(point.fundamental_rms_hz)},
        {"h2_dbc", number(point.h2_dbc)},
        {"h3_dbc", number(point.h3_dbc)},
        {"thd_percent", number(point.thd_percent)},
        {"source", source_json(point.source)}
    };
}

inline QJsonDocument to_json(const dmr::FmSweep& sweep)
{
    QJsonArray rows;
    for (const auto& point : sweep.points()) {
        rows.append(point_json(point));
    }
    return QJsonDocument(QJsonObject{
        {"schema_version", schema_version},
        {"software_version", QString::fromLatin1(dmr::software_version)},
        {"signal_stage", "prefilter_fm_hz"},
        {"sample_rate", dmr::FmMeasurement::rate},
        {"reference_row", number(sweep.explicit_reference())},
        {"points", rows}
    });
}

class Fields {
public:
    explicit Fields(const QJsonObject& object) : object(object) {}

    std::optional<double> optional(const char* key) const
    {
        const auto value = object.value(QLatin1String(key));
        if (value.isNull()) {
            return {};
        }
        if (!value.isDouble() || !std::isfinite(value.toDouble())) {
            throw std::runtime_error(key);
        }
        return value.toDouble();
    }

    double real(const char* key) const
    {
        const auto value = optional(key);
        if (!value) {
            throw std::runtime_error(key);
        }
        return *value;
    }

    int integer(const char* key, int low, int high) const
    {
        const auto value = real(key);
        if (value < low || value > high || value != std::trunc(value)) {
            throw std::runtime_error(key);
        }
        return int(value);
    }

    uint64_t index(const char* key) const
    {
        const auto value = object.value(QLatin1String(key)).toInteger(-1);
        if (value < 0) {
            throw std::runtime_error(key);
        }
        return uint64_t(value);
    }

    QString string(const char* key) const
    {
        const auto value = object.value(QLatin1String(key));
        if (!value.isString()) {
            throw std::runtime_error(key);
        }
        return value.toString();
    }

    bool flag(const char* key) const
    {
        const auto value = object.value(QLatin1String(key));
        if (!value.isBool()) {
            throw std::runtime_error(key);
        }
        return value.toBool();
    }

private:
    QJsonObject object;
};

inline dmr::FmSweepSource source_from_json(const QJsonObject& object)
{
    const Fields data(object);
    dmr::FmSweepSource source;
    source.source = data.string("source").toStdString();
    source.format = data.string("format").toStdString();
    source.protocol = data.string("protocol").toStdString();
    source.input_rate = data.integer("input_rate", 1, 10000000);
    source.first_iq_pair = data.index("first_iq_pair");
    source.fm_sample_at_first_iq_pair = data.index("fm_sample_at_first_iq_pair");
    const auto optional_int = [&](const char* key, int low, int high) -> std::optional<int> {
        return data.optional(key) ? std::optional<int>(data.integer(key, low, high)) : std::nullopt;
    };
    if (const auto value = data.optional("rf_hz")) {
        if (*value < 1 || *value > UINT32_MAX || *value != std::trunc(*value)) {
            throw std::runtime_error("rf_hz");
        }
        source.rf_hz = uint32_t(*value);
    }
    source.tuner_offset_hz = data.integer("tuner_offset_hz", -10000000, 10000000);
    source.rf_gain_tenths = optional_int("rf_gain_tenths_db", -10000, 10000);
    source.if_gain_db = optional_int("if_gain_db", -1000, 1000);
    source.power_offset_db = data.optional("power_offset_db");
    const auto path = data.string("fm_path");
    if (path != "wide" && path != "narrow") {
        throw std::runtime_error("fm_path");
    }
    source.fm.path = path == "wide" ? dmr::FmPath::wide : dmr::FmPath::narrow;
    source.fm.gate_dbfs = data.integer("gate_dbfs", -140, 0);
    source.fm.peak_hz = data.integer("expected_peak_hz", 0, 48000);
    source.fm.modulation_hz = data.integer("expected_modulation_hz", 0, 48000);
    source.bandwidth.iq_bandwidth_hz = optional_int("iq_bandwidth_hz", 1, 64000);
    source.bandwidth.rf_half_range_hz = optional_int("rf_half_range_hz", 1, 32000);
    source.bandwidth.baseband_limit_hz = data.integer("baseband_limit_hz", 1, 24000);
    source.fft.bins = data.integer("fft_size", 512, 16384);
    const auto window = dmr::parse_fft_window(data.string("fft_window").toStdString());
    if (!window || !dmr::SpectrumConfig::valid_bins(source.fft.bins)) {
        throw std::runtime_error("fft_window / fft_size");
    }
    source.fft.window = *window;
    source.fft.averages = data.integer("fft_averages", 1, dmr::FmSpectrumConfig::max_averages);
    source.fft.remove_dc = data.flag("fft_remove_dc");
    source.fft.fundamental_hz = data.real("fft_fundamental_hz");
    source.fft.harmonics = data.integer("fft_harmonics", 2, dmr::FmSpectrumConfig::max_harmonics);
    return source;
}

inline dmr::FmSweepPoint point_from_json(const QJsonObject& object)
{
    const Fields data(object);
    dmr::FmSweepPoint point;
    const auto mode = data.string("mode");
    if (mode != "frequency" && mode != "level") {
        throw std::runtime_error("mode");
    }
    point.input.mode = mode == "frequency" ? dmr::FmSweepMode::frequency : dmr::FmSweepMode::level;
    const auto level = data.string("voltage_status");
    if (level != "nominal" && level != "measured" && level != "unrecorded") {
        throw std::runtime_error("voltage_status");
    }
    if (level == "nominal") {
        point.input.level_type = dmr::FmInputLevel::nominal;
    } else if (level == "measured") {
        point.input.level_type = dmr::FmInputLevel::measured;
    }
    point.input.voltage_rms = data.optional("voltage_rms_v");
    point.input.requested_hz = data.real("requested_hz");
    point.input.settle_ms = data.integer("settle_ms", 0, 30000);
    if (!dmr::valid_fm_sweep_input(point.input)) {
        throw std::runtime_error("input");
    }
    const auto utc = data.string("utc");
    if (!QDateTime::fromString(utc, Qt::ISODateWithMs).isValid()) {
        throw std::runtime_error("utc");
    }
    point.utc = utc.toStdString();
    point.first_sample = data.index("first_sample_48k");
    point.end_sample = data.index("end_sample_48k");
    point.segment = data.index("segment");
    if (point.end_sample <= point.first_sample || !point.segment) {
        throw std::runtime_error("sample interval");
    }
    point.bin_hz = data.real("bin_hz");
    point.enbw_hz = data.real("enbw_hz");
    point.usable_hz = data.real("usable_hz");
    point.carrier_hz = data.real("carrier_offset_hz");
    point.ac_rms_hz = data.real("ac_rms_hz");
    point.peak_positive_hz = data.real("peak_positive_hz");
    point.peak_negative_hz = data.real("peak_negative_hz");
    point.highest_harmonic = data.integer("highest_harmonic", 0, dmr::FmSpectrumConfig::max_harmonics);
    point.averages = data.integer("averages", 1, dmr::FmSpectrumConfig::max_averages);
    point.bandwidth_known = data.flag("rf_bandwidth_known");
    point.bandwidth_limited = data.flag("bandwidth_limited");
    const auto quality = data.string("quality");
    bool found = false;
    for (auto value : {dmr::FmSweepQuality::valid, dmr::FmSweepQuality::no_tone,
                       dmr::FmSweepQuality::frequency_mismatch, dmr::FmSweepQuality::tone_out_of_band}) {
        if (quality == quality_name(value)) {
            point.quality = value;
            found = true;
            break;
        }
    }
    if (!found) {
        throw std::runtime_error("quality");
    }
    point.frequency_hz = data.optional("frequency_hz");
    point.fundamental_rms_hz = data.optional("fundamental_rms_hz");
    point.h2_dbc = data.optional("h2_dbc");
    point.h3_dbc = data.optional("h3_dbc");
    point.thd_percent = data.optional("thd_percent");
    point.source = source_from_json(object.value("source").toObject());
    if (point.quality == dmr::FmSweepQuality::valid &&
        (!point.frequency_hz || *point.frequency_hz <= 0 ||
         !point.fundamental_rms_hz || *point.fundamental_rms_hz <= 0)) {
        throw std::runtime_error("fundamental");
    }
    return point;
}

inline dmr::FmSweep from_json(const QByteArray& bytes)
{
    QJsonParseError error;
    const auto root = QJsonDocument::fromJson(bytes, &error).object();
    if (error.error != QJsonParseError::NoError) {
        throw std::runtime_error(error.errorString().toStdString());
    }
    if (root.value("schema_version").toInt() != schema_version ||
        root.value("signal_stage").toString() != "prefilter_fm_hz" ||
        root.value("sample_rate").toInt() != dmr::FmMeasurement::rate ||
        !root.value("points").isArray()) {
        throw std::runtime_error("sweep schema");
    }
    dmr::FmSweep sweep;
    for (const auto& point : root.value("points").toArray()) {
        sweep.add(point_from_json(point.toObject()));
    }
    const auto reference = root.value("reference_row");
    if (!reference.isNull()) {
        const auto row = reference.toInteger(-1);
        if (row < 0 || !sweep.set_reference(std::size_t(row))) {
            throw std::runtime_error("reference_row");
        }
    }
    return sweep;
}

inline QByteArray csv_field(const QJsonValue& value)
{
    if (value.isNull()) {
        return {};
    }
    if (value.isDouble()) {
        return QByteArray::number(value.toDouble(), 'g', 14);
    }
    if (value.isBool()) {
        return value.toBool() ? "true" : "false";
    }
    auto string = value.toString().toUtf8();
    if (string.contains(',') || string.contains('"') || string.contains('\n') ||
        string.contains('\r')) {
        string.replace("\"", "\"\"");
        string = '"' + string + '"';
    }
    return string;
}

inline QByteArray to_csv(const dmr::FmSweep& sweep)
{
    const QList<QByteArray> fields{
        "mode", "voltage_status", "voltage_rms_v", "requested_hz", "frequency_hz",
        "fundamental_rms_hz", "relative_db", "hz_per_v", "ac_rms_hz", "peak_positive_hz",
        "peak_negative_hz", "h2_dbc", "h3_dbc", "thd_percent", "highest_harmonic",
        "carrier_offset_hz", "usable_hz", "rf_bandwidth_known", "bandwidth_limited",
        "quality", "utc", "first_sample_48k", "end_sample_48k", "segment", "settle_ms",
        "source", "protocol", "fm_path", "rf_hz", "first_iq_pair", "fm_sample_at_first_iq_pair"
    };
    QByteArray csv = fields.join(',') + '\n';
    for (std::size_t i = 0; i < sweep.points().size(); ++i) {
        const auto& row = sweep.points()[i];
        auto values = point_json(row);
        const auto source = values.take("source").toObject();
        for (auto key : {"source", "protocol", "fm_path", "rf_hz", "first_iq_pair", "fm_sample_at_first_iq_pair"}) {
            values.insert(QLatin1String(key), source.value(QLatin1String(key)));
        }
        values["relative_db"] = number(sweep.relative_db(i));
        values["hz_per_v"] = number(row.measured_hz_per_volt());
        QList<QByteArray> line;
        for (const auto& field : fields) {
            line.append(csv_field(values.value(QLatin1String(field))));
        }
        csv += line.join(',') + '\n';
    }
    return csv;
}

inline void save(const QString& path, const QByteArray& bytes)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() ||
        !file.commit()) {
        throw std::runtime_error(file.errorString().toStdString());
    }
}

inline dmr::FmSweep load(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        throw std::runtime_error(file.errorString().toStdString());
    }
    auto bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        throw std::runtime_error(file.errorString().toStdString());
    }
    return from_json(bytes);
}
}
