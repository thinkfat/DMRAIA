#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace dmr {
struct RtlUsbIdentity {
    std::string manufacturer;
    std::string product;
    std::string serial;
    bool operator==(const RtlUsbIdentity& other) const
    {
        return manufacturer == other.manufacturer && product == other.product &&
               serial == other.serial;
    }
};
struct RtlSettings {
    unsigned index = 0;
    uint32_t channel = 0;
    int rate = 256000;
    int offset = 96000;
    int gain_tenths = 190;
    int ppm = 0;
    std::optional<int> if_db;
    bool exact_if_gain = false;
    std::optional<RtlUsbIdentity> expected_device;
};
struct RtlGains {
    unsigned device_index;
    std::vector<int> rf_tenths;
    std::vector<int> if_db;
    int applied_rf_tenths;
    std::optional<int> default_if_db;
};
struct RtlGainLevels {
    std::optional<int> rf_tenths;
    std::optional<int> if_db;
};
struct RtlDevice {
    unsigned index;
    std::string name;
    RtlUsbIdentity usb;
};
class RtlInput {
public:
    static void list();
    static std::vector<RtlDevice> devices();
    static int legacy_if_gain_total(int requested_db);
    explicit RtlInput(const RtlSettings&);
    ~RtlInput();
    // One consumer. Returns bytes (whole IQ pairs), or zero on a 100 ms timeout.
    std::size_t read(unsigned char* dest, std::size_t capacity);
    void stop();
    void retune(uint32_t channel, int offset);
    void restart_with_gains(int gain_tenths, std::optional<int> if_db);
    void set_gain(int gain_tenths);
    // A selected IF total is applied exactly. An empty value selects the default.
    void set_if_gain(std::optional<int> db);
    bool has_if_gain() const;
    RtlGains gains() const;
    RtlGainLevels applied_gains() const;
    std::string calibration_device_id() const;
    void report() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
