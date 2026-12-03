#pragma once
#include "decoder.h"
#include <array>
#include <optional>

namespace dmr {
enum class Reception { none, voice, data, setup, ended, idle };
const char* label(Reception state);
enum class DestinationKind { group, individual };
struct Destination {
    DestinationKind kind;
    unsigned id;
};
struct SlotRow {
    Reception state=Reception::none;
    std::optional<unsigned> tg, source;
    std::optional<Destination> destination;
};
class SlotState {
public:
    void observe(const dmr_slot_event& event);
    std::array<SlotRow,2> snapshot(int64_t sample) const;
private:
    struct Lane {
        SlotRow row;
        int64_t seen=-21600;
        int fragments=0;
        std::array<uint8_t,128> embedded{};
    };
    std::array<Lane,2> lanes{};
};
}
