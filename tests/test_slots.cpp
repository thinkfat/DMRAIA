#include "lc_vectors.hpp"
#include "slot_state.hpp"

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <vector>

void check(bool value)
{
    if (!value) {
        throw std::runtime_error("Slot state regression");
    }
}
dmr_slot_event
event(int slot, int pattern, int64_t sample, const char* data, int size)
{
    dmr_slot_event e{};
    e.sample = sample;
    e.slot = slot;
    e.pattern = pattern;
    for (int i = 0; i < size; ++i) {
        e.dibits[i] = data[i] - '0';
    }
    return e;
}
void test_talker_alias()
{
    dmr::SlotState state;
    int64_t samples[] = {2880, 4320};
    auto packet = [&](int slot, const char* data, bool corrupt = false) {
        auto& sample = samples[slot - 1];
        for (int i = 0; i < 4; ++i) {
            auto e = event(slot, 8 + i, sample + i * 2880, data + 16 * i, 16);
            if (corrupt && i == 2) {
                e.dibits[0] ^= 1;
            }
            state.observe(e);
        }
        sample += 17280;
        return state.snapshot(sample - 1)[slot - 1].talker_alias;
    };
    state.observe(event(1, 4, 0, header, 132));
    check(packet(1, alias_ascii[0]).empty());
    check(packet(1, alias_ascii[1]).empty());
    check(packet(2, alias_latin1).empty()); // No source yet.
    check(packet(1, alias_ascii[2], true).empty());
    check(packet(1, alias_ascii[3]).empty());
    check(packet(1, alias_ascii[0])
              .empty()); // Repeated header retains valid blocks.
    check(packet(1, alias_ascii[2]) == "ABCDEFGHIJKLMNOPQRSTUVWXYZ12345");
    check(packet(2, embedded_private) ==
          u8"Jörg"); // Late entry associates the alias.
    check(packet(2, alias_invalid_utf8) == u8"Jörg");
    check(packet(2, alias_utf8[0]) == u8"Jörg");
    check(packet(2, embedded_private) == u8"Jörg");
    check(packet(2, alias_utf8[1]) == u8"DL1AB Ä");
    check(packet(2, alias_utf16[0]) == u8"DL1AB Ä");
    check(packet(2, alias_utf16[1]) == u8"AB😀");
    check(packet(2, embedded).empty()); // Another source on the same slot.
    check(state.snapshot(samples[1])[0].talker_alias ==
          "ABCDEFGHIJKLMNOPQRSTUVWXYZ12345");

    check(packet(1, alias_utf8[0]) == "ABCDEFGHIJKLMNOPQRSTUVWXYZ12345");
    state.observe(event(1, 4, samples[0] - 2880, terminator, 132));
    check(state.snapshot(samples[0])[0].talker_alias ==
          "ABCDEFGHIJKLMNOPQRSTUVWXYZ12345");
    state.observe(event(1, 4, samples[0] - 1440, header, 132));
    check(packet(1, alias_utf8[1])
              .empty()); // Continuation from the previous call.
    check(packet(1, alias_latin1) == u8"Jörg");
    samples[0] += 48000;
    check(state.snapshot(samples[0])[0].state == dmr::Reception::none);
    check(packet(1, alias_utf8[0])
              .empty()); // Late entry after loss of reception.
}
void test_talker_alias_voice_stream()
{
    constexpr int slot_pair = 2880;
    constexpr int superframe = 6 * slot_pair;
    constexpr uint64_t ts2_voice_sync = 0x7DFFD5F55D5F;
    const char* packets[] = {embedded, alias_utf8[0], embedded, alias_utf8[1]};
    std::vector<float> hz(4 * superframe, 0.f);
    auto symbol = [&](int pos, unsigned dibit) {
        constexpr float levels[] = {648, 1944, -648, -1944};
        std::fill_n(hz.begin() + pos, 10, levels[dibit]);
    };
    for (int n = 0; n < 4; ++n) {
        for (int burst = 0; burst < 6; ++burst) {
            const int start = n * superframe + burst * slot_pair;
            for (int j = 0; j < 132; ++j) {
                symbol(start + 10 * j, 0);
            }
            if (burst == 0) {
                for (int j = 0; j < 24; ++j) {
                    symbol(start + 10 * (54 + j),
                           (ts2_voice_sync >> (46 - 2 * j)) & 3);
                }
            } else if (burst <= 4) {
                for (int j = 0; j < 16; ++j) {
                    symbol(start + 10 * (58 + j),
                           packets[n][16 * (burst - 1) + j] - '0');
                }
            }
        }
    }
    const std::unique_ptr<void, decltype(&dmr_voice_destroy)> voice(
        dmr_voice_create(0), dmr_voice_destroy);
    check(bool(voice));
    dmr_voice_process(voice.get(), hz.data(), int(hz.size()), nullptr);
    int count = 0;
    const auto* events = dmr_voice_events(voice.get(), &count);
    dmr::SlotState state;
    for (int i = 0; i < count; ++i) {
        state.observe(events[i]);
    }
    const auto rows = state.snapshot(hz.size());
    check(rows[0].talker_alias.empty());
    check(rows[1].source == 2636678 && rows[1].talker_alias == u8"DL1AB Ä");

    const std::vector<dmr_slot_event> expected(events, events + count);
    const auto bursts = dmr_voice_bursts(voice.get());
    // Switch after a voice sync has been accepted but before its burst ends.
    constexpr int prefix = 803;
    dmr_voice_process(voice.get(), hz.data(), prefix, nullptr);
    dmr_voice_resync(voice.get());
    check(dmr_voice_bursts(voice.get()) == bursts);
    dmr_voice_process(voice.get(), hz.data(), int(hz.size()), nullptr);
    events = dmr_voice_events(voice.get(), &count);
    check(std::size_t(count) == expected.size());
    for (int i = 0; i < count; ++i) {
        check(events[i].sample ==
                  expected[i].sample + int64_t(hz.size()) + prefix &&
              events[i].slot == expected[i].slot &&
              events[i].pattern == expected[i].pattern &&
              std::equal(events[i].dibits,
                         events[i].dibits + 132,
                         expected[i].dibits));
    }
}
int main()
{
    test_talker_alias();
    test_talker_alias_voice_stream();
    dmr::SlotState ending;
    ending.observe(event(2, 4, 0, terminator, 132));
    check(ending.snapshot(0)[1].source == 123456 &&
          ending.snapshot(0)[1].tg == 262);
    dmr::SlotState state;
    auto damaged = event(1, 4, 0, header, 132);
    damaged.dibits[3] ^= 2;
    damaged.dibits[50] ^= 3;
    state.observe(damaged);
    auto row = state.snapshot(0)[0];
    check(row.state == dmr::Reception::setup && row.source == 123456 &&
          row.tg == 262);
    // Join TS2 mid-call, alternate its fragments with TS1 bursts.
    for (int i = 0; i < 4; ++i) {
        state.observe(event(2, 8 + i, 1440 + i * 2880, embedded + 16 * i, 16));
        state.observe(event(1, 4, 2880 + i * 2880, terminator, 132));
    }
    auto rows = state.snapshot(11520);
    check(rows[0].state == dmr::Reception::ended && rows[0].tg == 262);
    check(rows[1].state == dmr::Reception::voice && rows[1].source == 2636678 &&
          rows[1].tg == 9);
    check(rows[1].destination &&
          rows[1].destination->kind == dmr::DestinationKind::group &&
          rows[1].destination->id == 9);
    state.observe(event(1, 4, 14400, private_call, 132));
    state.observe(event(0, 4, 15000, header, 132));
    check(state.snapshot(35999)[0].state == dmr::Reception::setup);
    rows = state.snapshot(36000);
    check(rows[0].state == dmr::Reception::none && rows[0].source == 654321 &&
          rows[0].tg == 262);
    check(rows[0].destination &&
          rows[0].destination->kind == dmr::DestinationKind::individual &&
          rows[0].destination->id == 262);
    check(rows[1].state == dmr::Reception::none && rows[1].source == 2636678);
    for (int i = 0; i < 4; ++i) {
        state.observe(
            event(2, 8 + i, 37440 + i * 2880, embedded_private + 16 * i, 16));
    }
    rows = state.snapshot(46080);
    check(rows[1].state == dmr::Reception::voice && rows[1].source == 654321 &&
          rows[1].tg == 9);
    check(rows[1].destination &&
          rows[1].destination->kind == dmr::DestinationKind::individual &&
          rows[1].destination->id == 1234567);
    state.observe(event(2, 4, 48960, header, 132));
    rows = state.snapshot(48960);
    check(rows[1].destination &&
          rows[1].destination->kind == dmr::DestinationKind::group &&
          rows[1].destination->id == 262);
    check(rows[0].destination &&
          rows[0].destination->kind == dmr::DestinationKind::individual);
    for (int mode = 0; mode < 4; ++mode) {
        dmr::SlotState rx;
        rx.observe(event(1, 4, 0, invalid_rs, 132));
        for (int i = 0; i < 4; ++i) {
            auto e = event(1,
                           i + 8,
                           2880 + i * 2880,
                           (mode == 0 ? bad_checksum : embedded) + 16 * i,
                           16);
            if (mode == 1 && i == 2) {
                continue;
            }
            if (mode == 2 && i == 3) {
                ++e.sample;
            }
            if (mode == 3 && i == 0) {
                e.dibits[0] ^= 1;
            }
            rx.observe(e);
        }
        const auto invalid = rx.snapshot(20000)[0];
        check(!invalid.source && !invalid.tg && !invalid.destination);
    }
}
