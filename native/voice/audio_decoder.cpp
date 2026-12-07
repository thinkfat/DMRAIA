#include "audio_decoder.hpp"

#include <algorithm>
#include <cstdlib>
#include <dlfcn.h>
#include <filesystem>

namespace fs = std::filesystem;
namespace {
fs::path decoder_directory()
{
    if (const char* override_dir = std::getenv("DMR_AUDIO_DECODER_DIR")) {
        return override_dir;
    }
    if (const char* data = std::getenv("XDG_DATA_HOME");
        data && fs::path(data).is_absolute()) {
        return fs::path(data) / "dmr-analyzer/decoders";
    }
    if (const char* home = std::getenv("HOME");
        home && fs::path(home).is_absolute()) {
        return fs::path(home) / ".local/share/dmr-analyzer/decoders";
    }
    return {};
}
}

namespace dmr {
AudioDecoder::~AudioDecoder()
{
    if (!api) {
        return;
    }
    for (auto* stream : streams) {
        api->destroy(stream);
    }
    dlclose(library);
}
void AudioDecoder::load(const dmr_audio_decoder_format& format)
{
    const auto directory = decoder_directory();
    if (!directory.is_absolute()) {
        return;
    }
    std::error_code error;
    std::vector<fs::path> candidates;
    const fs::directory_iterator end;
    for (fs::directory_iterator entry(directory, error); !error && entry != end;
         entry.increment(error)) {
        const auto& path = entry->path();
        if (path.extension() == ".so" &&
            path.filename().string().rfind("dmr-audio-", 0) == 0) {
            candidates.push_back(path);
        }
    }
    std::sort(candidates.begin(), candidates.end());
    for (const auto& path : candidates) {
        void* handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!handle) {
            continue;
        }
        const auto entry =
            reinterpret_cast<decltype(&dmr_audio_decoder_get_v1)>(
                dlsym(handle, DMR_AUDIO_DECODER_ENTRY_V1));
        const auto* candidate = entry ? entry() : nullptr;
        if (candidate && candidate->abi_version == DMR_AUDIO_DECODER_ABI_V1 &&
            candidate->create && candidate->destroy && candidate->reset &&
            candidate->decode) {
            for (auto& stream : streams) {
                stream = candidate->create(&format);
            }
            if (std::all_of(streams.begin(), streams.end(), [](void* stream) {
                    return stream != nullptr;
                })) {
                library = handle;
                api = candidate;
                decode_with_stats =
                    reinterpret_cast<decltype(decode_with_stats)>(
                        dlsym(handle, DMR_AUDIO_DECODER_STATS_ENTRY_V1));
                return;
            }
            for (auto* stream : streams) {
                if (stream) {
                    candidate->destroy(stream);
                }
            }
        }
        dlclose(handle);
    }
}
}
