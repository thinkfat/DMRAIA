#pragma once
#include "slot_state.hpp"

#include <QCoreApplication>
#include <QRegularExpression>

inline QString reception_label(dmr::Reception state)
{
    // These are also the source strings returned by the Qt-independent core.
    [[maybe_unused]] static constexpr const char* labels[] = {
        QT_TRANSLATE_NOOP("SlotState", "No signal"),
        QT_TRANSLATE_NOOP("SlotState", "Voice"),
        QT_TRANSLATE_NOOP("SlotState", "Data"),
        QT_TRANSLATE_NOOP("SlotState", "Call setup"),
        QT_TRANSLATE_NOOP("SlotState", "Call ended"),
        QT_TRANSLATE_NOOP("SlotState", "Idle")};
    return QCoreApplication::translate("SlotState", dmr::label(state));
}

inline QString session_message(const std::string& message)
{
    // Mark fixed texts emitted by Session and the shared input adapters for lupdate.
    [[maybe_unused]] static constexpr const char* sources[] = {
        QT_TRANSLATE_NOOP("Session", "Ready"),
        QT_TRANSLATE_NOOP("Session", "Starting reception"),
        QT_TRANSLATE_NOOP("Session", "Stopped"),
        QT_TRANSLATE_NOOP("Session", "End of file"),
        QT_TRANSLATE_NOOP("Session", "Live"),
        QT_TRANSLATE_NOOP("Session", "Replay"),
        QT_TRANSLATE_NOOP("Session", "Invalid RTL-SDR profile"),
        QT_TRANSLATE_NOOP("Session", "Could not open IQ file"),
        QT_TRANSLATE_NOOP("Session", "Invalid IQ file"),
        QT_TRANSLATE_NOOP("Session", "--if-gain-db requires an E4000 tuner"),
        QT_TRANSLATE_NOOP("Session", "RTL-SDR index unavailable"),
        QT_TRANSLATE_NOOP(
            "Session",
            "The selected RTL-SDR receiver changed. Select it again."),
        QT_TRANSLATE_NOOP("Session", "Invalid tuner frequency"),
        QT_TRANSLATE_NOOP("Session", "Cannot enumerate tuner gains"),
        QT_TRANSLATE_NOOP("Session", "Tuner gain list changed"),
        QT_TRANSLATE_NOOP("Session", "USB reception ended unexpectedly"),
        QT_TRANSLATE_NOOP("Session", "Incomplete USB IQ pair"),
        QT_TRANSLATE_NOOP("Session", "RTL input queue overrun"),
        QT_TRANSLATE_NOOP(
            "Session", "Raw rate must be 225001–300000 or 900001–3200000 S/s"),
        QT_TRANSLATE_NOOP(
            "Session",
            "Channel and wide analysis band must fit inside raw Nyquist interval"),
        QT_TRANSLATE_NOOP("Session",
                          "Channel bandwidth must be 6000..16000 Hz")};
    const auto text = QString::fromStdString(message);
    static const QRegularExpression usb(R"(^(.+) \(USB status (-?[0-9]+)\)$)");
    static const QRegularExpression failed(
        R"(^(rtlsdr_\w+) failed \((-?[0-9]+)\)$)");
    if (auto match = usb.match(text); match.hasMatch()) {
        const auto reason = match.captured(1).toUtf8();
        return QCoreApplication::translate("Session", "%1 (USB status %2)")
            .arg(QCoreApplication::translate("Session", reason.constData()),
                 match.captured(2));
    }
    if (auto match = failed.match(text); match.hasMatch()) {
        return QCoreApplication::translate("Session", "%1 failed (%2)")
            .arg(match.captured(1), match.captured(2));
    }
    const auto missing = QStringLiteral("Missing librtlsdr function: ");
    if (text.startsWith(missing)) {
        return QCoreApplication::translate("Session",
                                           "Missing librtlsdr function: %1")
            .arg(text.mid(missing.size()));
    }
    return QCoreApplication::translate("Session", message.c_str());
}
