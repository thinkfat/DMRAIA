#pragma once
#include "decoder.h"

#include <array>
#include <optional>
#include <string>

namespace dmr {
enum class Reception {
    none,
    voice,
    data,
    setup,
    ended,
    idle
};
const char* label(Reception state);
enum class DestinationKind {
    group,
    individual
};
struct Destination {
    DestinationKind kind;
    unsigned id;
};
struct SlotRow {
    Reception state = Reception::none;
    std::optional<unsigned> tg;
    std::optional<unsigned> source;
    std::optional<Destination> destination;
    std::string talker_alias;
};
class SlotState {
public:
    void observe(const dmr_slot_event& event);
    std::array<SlotRow, 2> snapshot(int64_t sample) const;

private:
    struct Lane {
        struct TalkerAlias {
            std::array<std::array<uint8_t, 7>, 4> packets{};
            unsigned received = 0;
            std::string pending;
            void observe(const std::array<uint8_t, 12>& bytes);
        };
        SlotRow row;
        int64_t seen = -21600;
        int fragments = 0;
        std::array<uint8_t, 128> embedded{};
        bool in_call = false;
        bool identified = false;
        TalkerAlias alias;
        void begin_call();
        void end_call();
        void update_address(const std::array<uint8_t, 12>& bytes,
                            bool embedded);
        void publish_alias();
    };
    std::array<Lane, 2> lanes{};
};
}
