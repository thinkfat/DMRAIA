"""Independent NumPy IQ conversion and M12.5 spectral oracle from the Etappe 1 archive."""
import sys
import numpy as np


def compare(folder, reference, capture):
    archive=reference/"dmr_12_5_native.zip"
    sys.path.insert(0,str(archive)+"/dmr_native")
    from dmr_spectrum_core import SpectrumEngine
    with np.load(reference/"results/golden/frontend.npz") as g:
        taps=g["resampler_taps"]
    iq=np.fromfile(capture,"<c8")
    windows=np.lib.stride_tricks.sliding_window_view(iq[:-1],44)
    parts=[np.einsum("ij,j->i",windows[p::4],taps[p::3][::-1]) for p in range(3)]
    stream=np.empty(sum(map(len,parts)),np.complex64)
    for p,v in enumerate(parts): stream[p::3]=v
    engine=SpectrumEngine(threshold_db=-75)
    rows=[]
    measurement=engine.process(stream,waterfall_row=rows.append)
    f=measurement["frequencies_hz"]
    visible=np.abs(f)<=12500
    curve=np.loadtxt(folder/"spectrum.csv",delimiter=",",skiprows=1)
    np.testing.assert_allclose(curve[:,0],f[visible],rtol=0,atol=.0001)
    np.testing.assert_allclose(curve[:,1],measurement["psd_dbfs_hz"][visible],rtol=0,atol=.003)
    meta=dict(line.split("=") for line in (folder/"spectrum.txt").read_text().splitlines())
    assert meta["profile"]=="channel_filtered" and "acp_lower_dbc" not in meta
    assert int(meta["frames"])==engine.total_frames and int(meta["active_frames"])==engine.active_frames
    assert int(meta["waterfall_rows_total"])==len(rows)
    stops=np.array([[9,16,30],[26,42,107],[14,107,150],[224,74,95],[255,157,77],[255,248,222]])/255
    linear=np.where(stops<=.04045,stops/12.92,((stops+.055)/1.055)**2.4)
    mixed=np.stack([np.interp(np.linspace(0,1,256)**.6,np.linspace(0,1,6),c) for c in linear.T],axis=1)
    palette=np.rint(255*np.where(mixed<=.0031308,12.92*mixed,1.055*mixed**(1/2.4)-.055)).astype("u1")
    expected=np.zeros((235,512),dtype="u1")
    recent=rows[-235:][::-1]
    expected[:len(recent)]=recent
    data=(folder/"waterfall.ppm").read_bytes()
    header=b"P6\n512 235\n255\n"
    assert data.startswith(header)
    pixels=np.frombuffer(data[len(header):],"u1").reshape(235,512,3)
    # Float32 resampling may move a pixel by one palette index at a rounding boundary.
    delta=np.any(pixels!=palette[expected],axis=2)
    assert delta.sum()<10
    for index in zip(*np.where(delta)):
        v=int(expected[index])
        assert any(np.array_equal(pixels[index],palette[j]) for j in [max(0,v-1),min(255,v+1)])


def test_wide_cli(binary, folder, with_audio):
    import subprocess
    folder.mkdir()
    t=np.arange(32768)/64000
    def tone(hz): return np.exp(2j*np.pi*t*hz)
    channel=.125*tone(1500)
    source=channel+.0125*tone(12656.25)+.00125*tone(-12656.25)
    channel.astype("<c8").tofile(folder/"ch")
    source.astype("<c8").tofile(folder/"wide")
    cmd=[binary,folder/"ch","--wide-iq",folder/"wide","--spectrum",folder/"spec",
         "--events",folder/"events","--block-size","1,1023,17"]
    if with_audio:
        cmd.extend(["--wav",folder/"a.wav"])
    subprocess.run(cmd,check=True,capture_output=True)
    info=dict(line.split("=") for line in (folder/"spec/spectrum.txt").read_text().splitlines())
    assert info["profile"]=="wideband" and float(info["obw99_hz"])>0
    assert abs(float(info["acp_upper_dbc"])+20)<.05 and abs(float(info["acp_lower_dbc"])+40)<.05
    assert abs(float(info["channel_power_dbfs"])-20*np.log10(.125))<.05
    for name in ["spec/spectrum.txt","spec/spectrum.csv","spec/waterfall.ppm","events"] + (["a.wav"] if with_audio else []):
        (folder/name).unlink()
    with (folder/"wide").open("ab") as f: f.write(b"x")
    assert subprocess.run(cmd,capture_output=True).returncode
    assert not (folder/"a.wav").exists() and not list((folder/"spec").iterdir())
