#include "rtl_input.hpp"
#include "thread_name.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstring>
#include <dlfcn.h>
#include <iostream>
#include <map>
#include <mutex>
#include <numeric>
#include <stdexcept>
#include <thread>
#include <vector>

namespace dmr {
namespace {
struct rtlsdr_dev;
using Dev = rtlsdr_dev*;
using Callback = void (*)(unsigned char*, uint32_t, void*);
struct Library {
    void* handle = nullptr;
    Library()
    {
#if defined(__APPLE__)
        constexpr const char* names[] = {
            "@executable_path/../Frameworks/librtlsdr.dylib",
            "librtlsdr.0.dylib",
            "librtlsdr.dylib",
            "/opt/homebrew/lib/librtlsdr.dylib",
        };
#else
        constexpr const char* names[] = {"librtlsdr.so.0", "librtlsdr.so.2"};
#endif
        for (auto name : names) {
            handle = dlopen(name, RTLD_NOW | RTLD_LOCAL);
            if (handle) {
                return;
            }
        }
        throw std::runtime_error(dlerror());
    }
    ~Library()
    {
        dlclose(handle);
    }
    template <class T> T load(const char* name)
    {
        auto ptr = dlsym(handle, name);
        if (!ptr) {
            throw std::runtime_error(
                std::string("Missing librtlsdr function: ") + name);
        }
        return reinterpret_cast<T>(ptr);
    }
};
struct Api {
    Library lib;
    decltype(auto) count()
    {
        return lib.load<uint32_t (*)()>("rtlsdr_get_device_count")();
    }
    const char* name(unsigned i)
    {
        return lib.load<const char* (*)(uint32_t)>("rtlsdr_get_device_name")(i);
    }
};
template <class T>
RtlUsbIdentity usb_identity(const Library& lib, const char* symbol, T device)
{
    using UsbStrings = int (*)(T, char*, char*, char*);
    const auto strings =
        reinterpret_cast<UsbStrings>(dlsym(lib.handle, symbol));
    std::array<char, 256> manufacturer{};
    std::array<char, 256> product{};
    std::array<char, 256> serial{};
    if (!strings ||
        strings(device, manufacturer.data(), product.data(), serial.data())) {
        return {};
    }
    return {manufacturer.data(), product.data(), serial.data()};
}
void checked(int status, const char* action)
{
    if (status) {
        throw std::runtime_error(std::string(action) + " failed (" +
                                 std::to_string(status) + ")");
    }
}
using IfStages = std::array<int, 6>;
constexpr IfStages if_low = {-3, 0, 0, 0, 3, 3};
constexpr IfStages if_high = {6, 9, 9, 2, 15, 15};
constexpr IfStages if_step = {9, 3, 3, 1, 3, 3};
IfStages legacy_if_stages(int requested)
{
    auto stages = if_low;
    int total = std::accumulate(stages.begin(), stages.end(), 0);
    for (int i = 5; i >= 0; --i) {
        int target = requested - total + if_low[i];
        for (int gain = if_low[i]; gain <= if_high[i]; gain += if_step[i]) {
            if (std::abs(target - gain) < std::abs(target - stages[i])) {
                stages[i] = gain;
            }
        }
        total += stages[i] - if_low[i];
    }
    return stages;
}
const std::map<int, IfStages>& exact_if_stages()
{
    static const auto totals = [] {
        // Keep one deterministic set of stage gains for each attainable sum.
        std::map<int, IfStages> combinations{{0, IfStages{}}};
        for (int i = 5; i >= 0; --i) {
            std::map<int, IfStages> next;
            for (const auto& [sum, stages] : combinations) {
                auto candidate = stages;
                for (int gain = if_low[i]; gain <= if_high[i];
                     gain += if_step[i]) {
                    candidate[i] = gain;
                    next.try_emplace(sum + gain, candidate);
                }
            }
            combinations = std::move(next);
        }
        return combinations;
    }();
    return totals;
}
}
void RtlInput::list()
{
    Api api;
    auto count = api.count();
    if (!count) {
        std::cout << "No RTL-SDR devices found\n";
    }
    for (unsigned i = 0; i < count; ++i) {
        std::cout << i << "  " << api.name(i) << "\n";
    }
}
std::vector<RtlDevice> RtlInput::devices()
{
    Api api;
    std::vector<RtlDevice> result;
    const auto count = api.count();
    for (unsigned index = 0; index < count; ++index) {
        const char* name = api.name(index);
        result.push_back({index,
                          name ? name : "",
                          usb_identity(api.lib,
                                       "rtlsdr_get_device_usb_strings",
                                       uint32_t(index))});
    }
    return result;
}
struct RtlInput::Impl {
    Api api;
    using Close = int (*)(Dev);
    std::unique_ptr<rtlsdr_dev, Close> dev{nullptr,
                                           api.lib.load<Close>("rtlsdr_close")};
    using Async = int (*)(Dev, Callback, void*, uint32_t, uint32_t);
    Async async = api.lib.load<Async>("rtlsdr_read_async");
    int (*cancel)(Dev) = api.lib.load<int (*)(Dev)>("rtlsdr_cancel_async");
    static constexpr std::size_t transfer = 16384;
    static constexpr std::size_t capacity = 64 * transfer;
    std::vector<unsigned char> queue = std::vector<unsigned char>(capacity);
    std::size_t head = 0;
    std::size_t used = 0;
    std::size_t peak = 0;
    uint64_t lost = 0;
    bool stopping = false;
    bool finished = false;
    const char* fault = nullptr;
    int usb_status = 0;
    std::mutex mx;
    std::condition_variable cv;
    std::thread worker;
    template <class T> void setting(const char* symbol, T value)
    {
        checked(api.lib.load<int (*)(Dev, T)>(symbol)(dev.get(), value),
                symbol);
    }
    std::vector<int> values;
    unsigned device_index;
    int type = 0;
    int applied_rf = 0;
    std::optional<int> applied_if;
    int set_gain(int requested)
    {
        int gain =
            *std::min_element(values.begin(), values.end(), [&](int a, int b) {
                return std::abs(a - requested) < std::abs(b - requested);
            });
        setting("rtlsdr_set_tuner_gain", gain);
        return applied_rf = gain;
    }
    int set_if_gain(std::optional<int> db, bool exact = false)
    {
        if (db && type != 1) {
            throw std::runtime_error("--if-gain-db requires an E4000 tuner");
        }
        if (type != 1) {
            return 0;
        }
        auto stages = legacy_if_stages(db.value_or(20));
        int total = std::accumulate(stages.begin(), stages.end(), 0);
        if (exact && db && total != *db) {
            const auto& combinations = exact_if_stages();
            auto selected = combinations.find(*db);
            if (selected == combinations.end()) {
                throw std::runtime_error("Unsupported E4000 IF gain");
            }
            stages = selected->second;
            total = *db;
        }
        auto apply =
            api.lib.load<int (*)(Dev, int, int)>("rtlsdr_set_tuner_if_gain");
        for (int i = 5; i >= 0; --i) {
            checked(apply(dev.get(), i + 1, 10 * stages[i]),
                    "rtlsdr_set_tuner_if_gain");
        }
        applied_if = total;
        return total;
    }
    explicit Impl(const RtlSettings& s)
        : device_index(s.index)
    {
        if (s.index >= api.count()) {
            throw std::runtime_error("RTL-SDR index unavailable");
        }
        Dev handle = nullptr;
        checked(api.lib.load<int (*)(Dev*, uint32_t)>("rtlsdr_open")(&handle,
                                                                     s.index),
                "rtlsdr_open");
        dev.reset(handle);
        if (s.expected_device &&
            !(usb_identity(api.lib, "rtlsdr_get_usb_strings", handle) ==
              *s.expected_device)) {
            throw std::runtime_error(
                "The selected RTL-SDR receiver changed. Select it again.");
        }
        int64_t tuner = int64_t(s.channel) + s.offset;
        if (tuner <= 0 || tuner > UINT32_MAX) {
            throw std::runtime_error("Invalid tuner frequency");
        }
        setting("rtlsdr_set_sample_rate", uint32_t(s.rate));
        if (s.ppm) {
            setting("rtlsdr_set_freq_correction", s.ppm);
        }
        setting("rtlsdr_set_center_freq", uint32_t(tuner));
        setting("rtlsdr_set_agc_mode", 0);
        setting("rtlsdr_set_tuner_gain_mode", 1);
        auto gains = api.lib.load<int (*)(Dev, int*)>("rtlsdr_get_tuner_gains");
        int n = gains(handle, nullptr);
        if (n <= 0) {
            throw std::runtime_error("Cannot enumerate tuner gains");
        }
        values.resize(n);
        if (gains(handle, values.data()) != n) {
            throw std::runtime_error("Tuner gain list changed");
        }
        type = api.lib.load<int (*)(Dev)>("rtlsdr_get_tuner_type")(handle);
        int gain = set_gain(s.gain_tenths);
        int if_total =
            set_if_gain(s.exact_if_gain && type != 1 ? std::nullopt : s.if_db,
                        s.exact_if_gain);
        checked(api.lib.load<int (*)(Dev)>("rtlsdr_reset_buffer")(handle),
                "rtlsdr_reset_buffer");
        std::cerr << "RTL " << s.index << " " << api.name(s.index)
                  << " channel_hz=" << s.channel << " tuner_hz=" << tuner
                  << " ppm=" << s.ppm << " offset_hz=" << s.offset
                  << " rate=" << s.rate << " format=cu8 gain_db=" << gain / 10.;
        if (type == 1) {
            std::cerr << " if_db=" << if_total;
        }
        std::cerr << "\n";
        start_stream();
    }
    void start_stream()
    {
        worker = std::thread([this] {
            name_current_thread("dmr-usb");
            int result = async(dev.get(), callback, this, 16, transfer);
            std::lock_guard<std::mutex> lock(mx);
            usb_status = result;
            if (!stopping && !fault) {
                fault = "USB reception ended unexpectedly";
            }
            finished = true;
            cv.notify_all();
        });
    }
    static void callback(unsigned char* data, uint32_t n, void* context)
    {
        auto& self = *static_cast<Impl*>(context);
        std::lock_guard<std::mutex> lock(self.mx);
        if (self.stopping) {
            return;
        }
        if (self.fault || n % 2 || n > capacity - self.used) {
            self.lost += n / 2;
            if (!self.fault) {
                self.fault = n % 2 ? "Incomplete USB IQ pair"
                                   : "RTL input queue overrun";
            }
        } else {
            std::size_t tail = (self.head + self.used) % capacity;
            std::size_t first = std::min<std::size_t>(n, capacity - tail);
            std::memcpy(self.queue.data() + tail, data, first);
            std::memcpy(self.queue.data(), data + first, n - first);
            self.used += n;
            self.peak = std::max(self.peak, self.used);
        }
        self.cv.notify_one();
    }
    void stop()
    {
        if (!worker.joinable()) {
            return;
        }
        std::unique_lock<std::mutex> lock(mx);
        stopping = true;
        while (!finished) {
            lock.unlock();
            cancel(dev.get());
            lock.lock();
            cv.wait_for(lock, std::chrono::milliseconds(20), [&] {
                return finished;
            });
        }
        lock.unlock();
        worker.join();
    }
    void reset_stream()
    {
        checked(api.lib.load<int (*)(Dev)>("rtlsdr_reset_buffer")(dev.get()),
                "rtlsdr_reset_buffer");
        head = used = 0;
        stopping = finished = false;
        start_stream();
    }
    ~Impl()
    {
        stop();
    }
};
RtlInput::RtlInput(const RtlSettings& s)
    : impl(std::make_unique<Impl>(s))
{
}
RtlInput::~RtlInput() = default;
void RtlInput::stop()
{
    impl->stop();
}
std::size_t RtlInput::read(unsigned char* dest, std::size_t capacity)
{
    auto& s = *impl;
    std::unique_lock<std::mutex> lock(s.mx);
    s.cv.wait_for(lock, std::chrono::milliseconds(100), [&] {
        return s.used || s.finished || s.fault;
    });
    if (!s.used && s.fault) {
        throw std::runtime_error(std::string(s.fault) + " (USB status " +
                                 std::to_string(s.usb_status) + ")");
    }
    std::size_t n = std::min(capacity, s.used);
    std::size_t first = std::min(n, s.capacity - s.head);
    std::memcpy(dest, s.queue.data() + s.head, first);
    std::memcpy(dest + first, s.queue.data(), n - first);
    s.head = (s.head + n) % s.capacity;
    s.used -= n;
    return n;
}
bool RtlInput::has_if_gain() const
{
    return impl->type == 1;
}
int RtlInput::legacy_if_gain_total(int requested_db)
{
    const auto stages = legacy_if_stages(requested_db);
    return std::accumulate(stages.begin(), stages.end(), 0);
}
RtlGains RtlInput::gains() const
{
    RtlGains result{impl->device_index, impl->values, {}, impl->applied_rf, {}};
    auto& rf = result.rf_tenths;
    std::sort(rf.begin(), rf.end());
    rf.erase(std::unique(rf.begin(), rf.end()), rf.end());
    if (has_if_gain()) {
        result.default_if_db = legacy_if_gain_total(20);
        for (const auto& entry : exact_if_stages()) {
            result.if_db.push_back(entry.first);
        }
    }
    return result;
}
void RtlInput::set_gain(int value)
{
    impl->set_gain(value);
}
void RtlInput::set_if_gain(std::optional<int> value)
{
    impl->set_if_gain(value, true);
}
RtlGainLevels RtlInput::applied_gains() const
{
    return {impl->applied_rf, impl->applied_if};
}
std::string RtlInput::calibration_device_id() const
{
    const auto usb =
        usb_identity(impl->api.lib, "rtlsdr_get_usb_strings", impl->dev.get());
    if (usb.serial.empty()) {
        return {};
    }
    std::string id = std::to_string(impl->type);
    for (const auto* field : {&usb.manufacturer, &usb.product, &usb.serial}) {
        id += '-';
        for (unsigned char c : *field) {
            constexpr char hex[] = "0123456789abcdef";
            id += hex[c >> 4];
            id += hex[c & 15];
        }
    }
    return id;
}
void RtlInput::restart_with_gains(int gain, std::optional<int> db)
{
    auto& s = *impl;
    s.stop();
    if (s.fault) {
        throw std::runtime_error(s.fault);
    }
    s.set_gain(gain);
    if (has_if_gain()) {
        s.set_if_gain(db, true);
    }
    s.reset_stream();
}
void RtlInput::retune(uint32_t channel, int offset)
{
    auto& s = *impl;
    const int64_t hz = int64_t(channel) + offset;
    if (hz <= 0 || hz > UINT32_MAX) {
        throw std::runtime_error("Invalid tuner frequency");
    }
    s.stop();
    if (s.fault) {
        throw std::runtime_error(s.fault);
    }
    s.setting("rtlsdr_set_center_freq", uint32_t(hz));
    s.reset_stream();
}
void RtlInput::report() const
{
    std::lock_guard<std::mutex> lock(impl->mx);
    std::cerr << "queue_peak_pairs=" << impl->peak / 2
              << " queue_capacity_pairs=" << impl->capacity / 2
              << " dropped_pairs=" << impl->lost << "\n";
}
}
