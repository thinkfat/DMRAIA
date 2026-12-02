#pragma once
#include <cstdint>
#include <memory>
#include <optional>

namespace dmr {
struct RtlSettings {
    unsigned index=0;
    uint32_t channel=0;
    int rate=256000, offset=96000, gain_tenths=190, ppm=0;
    std::optional<int> if_db;
};
class RtlInput {
public:
    static void list();
    explicit RtlInput(const RtlSettings&);
    ~RtlInput();
    // One consumer. Returns bytes (whole IQ pairs), or zero on a 100 ms timeout.
    size_t read(unsigned char* dest,size_t capacity);
    void stop();
    void retune(uint32_t channel,int offset);
    void set_gain(int gain_tenths);
    void set_if_gain(std::optional<int> db);
    bool has_if_gain() const;
    void report() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
