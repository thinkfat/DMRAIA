#include "frontend.hpp"
#include "raw_frontend.hpp"
#include "rtl_input.hpp"
#include <csignal>
#include <chrono>
#include <optional>
#include "spectrum.hpp"
#include "modulation.hpp"
#include "slot_state.hpp"
#include "analyzer.hpp"
#include "decoder.h"
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>

namespace fs=std::filesystem;
using namespace std;

struct OutputFile {
    fs::path path;
    FILE* stream;
    bool complete=false;
    explicit OutputFile(fs::path name): path(std::move(name)), stream(fopen(path.c_str(),"wbx")) {
        if (!stream) throw runtime_error("Cannot create new file: "+path.string());
    }
    OutputFile(const OutputFile&)=delete;
    ~OutputFile() {
        if (stream) fclose(stream);
        if (!complete) { error_code ec; fs::remove(path,ec); }
    }
    void write(const void* data,size_t bytes) {
        if (bytes && fwrite(data,1,bytes,stream)!=bytes) throw runtime_error("Write failed: "+path.string());
    }
    void close() {
        auto* handle=stream;
        stream=nullptr;
        if (fclose(handle)) throw runtime_error("Close failed: "+path.string());
    }
};
volatile std::sig_atomic_t interrupted=0;
void interrupt_live(int) {interrupted=1;}
struct Options {
    optional<dmr::RtlSettings> live;
    int seconds=0;
    fs::path capture;
    fs::path input,wav,events,states,checkpoints,measurements,spectrum,wide_iq;
    vector<int> blocks{4096};
    int slot=2,raw_rate=0;
    optional<int> tuner_offset,channel_bw;
    string raw_format;
    bool matched=true;
};
int integer(const string& s,int low,int high) {
    int v=0;
    auto r=from_chars(s.data(),s.data()+s.size(),v);
    if (r.ec!=errc{} || r.ptr!=s.data()+s.size() || v<low || v>high)
        throw runtime_error("Invalid number: "+s);
    return v;
}
Options parse(int argc,char** argv) {
    if (argc<2) throw runtime_error("Expected channel IQ input. See --help.");
    Options o; o.input=argv[1];
    int first=2;
    if (o.input=="--rtl") {
        if (argc<3) throw runtime_error("--rtl needs a device index");
        o.live.emplace();
        o.live->index=integer(argv[2],0,65535);
        o.raw_rate=256000;
        first=3;
    }
    for (int i=first;i<argc;++i) {
        string opt=argv[i];
        if (opt=="--rrc-bypass") { o.matched=false; continue; }
        if (++i==argc) throw runtime_error("Missing value for "+opt);
        string value=argv[i];
        if (opt=="--channel-hz" && o.live) o.live->channel=integer(value,1,2000000000);
        else if (opt=="--ppm" && o.live) o.live->ppm=integer(value,-100000,100000);
        else if (opt=="--gain-db" && o.live) {
            size_t end=0;
            double gain=stod(value,&end);
            if (!std::isfinite(gain) || end!=value.size() || gain< -10 || gain>100)
                throw runtime_error("Invalid RF gain");
            o.live->gain_tenths=std::lround(gain*10);
        }
        else if (opt=="--if-gain-db" && o.live) o.live->if_db=integer(value,3,56);
        else if (opt=="--seconds" && o.live) o.seconds=integer(value,1,86400);
        else if (opt=="--record-iq" && o.live) o.capture=value;
        else if (opt=="--slot") o.slot=integer(value,0,2);
        else if (opt=="--raw-rate") o.raw_rate=integer(value,256000,1024000);
        else if (opt=="--tuner-offset") o.tuner_offset=integer(value,-512000,512000);
        else if (opt=="--channel-bw") o.channel_bw=integer(value,6000,16000);
        else if (opt=="--raw-format") o.raw_format=value;
        else if (opt=="--wav") o.wav=value;
        else if (opt=="--spectrum") o.spectrum=value;
        else if (opt=="--wide-iq") o.wide_iq=value;
        else if (opt=="--measurements") o.measurements=value;
        else if (opt=="--slot-states") o.states=value;
        else if (opt=="--events") o.events=value;
        else if (opt=="--checkpoints") o.checkpoints=value;
        else if (opt=="--block-size") {
            istringstream in(value); string item; o.blocks.clear();
            while (getline(in,item,',')) o.blocks.push_back(integer(item,1,1048576));
            if (o.blocks.empty() || value.back()==',') throw runtime_error("Empty block size");
        } else throw runtime_error("Unknown option: "+opt);
    }
    if (o.events.empty()) throw runtime_error("--events is required");
    if (!o.wide_iq.empty() && o.spectrum.empty()) throw runtime_error("--wide-iq requires --spectrum DIR");
    if (o.raw_rate && o.raw_rate!=256000 && o.raw_rate!=1024000)
        throw runtime_error("Supported raw rates: 256000, 1024000");
    if (!o.raw_rate && (o.tuner_offset || o.channel_bw || !o.raw_format.empty()))
        throw runtime_error("Raw input options require --raw-rate");
    if (o.raw_rate && !o.wide_iq.empty()) throw runtime_error("Raw input provides both branches");
    if (!o.raw_format.empty() && o.raw_format!="cf32" && o.raw_format!="cu8")
        throw runtime_error("Expected raw format cf32 or cu8");
    if (o.live) {
        if (!o.live->channel) throw runtime_error("--rtl requires --channel-hz");
        if (!o.raw_format.empty() && o.raw_format!="cu8") throw runtime_error("RTL input is cu8");
        o.raw_format="cu8";
    }
    if (o.raw_rate) o.tuner_offset=o.tuner_offset.value_or(o.raw_rate==256000 ? 96000 : 100000);
    if (o.live) {o.live->rate=o.raw_rate; o.live->offset=*o.tuner_offset;}
    return o;
}
void wav_header(OutputFile& file,uint32_t bytes) {
    if (fseek(file.stream,0,SEEK_SET)) throw runtime_error("Cannot seek WAV");
    uint32_t riff=bytes+36,fmt=16,rate=8000,byte_rate=16000;
    uint16_t pcm=1,mono=1,align=2,bits=16;
    file.write("RIFF",4); file.write(&riff,4); file.write("WAVEfmt ",8); file.write(&fmt,4);
    file.write(&pcm,2); file.write(&mono,2); file.write(&rate,4); file.write(&byte_rate,4);
    file.write(&align,2); file.write(&bits,2); file.write("data",4); file.write(&bytes,4);
}
// Export a snapshot with the same frequency and time orientation as the live panels.
void export_spectrum(const dmr::Spectrum& spec,bool wide,OutputFile& curve,OutputFile& image,OutputFile& meta) {
    string columns="frequency_hz,psd_dbfs_hz\n";
    curve.write(columns.data(),columns.size());
    for (int i=0;spec.last_spectrum_end && i<spec.bins;++i) {
        double f=spec.frequency(i);
        if (std::abs(f)<=12500 && fprintf(curve.stream,"%.9g,%.9g\n",f,spec.dbfs_hz[i])<0)
            throw runtime_error("PSD write failed");
    }
    string header="P6\n512 235\n255\n";
    image.write(header.data(),header.size());
    auto palette=spec.palette();
    array<unsigned char,3*dmr::Spectrum::width> line{};
    for (int age=0;age<spec.history;++age) {
        const auto* row=static_cast<uint64_t>(age)<spec.rows ? &spec.row_by_age(age) : nullptr;
        for (int x=0;x<spec.width;++x) {
            const auto& rgb=palette[row ? (*row)[x] : 0];
            copy(rgb.begin(),rgb.end(),line.begin()+3*x);
        }
        image.write(line.data(),line.size());
    }
    ostringstream info;
    info.precision(12);
    info<<"profile="<<(wide ? "wideband" : "channel_filtered")<<"\nframes="<<spec.frames
        <<"\nactive_frames="<<spec.active<<"\nlast_spectrum_end_48k="<<spec.last_spectrum_end
        <<"\nwaterfall_rows_total="<<spec.rows<<"\nlast_waterfall_end_48k="<<4096*spec.rows<<"\n";
    if (spec.metrics) {
        const auto& m=*spec.metrics;
        info<<"obw99_hz="<<m.obw<<"\nacp_lower_dbc="<<m.lower_acp<<"\nacp_upper_dbc="<<m.upper_acp
            <<"\nout_of_channel_dbc="<<m.out_of_channel<<"\nnoise_floor_dbfs_hz="<<m.noise
            <<"\nchannel_power_dbfs="<<m.channel<<"\nfloor_limited="<<m.floor_limited<<"\n";
    }
    const auto str=info.str(); meta.write(str.data(),str.size());
}
void replay(const Options& o) {
    static_assert(sizeof(float)==4 && numeric_limits<float>::is_iec559);
    uint16_t one=1;
    if (*reinterpret_cast<const unsigned char*>(&one)!=1) throw runtime_error("Little-endian host required");
    ifstream in;
    if (!o.live) {
        in.open(o.input,ios::binary);
        if (!in) throw runtime_error("Cannot open IQ: "+o.input.string());
    }
    unique_ptr<void,decltype(&dmr_voice_destroy)> voice(dmr_voice_create(!o.wav.empty()),dmr_voice_destroy);
    if (!voice) throw bad_alloc();
    dmr_voice_select(voice.get(),o.slot);
    unique_ptr<OutputFile> wav;
    if (!o.wav.empty()) {
        if (!dmr_voice_has_audio(voice.get()))
            throw runtime_error("WAV export requires a compatible audio decoder plugin. Omit --wav to analyze without audio.");
        wav=make_unique<OutputFile>(o.wav);
        wav_header(*wav,0);
    }
    OutputFile events(o.events);
    optional<dmr::RawFrontend> raw;
    if (o.raw_rate) raw.emplace(o.raw_rate,*o.tuner_offset,
                                o.channel_bw.value_or(12000));
    ifstream wide;
    unique_ptr<dmr::Spectrum> spectrum;
    unique_ptr<OutputFile> curve,waterfall,spectral_info;
    dmr::IQResampler channel_resampler,wide_resampler;
    vector<dmr::IQ> channel48,wide48;
    if (!o.spectrum.empty()) {
        if (!o.wide_iq.empty()) {
            wide.open(o.wide_iq,ios::binary);
            if (!wide) throw runtime_error("Cannot open wideband IQ");
        }
        fs::create_directories(o.spectrum);
        spectrum=make_unique<dmr::Spectrum>(raw.has_value() || wide.is_open());
        curve=make_unique<OutputFile>(o.spectrum/"spectrum.csv");
        waterfall=make_unique<OutputFile>(o.spectrum/"waterfall.ppm");
        spectral_info=make_unique<OutputFile>(o.spectrum/"spectrum.txt");
    }
    dmr::Modulation modulation;
    unique_ptr<OutputFile> quality,histogram,eye;
    if (!o.measurements.empty()) {
        fs::create_directories(o.measurements);
        quality=make_unique<OutputFile>(o.measurements/"modulation.csv");
        histogram=make_unique<OutputFile>(o.measurements/"histogram.u32");
        eye=make_unique<OutputFile>(o.measurements/"eye.u32");
        string columns="symbols,valid,offset_hz,inner_hz,outer_hz,rms_hz,rms_over_inner,display_center_hz\n";
        quality->write(columns.data(),columns.size());
    }
    dmr::SlotState slot_state;
    unique_ptr<OutputFile> states;
    if (!o.states.empty()) {
        states=make_unique<OutputFile>(o.states);
        string columns="sample_48k,ts1_state,ts1_tg,ts1_source,ts2_state,ts2_tg,ts2_source,"
                       "ts1_destination_type,ts1_destination,ts2_destination_type,ts2_destination\n";
        states->write(columns.data(),columns.size());
    }
    string previous;
    auto record = [&](int64_t sample) {
        if (!states) return;
        string fields;
        const auto rows=slot_state.snapshot(sample);
        for (const auto& row:rows) {
            fields+=","; fields+=dmr::label(row.state);
            for (auto id:{row.tg,row.source}) {
                fields+=",";
                if (id) fields+=to_string(*id);
            }
        }
        for (const auto& row:rows) {
            if (row.destination) {
                fields+=row.destination->kind==dmr::DestinationKind::group ? ",group," : ",individual,";
                fields+=to_string(row.destination->id);
            } else {
                fields+=",,";
            }
        }
        if (fields!=previous) {
            string line=to_string(sample)+fields+"\n";
            states->write(line.data(),line.size());
            previous=fields;
        }
    };
    vector<unique_ptr<OutputFile>> dumps;
    if (!o.checkpoints.empty()) {
        fs::create_directories(o.checkpoints);
        for (auto name:{"fm64_hz","fm48_hz","rrc48_hz","aligned48_power","symbols_hz"})
            dumps.emplace_back(make_unique<OutputFile>(o.checkpoints/(string(name)+".f32")));
    }
    if (!dumps.empty() && raw)
        for (auto name:{"channel64.cf32","wide64.cf32"})
            dumps.emplace_back(make_unique<OutputFile>(o.checkpoints/name));
    string header="sample_48k,slot,pattern\n"; events.write(header.data(),header.size());
    dmr::ChannelFrontend frontend(o.matched);
    dmr::ChannelBlock block;
    dmr::Analyzer timing; dmr::Output output;
    size_t max_block=*max_element(o.blocks.begin(),o.blocks.end());
    vector<float> iq(2*max_block),channel64,wide64;
    const bool cu8=o.raw_format=="cu8";
    const int pair_bytes=cu8 ? 2 : 8;
    vector<unsigned char> rtl(cu8 ? 2*max_block : 0);
    vector<float> wide_raw(wide.is_open() ? 2*max_block : 0);
    vector<int16_t> audio(wav ? (max_block+5)/6+1 : 0);
    uint64_t samples=0,pcm=0,syncs=0,eyes=0,symbols=0,slots=0;
    unique_ptr<OutputFile> capture,capture_info;
    if (!o.capture.empty()) {
        capture=make_unique<OutputFile>(o.capture);
        capture_info=make_unique<OutputFile>(o.capture.string()+".txt");
    }
    unique_ptr<dmr::RtlInput> receiver;
    if (o.live) {
        std::signal(SIGINT,interrupt_live); std::signal(SIGTERM,interrupt_live);
        receiver=make_unique<dmr::RtlInput>(*o.live);
    }
    if (capture_info) {
        const auto gain=receiver->applied_gains();
        ostringstream info;
        info<<"format=cu8\nsample_rate="<<o.raw_rate<<"\nchannel_hz="<<o.live->channel
            <<"\ntuner_hz="<<int64_t(o.live->channel)+*o.tuner_offset
            <<"\nfrequency_correction_ppm="<<o.live->ppm<<"\ntuner_offset_hz="<<*o.tuner_offset<<"\nchannel_bw_hz="<<o.channel_bw.value_or(12000)
            <<"\nrf_gain_db="<<gain.rf_tenths.value()/10.<<'\n';
        if (gain.if_db) info<<"if_gain_db="<<*gain.if_db<<'\n';
        info<<"replay_options=--raw-format cu8 --raw-rate "<<o.raw_rate<<" --tuner-offset "
            <<*o.tuner_offset<<" --channel-bw "<<o.channel_bw.value_or(12000)<<"\n";
        auto text=info.str(); capture_info->write(text.data(),text.size()); capture_info->close();
    }
    uint64_t live_pairs=0,limit=uint64_t(o.seconds)*o.raw_rate;
    double dsp_total=0;
    string rx_error;
    for (size_t index=0;;index=(index+1)%o.blocks.size()) {
        streamsize bytes;
        if (receiver) {
            if (interrupted || (limit && live_pairs>=limit)) break;
            size_t requested=o.blocks[index];
            if (limit) requested=min<uint64_t>(requested,limit-live_pairs);
            try {bytes=receiver->read(rtl.data(),requested*2);}
            catch (const runtime_error& e) {rx_error=e.what(); break;}
            if (!bytes) continue;
            live_pairs+=bytes/2;
            if (capture) capture->write(rtl.data(),bytes);
        } else {
            in.read(cu8 ? reinterpret_cast<char*>(rtl.data()) : reinterpret_cast<char*>(iq.data()),pair_bytes*o.blocks[index]);
            bytes=in.gcount();
            if (in.bad() || (in.fail() && !in.eof())) throw runtime_error("IQ read failure");
        }
        auto started=receiver ? chrono::steady_clock::now() : chrono::steady_clock::time_point{};
        if (bytes%pair_bytes) throw runtime_error("Truncated IQ pair");
        if (!bytes) break;
        size_t pairs=bytes/pair_bytes;
        if (cu8) {
            for (size_t k=0;k<pairs*2;++k) iq[k]=(rtl[k]-127.5f)/128.f;
        }
        const float* channel=iq.data();
        if (raw) {
            raw->process(iq.data(),pairs,channel64,(spectrum || !dumps.empty()) ? &wide64 : nullptr);
            pairs=channel64.size()/2;
            channel=channel64.data();
            if (!dumps.empty()) {
                dumps[5]->write(channel,channel64.size()*sizeof(float));
                dumps[6]->write(wide64.data(),wide64.size()*sizeof(float));
            }
        }
        if (spectrum) {
            channel_resampler.process(channel,pairs,channel48);
            if (raw) wide_resampler.process(wide64.data(),pairs,wide48);
            if (wide.is_open()) {
                if (!wide.read(reinterpret_cast<char*>(wide_raw.data()),bytes))
                    throw runtime_error("Wideband IQ incomplete");
                wide_resampler.process(wide_raw.data(),bytes/8,wide48);
            }
            spectrum->process((raw || wide.is_open()) ? wide48.data() : channel48.data(),channel48.data(),channel48.size());
        }
        frontend.process(channel,pairs,block);
        timing.process(block.hz.data(),block.power.data(),block.hz.size(),output);
        syncs+=count_if(output.events.begin(),output.events.end(),[](const auto& e){return e.kind=="sync_accepted";});
        if (quality) {
            for (float hz:output.symbols) {
                if (!modulation.symbol(hz)) continue;
                const auto& m=modulation.reading();
                if (fprintf(quality->stream,"%llu,%d,%.10g,%.10g,%.10g,%.10g,%.10g,%.10g\n",
                    static_cast<unsigned long long>(m.symbols),int(m.valid),m.offset,m.inner,
                    m.outer(),m.rms,m.relative,m.display_center)<0) throw runtime_error("Measurement write failed");
            }
            for (const auto& frame:output.eyes) modulation.eye(frame);
        }
        symbols+=output.symbols.size(); eyes+=output.eyes.size(); samples+=block.hz.size();
        if (!dumps.empty()) {
            size_t i=0;
            for (auto* v:{&block.fm64,&block.fm48,&block.hz,&block.power,&output.symbols})
                dumps[i++]->write(v->data(),v->size()*sizeof(float));
        }
        int count=dmr_voice_process(voice.get(),block.hz.data(),static_cast<int>(block.hz.size()),
                                    wav ? audio.data() : nullptr);
        if (wav) {
            pcm+=count;
            if (pcm>(UINT32_MAX-36)/2) throw runtime_error("RIFF size limit reached");
            wav->write(audio.data(),count*2);
        }
        int n; auto* batch=dmr_voice_events(voice.get(),&n); slots+=n;
        for (int j=0;j<n;++j) {
            const auto& e=batch[j];
            slot_state.observe(e);
            record(e.sample);
            if (fprintf(events.stream,"%lld,%d,%d\n",static_cast<long long>(e.sample),e.slot,e.pattern)<0)
                throw runtime_error("Slot event write failed");
        }
        if (receiver) dsp_total+=chrono::duration<double>(chrono::steady_clock::now()-started).count();
    }
    if (receiver) {
        receiver->stop(); receiver->report();
        cerr<<"processed_pairs="<<live_pairs<<" dsp_seconds="<<dsp_total<<"\n";
    }
    if (capture) capture->close();
    if (wav) wav_header(*wav,static_cast<uint32_t>(pcm*2));
    if (spectrum) {
        if (wide.is_open() && (wide.peek()!=ifstream::traits_type::eof() || wide.bad()))
            throw runtime_error("Wideband IQ length or read error");
        export_spectrum(*spectrum,raw || wide.is_open(),*curve,*waterfall,*spectral_info);
        for (auto* f:{curve.get(),waterfall.get(),spectral_info.get()}) f->close();
    }
    record(static_cast<int64_t>(samples));
    if (states) states->close();
    if (quality) {
        static_assert(sizeof(unsigned)==4);
        const auto bins=modulation.histogram();
        const auto pixels=modulation.eye_density();
        histogram->write(bins.data(),sizeof(bins));
        eye->write(pixels.data(),pixels.size()*sizeof(unsigned));
        for (auto* f:{quality.get(),histogram.get(),eye.get()}) f->close();
    }
    if (wav) wav->close();
    events.close();
    for (auto& f:dumps) f->close();
    if (quality) quality->complete=histogram->complete=eye->complete=true;
    if (states) states->complete=true;
    if (spectrum) curve->complete=waterfall->complete=spectral_info->complete=true;
    if (capture) capture->complete=capture_info->complete=true;
    if (wav) wav->complete=true;
    events.complete=true;
    for (auto& f:dumps) f->complete=true;
    cout<<"samples48="<<samples<<" syncs="<<syncs<<" symbols="<<symbols<<" eyes="<<eyes
        <<" slot_events="<<slots<<" voice_bursts="<<dmr_voice_bursts(voice.get())<<" pcm="<<pcm<<"\n";
    if (!rx_error.empty()) throw runtime_error(rx_error);
}
int main(int argc,char** argv) {
    if (argc==2 && string(argv[1])=="--help") {
        cout<<"dmr_replay --list-devices\ndmr_replay --rtl INDEX --channel-hz HZ --events OUT.csv [--wav OUT.wav] [--seconds N] [--ppm N] [--gain-db DB] [--if-gain-db DB] [--record-iq OUT.cu8] [raw and analysis options]\n";
        cout<<"dmr_replay CHANNEL.cf32 --events OUT.csv [--wav OUT.wav] [--slot 0|1|2] "
              "[--block-size N[,M,...]] [--raw-rate 256000|1024000 [--raw-format cf32|cu8] [--tuner-offset Hz] [--channel-bw Hz]] [--rrc-bypass] [--spectrum DIR [--wide-iq WIDE.cf32]] [--measurements DIR] [--slot-states OUT.csv] [--checkpoints DIR]\n";
        return 0;
    }
    try {
        if (argc==2 && string(argv[1])=="--list-devices") dmr::RtlInput::list();
        else replay(parse(argc,argv));
    }
    catch (const exception& e) { cerr<<e.what()<<'\n'; return 1; }
}
