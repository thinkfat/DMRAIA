#pragma once
#include "session.hpp"

#include <QAudioDevice>
#include <QAudioSink>
#include <QCoreApplication>
#include <QIODevice>
#include <QMediaDevices>

#include <cstddef>
#include <cstring>

class Playback {
    Q_DECLARE_TR_FUNCTIONS(Playback)
    std::unique_ptr<QAudioSink> sink;
    QIODevice* writer = nullptr;
    QAudioFormat format;
    QByteArray pending;
    int phase = 0;
    int input_channels = 1;
    bool downmix = false;
    int left = 0;
    int right = 1;
    static void
    encode(char* value, int16_t sample, QAudioFormat::SampleFormat type)
    {
        switch (type) {
        case QAudioFormat::UInt8:
            value[0] = char((int(sample) + 32768) / 256);
            break;
        case QAudioFormat::Int16:
            std::memcpy(value, &sample, 2);
            break;
        case QAudioFormat::Int32: {
            const int32_t v = int32_t(sample) * 65536;
            std::memcpy(value, &v, 4);
            break;
        }
        case QAudioFormat::Float: {
            const float v = sample / 32768.f;
            std::memcpy(value, &v, 4);
            break;
        }
        default:
            break;
        }
    }

public:
    QString status;
    void close()
    {
        writer = nullptr;
        if (sink) {
            sink->stop();
        }
        sink.reset();
        pending.clear();
        phase = 0;
    }
    void open(int mode, const QAudioDevice& device)
    {
        close();
        input_channels = dmr::Session::audio_channels(mode);
        downmix = mode == dmr::Session::both_downmix;
        if (device.isNull()) {
            status = tr("No audio output");
            return;
        }
        format = QAudioFormat{};
        format.setSampleRate(8000);
        format.setChannelConfig(QAudioFormat::ChannelConfigStereo);
        format.setSampleFormat(QAudioFormat::Int16);
        if (!device.isFormatSupported(format)) {
            format = device.preferredFormat();
            if (format.channelCount() != 2) {
                auto stereo = format;
                stereo.setChannelConfig(QAudioFormat::ChannelConfigStereo);
                if (device.isFormatSupported(stereo)) {
                    format = stereo;
                }
            }
        }
        if (!format.isValid() || format.bytesPerFrame() <= 0) {
            status = tr("Audio format unavailable");
            return;
        }
        if (format.sampleFormat() > QAudioFormat::Float) {
            status = tr("Unsupported audio format");
            return;
        }
        if (mode == DMR_VOICE_BOTH && format.channelCount() < 2) {
            status = tr("Stereo audio output unavailable");
            return;
        }
        left = format.channelOffset(QAudioFormat::FrontLeft);
        right = format.channelOffset(QAudioFormat::FrontRight);
        if (left < 0 || right < 0) {
            left = 0;
            right = 1;
        }
        sink = std::make_unique<QAudioSink>(device, format);
        sink->setBufferSize(format.bytesForDuration(120000));
        writer = sink->start();
        status = writer ? device.description() : tr("Audio output unavailable");
    }
    void pump(dmr::Session& source)
    {
        if (!writer || !sink) {
            return;
        }
        if (sink->state() == decltype(sink->state())::StoppedState) {
            close();
            status = tr("Audio output stopped");
            return;
        }
        // At most one short pending write. Unavailable devices never block the DSP worker.
        if (pending.isEmpty()) {
            auto free = sink->bytesFree() / format.bytesPerFrame();
            int room =
                int(std::min<qint64>(256, free * 8000 / format.sampleRate()));
            if (room <= 0) {
                return;
            }
            int16_t pcm[2 * 256];
            auto count = source.take_audio(pcm, room, input_channels);
            if (!count) {
                return;
            }
            const int sample_bytes = format.bytesPerSample();
            QByteArray frame(format.bytesPerFrame(), Qt::Uninitialized);
            for (std::size_t i = 0; i < count; ++i) {
                int16_t left_sample = pcm[i * input_channels];
                int16_t right_sample =
                    pcm[i * input_channels + input_channels - 1];
                if (downmix) {
                    left_sample = right_sample =
                        int16_t((int(left_sample) + right_sample) / 2);
                }
                for (int c = 0; c < format.channelCount(); ++c) {
                    int16_t sample = 0;
                    if (c == left) {
                        sample = left_sample;
                    }
                    if (c == right) {
                        sample = right_sample;
                    }
                    encode(frame.data() + c * sample_bytes,
                           sample,
                           format.sampleFormat());
                }
                phase += format.sampleRate();
                while (phase >= 8000) {
                    pending.append(frame);
                    phase -= 8000;
                }
            }
        }
        if (!pending.isEmpty()) {
            auto written = writer->write(
                pending.constData(),
                std::min<qint64>(pending.size(), sink->bytesFree()));
            if (written < 0) {
                close();
                status = tr("Audio write error");
            } else {
                pending.remove(0, written);
            }
        }
    }
};
