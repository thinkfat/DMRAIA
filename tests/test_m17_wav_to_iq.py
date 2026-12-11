import ctypes.util
import hashlib
import tempfile
import unittest
from pathlib import Path

import numpy as np
from scipy.io import wavfile

from tools import m17_wav_to_iq as m17


class TestM17Fixture(unittest.TestCase):
    def test_voice_frame_vectors(self):
        # CC0 m17-conformance v0.1.0, tx/encode/voice-{1-frame,12-frames}.
        # Digests cover the complete signed int8 symbol sequences.
        lsf = m17.voice_lsf("N0CALL", "M17-M17 C")
        expected_lsf = "1202bccecaed00004b13d106000500000000000000000000000000009212"
        self.assertEqual(lsf.hex(), expected_lsf)
        vectors = {
            1: "222ae126e5335d51f49c67e25993c294f1f37880cc47ab8e776717d88659c586",
            12: "e18d783786546e7b3f8a0652e53a80d5880e00f50b2708782126060632a559ec",
        }
        for count, expected in vectors.items():
            payloads = [
                bytes(range(16 * i, 16 * (i + 1))) for i in range(count)
            ]
            symbols = m17.transmission_symbols(lsf, payloads)
            self.assertEqual(symbols.size, (3 + count) * 192)
            self.assertEqual(hashlib.sha256(symbols).hexdigest(), expected)

    def test_rrc_gain(self):
        taps = m17.rrc_taps()
        self.assertEqual(taps.size, 81)
        self.assertAlmostEqual(np.dot(taps, taps), 10)
        self.assertAlmostEqual(taps[40], 1.136689976833, places=11)
        calibration = np.tile([3, 3, -3, -3], 40)
        deviation = m17.shaped_deviation(calibration)[100:-100]
        self.assertLess(abs(np.max(deviation) / (2400 * np.sqrt(2)) - 1), .05)

    def test_baseband_file_with_offset_and_seeded_noise(self):
        with tempfile.TemporaryDirectory() as folder:
            wav = Path(folder) / "baseband.wav"
            out = Path(folder) / "baseband.cf32"
            wavfile.write(wav, 24000, np.full(1200, 0.125, dtype=np.float32))
            args = m17.parser().parse_args([
                str(wav), str(out), "--mode", "baseband",
                "--hz-per-full-scale", "8000", "--offset-hz", "250",
                "--padding-ms", "0",
            ])
            iq, meta = m17.generate(args)
            products = iq[201:2201] * np.conj(iq[200:2200])
            hz = np.angle(products) * 48000 / (2 * np.pi)
            np.testing.assert_allclose(hz, 1250, atol=1)
            self.assertAlmostEqual(float(np.mean(hz)), 1250, places=2)
            self.assertEqual(iq.size, 2400)
            self.assertEqual(meta["sample_rate"], 48000)
            args.noise_dbfs = -60
            noisy, info = m17.generate(args)
            self.assertNotEqual(noisy.tobytes(), iq.tobytes())
            self.assertEqual(m17.generate(args)[0].tobytes(), noisy.tobytes())
            m17.write_fixture(out, noisy, info)
            self.assertEqual(out.read_bytes(), noisy.tobytes())
            self.assertIn(f"iq_sha256={info['iq_sha256']}\n",
                          out.with_suffix(".cf32.txt").read_text())
            with self.assertRaises(FileExistsError):
                m17.write_fixture(out, noisy, info)
            self.assertEqual(out.read_bytes(), noisy.tobytes())

    @unittest.skipUnless(ctypes.util.find_library("codec2"), "libcodec2 absent")
    def test_voice_wav(self):
        with tempfile.TemporaryDirectory() as folder:
            wav = Path(folder) / "speech.wav"
            pcm = np.rint(4000 * np.sin(np.arange(1601) * np.pi / 12))
            wavfile.write(wav, 16000, pcm.astype(np.int16))
            args = m17.parser().parse_args([
                str(wav), str(wav.with_suffix(".cf32")), "--source", "N0CALL",
            ])
            iq, meta = m17.generate(args)
            self.assertEqual(meta["stream_frames"], 3)
            self.assertEqual(meta["destination"], "@ALL")
            self.assertEqual(iq.size, 6 * 1920 + 71 + 4800)
            self.assertTrue(np.all(iq[:2400] == 0))
            self.assertTrue(np.all(iq[-2400:] == 0))


if __name__ == "__main__":
    unittest.main()
