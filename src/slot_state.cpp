#include "slot_state.hpp"
#include <algorithm>

namespace dmr {
namespace {
using Byte=uint8_t;
// Masks over the information bits for each systematic Hamming check bit.
constexpr unsigned row_masks[]={0x1af, 0x35e, 0x6bc, 0x4d7};
constexpr unsigned col_masks[]={0x6b, 0xd7, 0x1af, 0x135};
constexpr unsigned extended_mask=0x765;
unsigned parity(unsigned x) {
    unsigned p=0;
    while (x) { x &= x-1; p^=1; }
    return p;
}
unsigned syndrome(unsigned word,int info,const unsigned* masks) {
    unsigned s=0;
    for (int p=0;p<4;++p)
        s |= (parity(word&masks[p]) ^ ((word>>(info+p))&1))<<p;
    return s;
}
// Repair passes report flips. Verification passes report residual syndromes.
bool hamming(Byte* line,int stride,int info,const unsigned* masks,bool repair) {
    unsigned word=0;
    for (int j=0;j<info+4;++j) word|=unsigned(line[j*stride])<<j;
    unsigned s=syndrome(word,info,masks);
    if (!repair || !s) return s!=0;
    for (int j=0;j<info+4;++j)
        if (syndrome(1u<<j,info,masks)==s) {
            line[j*stride]^=1;
            return true;
        }
    return false;
}
int slot_type(const Byte* d) {
    static constexpr int rows[]={0x3da,0xdd9,0x6cd,0x367,0xdc6,0xa97,0x93e,0x8eb};
    int word=0;
    for (int start:{49,78})
        for (int k=start;k<start+5;++k) word=(word<<2)|d[k];
    static const auto codes=[] {
        std::array<int,256> result{};
        for (int i=0;i<256;++i) {
            int code=i<<12;
            for (int k=0;k<8;++k) if (i&(128>>k)) code^=rows[k];
            result[i]=code;
        }
        return result;
    }();
    for (int i=0;i<256;++i) {
        unsigned delta=word^codes[i];
        for (int j=0;j<3 && delta;++j) delta&=delta-1;
        if (!delta) return i&15;
    }
    return -1;
}
int gf_mul(int a,int b) {
    int result=0;
    while (b) {
        if (b&1) result^=a;
        b>>=1; a<<=1;
        if (a&256) a^=0x11d;
    }
    return result;
}
using Payload=std::array<Byte,12>;
void append(Payload& bytes,int& pos,Byte bit) {
    bytes[pos/8]|=bit<<(7-pos%8);
    ++pos;
}
bool full_lc(const Byte* dibits,int kind,Payload& bytes) {
    std::array<Byte,196> bits{};
    for (int i=0;i<196;++i) {
        int k=i*181%196;
        Byte dibit=dibits[k/2+(k>=98 ? 34 : 0)];
        bits[i]=(dibit>>(1-k%2))&1;
    }
    for (int pass=0;pass<5;++pass) {
        bool changed=false;
        for (int c=0;c<15;++c) changed|=hamming(&bits[1+c],15,9,col_masks,true);
        for (int r=0;r<9;++r) changed|=hamming(&bits[1+15*r],1,11,row_masks,true);
        if (!changed) break;
    }
    for (int c=0;c<15;++c) if (hamming(&bits[1+c],15,9,col_masks,false)) return false;
    int pos=0;
    for (int r=0;r<9;++r) {
        Byte* line=&bits[1+15*r];
        if (hamming(line,1,11,row_masks,false)) return false;
        for (int i=r==0 ? 3 : 0;i<11;++i) append(bytes,pos,line[i]);
    }
    int p0=0,p1=0,p2=0;
    for (int j=0;j<9;++j) {
        int d=bytes[j]^p2;
        p2=p1^gf_mul(14,d); p1=p0^gf_mul(56,d); p0=gf_mul(64,d);
    }
    int mask=kind==1 ? 0x96 : 0x99;
    return bytes[9]==(p2^mask) && bytes[10]==(p1^mask) && bytes[11]==(p0^mask);
}
bool embedded_lc(const std::array<Byte,128>& bits,Payload& bytes) {
    unsigned columns=0;
    int checksum=0,pos=0;
    for (int r=0;r<8;++r) {
        unsigned word=0;
        for (int c=0;c<16;++c) word|=unsigned(bits[16*r+c])<<c;
        columns^=word;
        if (r==7) break;
        if (syndrome(word,11,row_masks) || parity(word&extended_mask)!=(word>>15)) return false;
        for (int c=0;c<(r<2 ? 11 : 10);++c) append(bytes,pos,bits[16*r+c]);
        if (r>=2) checksum=(checksum<<1)|bits[16*r+10];
    }
    int sum=0;
    for (auto b:bytes) sum+=b;
    return !columns && sum%31==checksum;
}
void update_last_heard(SlotRow& row,const Payload& bytes,bool embedded) {
    unsigned op=embedded ? bytes[0] : bytes[0]&63;
    if ((op!=0 && op!=3) || bytes[1]!=0) return;
    unsigned dst=bytes[3]<<16 | bytes[4]<<8 | bytes[5];
    unsigned src=bytes[6]<<16 | bytes[7]<<8 | bytes[8];
    if (!dst || !src) return;
    row.source=src;
    row.destination=Destination{op==0 ? DestinationKind::group : DestinationKind::individual,dst};
    if (op==0) row.tg=dst;
}
}
void SlotState::observe(const dmr_slot_event& e) {
    if (e.slot<1 || e.slot>2 || e.pattern<0 || e.pattern>11) return;
    auto& lane=lanes[e.slot-1];
    auto& row=lane.row;
    Payload bytes{};
    if (e.pattern>=8) {
        int phase=e.pattern-8;
        if (phase==0) lane.fragments=0;
        if (lane.fragments!=phase || (phase && e.sample-lane.seen!=2880)) {
            lane.fragments=0;
            return;
        }
        for (int j=0;j<32;++j) {
            int i=phase*32+j;
            lane.embedded[i==127 ? 127 : i*16%127]=(e.dibits[j/2]>>(1-j%2))&1;
        }
        if (++lane.fragments==4) {
            lane.fragments=0;
            if (embedded_lc(lane.embedded,bytes)) update_last_heard(row,bytes,true);
        }
        row.state=Reception::voice;
    } else {
        lane.fragments=0;
        row.state=Reception::voice;
        if (e.pattern>=4) {
            int kind=slot_type(e.dibits);
            switch (kind) {
            case 1: row.state=Reception::setup; break;
            case 2: row.state=Reception::ended; break;
            case 9: row.state=Reception::idle; break;
            default: row.state=Reception::data;
            }
            if ((kind==1 || kind==2) && full_lc(e.dibits,kind,bytes))
                update_last_heard(row,bytes,false);
        }
    }
    lane.seen=e.sample;
}
std::array<SlotRow,2> SlotState::snapshot(int64_t sample) const {
    std::array<SlotRow,2> result;
    for (size_t i=0;i<2;++i) {
        result[i]=lanes[i].row;
        if (sample-lanes[i].seen>=21600) result[i].state=Reception::none;
    }
    return result;
}
const char* label(Reception state) {
    constexpr const char* labels[]={"No signal","Voice","Data","Call setup","Call ended","Idle"};
    return labels[static_cast<int>(state)];
}
}
