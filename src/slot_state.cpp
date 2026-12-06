#include "slot_state.hpp"

#include <algorithm>
#include <cstddef>

namespace dmr {
namespace {
using Byte = uint8_t;
constexpr int64_t slot_timeout = 21600;
// Masks over the information bits for each systematic Hamming check bit.
constexpr unsigned row_masks[] = {0x1af, 0x35e, 0x6bc, 0x4d7};
constexpr unsigned col_masks[] = {0x6b, 0xd7, 0x1af, 0x135};
constexpr unsigned extended_mask = 0x765;
unsigned parity(unsigned x)
{
    unsigned p = 0;
    while (x) {
        x &= x - 1;
        p ^= 1;
    }
    return p;
}
unsigned syndrome(unsigned word, int info, const unsigned* masks)
{
    unsigned s = 0;
    for (int p = 0; p < 4; ++p) {
        s |= (parity(word & masks[p]) ^ ((word >> (info + p)) & 1)) << p;
    }
    return s;
}
// Repair passes report flips. Verification passes report residual syndromes.
bool hamming(
    Byte* line, int stride, int info, const unsigned* masks, bool repair)
{
    unsigned word = 0;
    for (int j = 0; j < info + 4; ++j) {
        word |= unsigned(line[j * stride]) << j;
    }
    unsigned s = syndrome(word, info, masks);
    if (!repair || !s) {
        return s != 0;
    }
    for (int j = 0; j < info + 4; ++j) {
        if (syndrome(1u << j, info, masks) == s) {
            line[j * stride] ^= 1;
            return true;
        }
    }
    return false;
}
int slot_type(const Byte* d)
{
    static constexpr int rows[] = {
        0x3da, 0xdd9, 0x6cd, 0x367, 0xdc6, 0xa97, 0x93e, 0x8eb};
    int word = 0;
    for (int start : {49, 78}) {
        for (int k = start; k < start + 5; ++k) {
            word = (word << 2) | d[k];
        }
    }
    static const auto codes = [] {
        std::array<int, 256> result{};
        for (int i = 0; i < 256; ++i) {
            int code = i << 12;
            for (int k = 0; k < 8; ++k) {
                if (i & (128 >> k)) {
                    code ^= rows[k];
                }
            }
            result[i] = code;
        }
        return result;
    }();
    for (int i = 0; i < 256; ++i) {
        unsigned delta = word ^ codes[i];
        for (int j = 0; j < 3 && delta; ++j) {
            delta &= delta - 1;
        }
        if (!delta) {
            return i & 15;
        }
    }
    return -1;
}
int gf_mul(int a, int b)
{
    int result = 0;
    while (b) {
        if (b & 1) {
            result ^= a;
        }
        b >>= 1;
        a <<= 1;
        if (a & 256) {
            a ^= 0x11d;
        }
    }
    return result;
}
using Payload = std::array<Byte, 12>;
void append(Payload& bytes, int& pos, Byte bit)
{
    bytes[pos / 8] |= bit << (7 - pos % 8);
    ++pos;
}
bool full_lc(const Byte* dibits, int kind, Payload& bytes)
{
    std::array<Byte, 196> bits{};
    for (int i = 0; i < 196; ++i) {
        int k = i * 181 % 196;
        Byte dibit = dibits[k / 2 + (k >= 98 ? 34 : 0)];
        bits[i] = (dibit >> (1 - k % 2)) & 1;
    }
    for (int pass = 0; pass < 5; ++pass) {
        bool changed = false;
        for (int c = 0; c < 15; ++c) {
            changed |= hamming(&bits[1 + c], 15, 9, col_masks, true);
        }
        for (int r = 0; r < 9; ++r) {
            changed |= hamming(&bits[1 + 15 * r], 1, 11, row_masks, true);
        }
        if (!changed) {
            break;
        }
    }
    for (int c = 0; c < 15; ++c) {
        if (hamming(&bits[1 + c], 15, 9, col_masks, false)) {
            return false;
        }
    }
    int pos = 0;
    for (int r = 0; r < 9; ++r) {
        Byte* line = &bits[1 + 15 * r];
        if (hamming(line, 1, 11, row_masks, false)) {
            return false;
        }
        for (int i = r == 0 ? 3 : 0; i < 11; ++i) {
            append(bytes, pos, line[i]);
        }
    }
    int p0 = 0;
    int p1 = 0;
    int p2 = 0;
    for (int j = 0; j < 9; ++j) {
        int d = bytes[j] ^ p2;
        p2 = p1 ^ gf_mul(14, d);
        p1 = p0 ^ gf_mul(56, d);
        p0 = gf_mul(64, d);
    }
    int mask = kind == 1 ? 0x96 : 0x99;
    return bytes[9] == (p2 ^ mask) && bytes[10] == (p1 ^ mask) &&
           bytes[11] == (p0 ^ mask);
}
bool embedded_lc(const std::array<Byte, 128>& bits, Payload& bytes)
{
    unsigned columns = 0;
    int checksum = 0;
    int pos = 0;
    for (int r = 0; r < 8; ++r) {
        unsigned word = 0;
        for (int c = 0; c < 16; ++c) {
            word |= unsigned(bits[16 * r + c]) << c;
        }
        columns ^= word;
        if (r == 7) {
            break;
        }
        if (syndrome(word, 11, row_masks) ||
            parity(word & extended_mask) != (word >> 15)) {
            return false;
        }
        for (int c = 0; c < (r < 2 ? 11 : 10); ++c) {
            append(bytes, pos, bits[16 * r + c]);
        }
        if (r >= 2) {
            checksum = (checksum << 1) | bits[16 * r + 10];
        }
    }
    int sum = 0;
    for (auto b : bytes) {
        sum += b;
    }
    return !columns && sum % 31 == checksum;
}

bool append_character(std::string& text, unsigned cp)
{
    if (cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) {
        return false;
    }
    // Keep on-air control characters out of the slot label.
    if (cp < 32 || (cp >= 127 && cp < 160) || cp == 0x2028 || cp == 0x2029) {
        cp = ' ';
    }
    if (cp < 0x80) {
        text += char(cp);
    } else {
        const int trailing = cp < 0x800 ? 1 : cp < 0x10000 ? 2 : 3;
        constexpr unsigned prefix[] = {0, 0xc0, 0xe0, 0xf0};
        text += char(prefix[trailing] | (cp >> (6 * trailing)));
        for (int i = trailing - 1; i >= 0; --i) {
            text += char(0x80 | (cp >> (6 * i) & 0x3f));
        }
    }
    return true;
}

std::string
alias_text(const std::array<unsigned, 31>& units, int length, unsigned format)
{
    while (length && !units[length - 1]) {
        --length;
    }
    std::string text;
    for (int i = 0; i < length; ++i) {
        unsigned cp = units[i];
        if (format == 2 && cp >= 0x80) {
            if (cp < 0xc2 || cp > 0xf4) {
                return {};
            }
            const int trailing = cp < 0xe0 ? 1 : cp < 0xf0 ? 2 : 3;
            constexpr unsigned minimum[] = {0, 0x80, 0x800, 0x10000};
            if (i + trailing >= length) {
                return {};
            }
            cp &= 0x7f >> (trailing + 1);
            for (int j = 0; j < trailing; ++j) {
                const auto next = units[++i];
                if ((next & 0xc0) != 0x80) {
                    return {};
                }
                cp = (cp << 6) | (next & 0x3f);
            }
            if (cp < minimum[trailing]) {
                return {};
            }
        } else if (format == 3 && cp >= 0xd800 && cp <= 0xdbff) {
            if (++i == length || units[i] < 0xdc00 || units[i] > 0xdfff) {
                return {};
            }
            cp = 0x10000 + ((cp - 0xd800) << 10) + (units[i] - 0xdc00);
        }
        if (!append_character(text, cp)) {
            return {};
        }
    }
    const auto first = text.find_first_not_of(' ');
    if (first == std::string::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(' ') - first + 1);
}
}

void SlotState::Lane::TalkerAlias::observe(const Payload& bytes)
{
    if (bytes[0] < 4 || bytes[0] > 7 || bytes[1] != 0) {
        return;
    }
    const unsigned packet = bytes[0] - 4;
    if (packet && !(received & 1)) {
        return;
    }
    std::array<Byte, 7> data;
    std::copy_n(bytes.begin() + 2, data.size(), data.begin());
    if (packet == 0 && (!(received & 1) || data != packets[0])) {
        received = 0;
    }
    packets[packet] = data;
    received |= 1u << packet;

    const unsigned format = packets[0][0] >> 6;
    const int length = (packets[0][0] >> 1) & 31;
    constexpr int unit_bits[] = {7, 8, 8, 16};
    const int start = format == 0 ? 7 : 8;
    const int end = start + length * unit_bits[format];
    if (!length || end > 4 * 56) {
        received = 0;
        return;
    }
    const unsigned required = (1u << ((end + 55) / 56)) - 1;
    if ((received & required) != required) {
        return;
    }

    std::array<unsigned, 31> units{};
    int bit = start;
    for (int i = 0; i < length; ++i) {
        for (int j = 0; j < unit_bits[format]; ++j, ++bit) {
            units[i] = (units[i] << 1) |
                       ((packets[bit / 56][bit % 56 / 8] >> (7 - bit % 8)) & 1);
        }
    }
    auto text = alias_text(units, length, format);
    if (!text.empty()) {
        pending = std::move(text);
    }
    received = 0;
}

void SlotState::Lane::end_call()
{
    in_call = identified = false;
    alias = {};
}

void SlotState::Lane::begin_call()
{
    end_call();
    in_call = true;
    row.talker_alias.clear();
}

void SlotState::Lane::publish_alias()
{
    if (!identified || alias.pending.empty()) {
        return;
    }
    row.talker_alias.swap(alias.pending);
    alias.pending.clear();
}

void SlotState::Lane::update_address(const Payload& bytes, bool embedded)
{
    unsigned op = embedded ? bytes[0] : bytes[0] & 63;
    if ((op != 0 && op != 3) || bytes[1] != 0) {
        return;
    }
    unsigned dst = bytes[3] << 16 | bytes[4] << 8 | bytes[5];
    unsigned src = bytes[6] << 16 | bytes[7] << 8 | bytes[8];
    if (!dst || !src) {
        return;
    }
    const auto kind =
        op == 0 ? DestinationKind::group : DestinationKind::individual;
    if ((identified || !in_call) &&
        (row.source != src || !row.destination || row.destination->id != dst ||
         row.destination->kind != kind)) {
        alias = {};
        row.talker_alias.clear();
    }
    row.source = src;
    row.destination = Destination{kind, dst};
    if (op == 0) {
        row.tg = dst;
    }
    identified = in_call;
    publish_alias();
}
void SlotState::observe(const dmr_slot_event& e)
{
    if (e.slot < 1 || e.slot > 2 || e.pattern < 0 || e.pattern > 11) {
        return;
    }
    auto& lane = lanes[e.slot - 1];
    auto& row = lane.row;
    Payload bytes{};
    if (e.sample - lane.seen >= slot_timeout) {
        lane.end_call();
    }
    if (e.pattern >= 8) {
        int phase = e.pattern - 8;
        if (phase == 0) {
            lane.fragments = 0;
        }
        if (lane.fragments != phase ||
            (phase && e.sample - lane.seen != 2880)) {
            lane.fragments = 0;
            return;
        }
        if (!lane.in_call) {
            lane.begin_call();
        }
        for (int j = 0; j < 32; ++j) {
            int i = phase * 32 + j;
            lane.embedded[i == 127 ? 127 : i * 16 % 127] =
                (e.dibits[j / 2] >> (1 - j % 2)) & 1;
        }
        if (++lane.fragments == 4) {
            lane.fragments = 0;
            if (embedded_lc(lane.embedded, bytes)) {
                lane.update_address(bytes, true);
                lane.alias.observe(bytes);
                lane.publish_alias();
            }
        }
        row.state = Reception::voice;
    } else {
        lane.fragments = 0;
        row.state = Reception::voice;
        if (e.pattern < 4) {
            if (!lane.in_call) {
                lane.begin_call();
            }
        } else {
            int kind = slot_type(e.dibits);
            switch (kind) {
            case 1:
                row.state = Reception::setup;
                lane.begin_call();
                break;
            case 2:
                row.state = Reception::ended;
                break;
            case 9:
                row.state = Reception::idle;
                break;
            default:
                row.state = Reception::data;
            }
            if ((kind == 1 || kind == 2) && full_lc(e.dibits, kind, bytes)) {
                lane.update_address(bytes, false);
            }
            if (kind >= 0 && kind != 1) {
                lane.end_call();
            }
        }
    }
    lane.seen = e.sample;
}
std::array<SlotRow, 2> SlotState::snapshot(int64_t sample) const
{
    std::array<SlotRow, 2> result;
    for (std::size_t i = 0; i < 2; ++i) {
        result[i] = lanes[i].row;
        if (sample - lanes[i].seen >= slot_timeout) {
            result[i].state = Reception::none;
        }
    }
    return result;
}
const char* label(Reception state)
{
    constexpr const char* labels[] = {
        "No signal", "Voice", "Data", "Call setup", "Call ended", "Idle"};
    return labels[static_cast<int>(state)];
}
}
