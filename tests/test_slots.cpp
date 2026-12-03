#include "slot_state.hpp"
#include "lc_vectors.hpp"
#include <stdexcept>
#include <algorithm>

using namespace dmr;
void check(bool value) { if (!value) throw std::runtime_error("Slot state regression"); }
dmr_slot_event event(int slot,int pattern,int64_t sample,const char* data,int size) {
    dmr_slot_event e{};
    e.sample=sample; e.slot=slot; e.pattern=pattern;
    for (int i=0;i<size;++i) e.dibits[i]=data[i]-'0';
    return e;
}
int main() {
    SlotState ending;
    ending.observe(event(2,4,0,terminator,132));
    check(ending.snapshot(0)[1].source==123456 && ending.snapshot(0)[1].tg==262);
    SlotState state;
    auto damaged=event(1,4,0,header,132);
    damaged.dibits[3]^=2; damaged.dibits[50]^=3;
    state.observe(damaged);
    auto row=state.snapshot(0)[0];
    check(row.state==Reception::setup && row.source==123456 && row.tg==262);
    // Join TS2 mid-call, alternate its fragments with TS1 bursts.
    for (int i=0;i<4;++i) {
        state.observe(event(2,8+i,1440+i*2880,embedded+16*i,16));
        state.observe(event(1,4,2880+i*2880,terminator,132));
    }
    auto rows=state.snapshot(11520);
    check(rows[0].state==Reception::ended && rows[0].tg==262);
    check(rows[1].state==Reception::voice && rows[1].source==2636678 && rows[1].tg==9);
    check(rows[1].destination && rows[1].destination->kind==DestinationKind::group &&
          rows[1].destination->id==9);
    state.observe(event(1,4,14400,private_call,132));
    state.observe(event(0,4,15000,header,132));
    check(state.snapshot(35999)[0].state==Reception::setup);
    rows=state.snapshot(36000);
    check(rows[0].state==Reception::none && rows[0].source==654321 && rows[0].tg==262);
    check(rows[0].destination && rows[0].destination->kind==DestinationKind::individual &&
          rows[0].destination->id==262);
    check(rows[1].state==Reception::none && rows[1].source==2636678);
    for (int i=0;i<4;++i)
        state.observe(event(2,8+i,37440+i*2880,embedded_private+16*i,16));
    rows=state.snapshot(46080);
    check(rows[1].state==Reception::voice && rows[1].source==654321 && rows[1].tg==9);
    check(rows[1].destination && rows[1].destination->kind==DestinationKind::individual &&
          rows[1].destination->id==1234567);
    state.observe(event(2,4,48960,header,132));
    rows=state.snapshot(48960);
    check(rows[1].destination && rows[1].destination->kind==DestinationKind::group &&
          rows[1].destination->id==262);
    check(rows[0].destination && rows[0].destination->kind==DestinationKind::individual);
    for (int mode=0;mode<4;++mode) {
        SlotState rx;
        rx.observe(event(1,4,0,invalid_rs,132));
        for (int i=0;i<4;++i) {
            auto e=event(1,i+8,2880+i*2880,(mode==0 ? bad_checksum : embedded)+16*i,16);
            if (mode==1 && i==2) continue;
            if (mode==2 && i==3) ++e.sample;
            if (mode==3 && i==0) e.dibits[0]^=1;
            rx.observe(e);
        }
        const auto invalid=rx.snapshot(20000)[0];
        check(!invalid.source && !invalid.tg && !invalid.destination);
    }
}
