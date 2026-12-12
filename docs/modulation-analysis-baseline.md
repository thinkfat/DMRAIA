# M0 · Architekturprüfung und Replay-Baseline

## Bezugsstand und Umfang

Geprüft wurde `dev_v2` bei `0a1eed06cb26894619c6f49103986095e28c6193`
(`v1.1.1`) gegen den lokalen Entwicklungsplan Version 1.1
(SHA-256 `a3df215ae626a60ba20cb65bfe7e71303c81085ca0cd61d2ca9c4072ea2cbebe`).
Der Text des Plans und die vorhandenen Mitschnitte waren bereits
unversioniert. Auf den übergeordneten Pfaden und im Checkout wurde keine
`AGENTS.md` oder `AGENTS.override.md` gefunden. Build, Tests und Audit
folgen [README](../README.md), [Receiver.md](../Receiver.md), den beiden
Buildsystemen und [CodingStyle.md](../CodingStyle.md). Zur Auditzeit
meldet die GUI weiterhin 1.1.0, ebenso die macOS-Bundle-Version im
CMake-Quelltext. Für die Baseline ist der Commit maßgeblich.

## Verifizierter Datenfluss

| Stufe | Tatsächlicher Pfad und Vertrag |
| --- | --- |
| Quelle | `RtlInput` liefert asynchron ganzzahlige CU8-IQ-Paare per USB-Ring mit 524.288 Paaren. Replay liest interleaved little-endian CF32 oder Raw-CU8. CU8 wird mit `(v−127.5)/128` normiert. Raw-Raten 225.001–300.000 oder 900.001–3.200.000 S/s. |
| Kanalaufbereitung | `RawFrontend(int rate, int offset_hz, int bandwidth_hz = 12000)`, `process(const float*, std::size_t, std::vector<float>&, std::vector<float>* wide = nullptr)`. Der positive Offset ist Tuner minus Kanalmitte. Der Mischer verwendet die positive Phasendrehung, um den negativ liegenden Nutzkanal auf DC abzubilden. Zwei zeitgleiche 64-kS/s-Ausgänge. `Session::receive()` und `dmr_replay` rufen die Stufe auf. `set_bandwidth(int)` ersetzt Narrow-Taps und Phasenbank. |
| Direktes Channel-IQ | DMR und M17 akzeptieren zentriertes 64-kS/s-CF32. M17 kann zusätzlich zentriertes natives 48-kS/s-CF32 direkt verarbeiten. Direkte 48 kS/s umgehen beide 64→48-Resampler. Die vorhandene Narrow-Bandbreite der Aufnahme lässt sich hier nicht nachträglich aus der RX-Bandbreiteneinstellung ableiten. |
| FM und Leistung | `ChannelFrontend(ReceiveFilter filter = ReceiveFilter::rrc, int input_rate = 64000)`, `process(const float*, std::size_t, ChannelBlock&)`. Aufrufer sind GUI-Channel-Worker und CLI. `fm64` enthält den Diskriminator bei 64 kS/s und ist am nativen 48-kS/s-Eingang leer. `fm48` ist der 48-kS/s-Abgriff vor RX-Pulsfilterung. `hz` ist die RX-gefilterte oder umgangene FM-Folge in Hz, `power` ist dazu ausgerichtete lineare IQ-Leistung. In jedem Block werden die Ausgabefelder ersetzt, der Empfängerzustand läuft weiter. |
| RF-Spektrum | Die FFT arbeitet auf komplexem IQ. Die parallele `IQResampler`-Stufe konvertiert Narrow und gegebenenfalls Wide 3:4 auf 48 kS/s. Wide liefert die Spektraldaten, Narrow entscheidet über die Leistungsfreigabe. Ohne Wide dient Narrow für beides. Dieser Pfad enthält weder den FM-Diskriminator noch das RX-Pulsfilter. |
| DMR | `Analyzer::process(hz, power, count, Output&)` liefert Messsymbole, Eye-Fenster und interne Timingereignisse. `dmr_voice_process` empfängt dieselbe kontinuierliche gefilterte Frequenzfolge und hat einen eigenen Sync-/Burst-, Timeslot- und Audio-Pfad. |
| M17 | `M17Receiver::process(hz, power, count, events, M17Samples*, threshold_dbfs, voice*)` liefert Link-Ereignisse und optional Messproben und Sprachframes. `M17Status` stellt Sync, LSF/LICH, CRC, Stream/Packet, PRBS9 und Frameverluste bereit. Der gemeinsame Messcode bekommt physikalisch orientierte Hz-Werte. Der Decoder verwendet parallel `(Hz−offset)/scale`, mit Vorzeichen für invertierte Polarität. |
| Bereitstellung | `dmr_core` ist Qt-unabhängig. Die GUI verbindet `dmr-usb` (nur Live), `dmr-rf`, `dmr-channel`, `dmr-timing`, `dmr-voice` und `dmr-plots`. M17 nutzt den Timing-Worker auch für seine Dekodierung und übergibt den Snapshot direkt an den Plot-Worker. Geordnete DSP-Queues puffern je bis zu vier Blöcke mit Rückstau. Der Plot-Worker kann einen alten wartenden Snapshot ersetzen und verarbeitet den letzten Snapshot vor dem Replay-Ende. CLI-Dateireplay ist ungepaced und einthreadig. |

Implementierungen für spätere Milestones sind
[RawFrontend](../src/raw_frontend.cpp), [ChannelFrontend](../src/frontend.cpp),
[DMR-Timing](../native/analyzer.cpp), [DMR-Burstdecoder](../native/voice/decoder.cpp),
[M17Receiver](../src/m17_receiver.cpp), [Spectrum](../src/spectrum.cpp) und
[Session/DisplayFrame](../gui/session.hpp). PCM bleibt hinter der
[C-Plugin-ABI](../include/dmr/audio_decoder_plugin.h), bei 8 kHz, signed
16 Bit. Die DMR-CLI schreibt Mono der Auswahl, M17 Stereo mit gleichem
Signal links und rechts. Im Checkout existiert `Protocol {dmr, m17}`,
aber noch kein gemeinsames strukturiertes Nominalprofil. Die Messdaten
und vorhandenen Protokollkonstanten können dafür später verwendet werden.

### Filter, Abtastachsen und Verzögerung

- Die DDC-FIRs sind unity-DC Hamming-Sinc. Narrow verwendet `cutoff =
  bandwidth/2` bei 2,5 kHz Übergangsparameter, Wide einen festen Cutoff
  von 21 kHz bei 4 kHz Übergangsparameter. Die Tapzahl ist
  `int(53*Fs/(22*transition)) | 1`. Beide Pfade werden auf die
  Narrow-Gruppenlaufzeit `D=(Nnarrow−1)/2` bezogen. Bei 256 kS/s sind
  es 247 bzw. 155 Taps und gemeinsam 123 Eingangssamples
  (480,469 µs). Ganzzahlige Decimation oder 32 Fractional-Delay-
  Intervalle mit linearer Interpolation zwischen Nachbarphasen erzeugen
  64 kS/s. Die Eingangsmitte des Ausgangsindex `j` ist näherungsweise
  `t = j/64000 − D/Fs_raw`. Vor dem Signalstart wird mit Nullen gefüllt.
- Numerische Auswertung derselben Hamming-Sinc-Taps bei 256 kS/s,
  Narrow-Einstellung 12 kHz, mit `scipy.signal.freqz(h, worN=262144,
  fs=256000)`, relativ zu DC. Frequenzen sind Beträge ab Kanalmitte.
  Tap-Erzeugung siehe [lowpass](../src/raw_frontend.cpp). Die Tabelle
  beschreibt den FIR, ohne die nachfolgende 64→48-Konvertierung.

  | Pfad | Erste −1-dB-Stelle | Erste −3-dB-Stelle | Weitere Stützstellen |
  | --- | ---: | ---: | --- |
  | Narrow | 5,093 kHz | 5,586 kHz | −0,41 dB bei 4,8 kHz, −6,01 dB bei 6 kHz, −54,86 dB bei 8 kHz |
  | Wide | 19,535 kHz | 20,333 kHz | −0,36 dB bei 19 kHz, −1,98 dB bei 20 kHz, −6,03 dB bei 21 kHz, −28,02 dB bei 23 kHz |

- Die FM-Stufe rechnet mit `Fs/(2π) · arg(z[n]·conj(z[n−1]))`
  und interpretiert die Phasendifferenz im Hauptwertbereich
  (`±Fs/2`). Die Zeitreferenz der Differenz liegt zwischen den beiden
  IQ-Samples bei `(n−½)/Fs`. Der Vorgänger startet mit Null, die erste
  Ausgabe ist numerisch null ohne Gültigkeitsmarkierung. Null- und
  Einschwingwerte sind für physikalische Messungen auszuschließen.
- Bei 64 kS/s entsteht `fm48[0]` bei Eingangsindex 44 aus den Indizes
  0–43. Die 132 Tabelleneinträge enthalten einen terminalen Nulltap, das
  symmetrische 131-Tap-Prototypzentrum liegt bei Index 65 auf der
  192-kHz-Polyphasenachse. Der klassische FIR-Zeitbezug von `fm48[m]`
  liegt deshalb bei `m/48000 + (64/3−½)/64000` relativ zum
  64-kS/s-IQ-Index null. Die IQ-Spektralachse teilt den Resampler, ohne
  den Halb-Sample-Abzug. Der Wert entsteht erst bei
  Eingangsindex `44 + floor(4m/3)`. Für `N` vollständige
  Eingangs-Paare zählt der Code alle `m ≥ 0` mit
  `44 + floor(4m/3) < N`, also `max(0,ceil(3*(N−44)/4))` Ausgaben.
  Es gibt kein Endpadding.
- Bei 48 kS/s nativ hat `fm48[m]` den Bezug `(m−½)/48000` und die
  Samplezahl bleibt erhalten. RX-RRC 0,2 (DMR), RC 0,5 und RX-RRC 0,5
  (M17) laufen danach als 101-Tap-FIRs mit 50 Samples Gruppenlaufzeit
  (1,041667 ms) und verzögern den Leistungspfad entsprechend. Bei
  Bypass entfällt diese Latenz. Für `hz[m]` die jeweilige
  `fm48`-Formel bei `m−50` bzw. `m` anwenden, davor gegebenenfalls
  DDC-Laufzeit berücksichtigen. CSV- und Checkpoint-Indizes sind
  Decoder-/Ausgabeindizes. Es wird keine dieser Latenzen im Export
  rückgerechnet.

### Symbole, Fit und Reset

- Beide Protokolle laufen mit 4800 Bd bzw. 10 FM-Samples pro Symbol.
  DMR-Nominalwerte ±648 und ±1944 Hz sind in
  [den DMR-Timing-Fixtures](../tests/test_core.cpp) nachgewiesen.
  [Der M17-WAV-Generator](../tools/m17_wav_to_iq.py) verwendet ±800
  und ±2400 Hz, TX-RRC 0,5, acht Symboldauern und normierten
  matched-filter gain. Das lokale Soll für M17 wurde zusätzlich mit
  den vorhandenen Conformance-Frames und der sauberen Messung unten
  geprüft. Für beide verwendet die Implementierung die Dibit-Reihenfolge
  `00→+1, 01→+3, 10→−1, 11→−3`. Physikalisch gemessene Frequenzen
  behalten ihre Polarität auch bei invertiertem M17-Empfang.
- DMR mittelt ausgerichtete Leistung in 10er-Gruppen und verwendet
  −75 dBFS mit 3 dB Hysterese, drei Gruppen zum Öffnen und zehn zum
  Schließen. Timing nutzt 96 aktive Symbole, entscheidet ungefähr alle
  24 Symbole neu und prüft Sync in 48-Symbol-Schritten. Der 24-Dibit-Sync,
  die Phasensuche mit variabler Phase und die schwache
  Sync-Fallback-Mittelung sind vom numerischen Hz-Abgriff zu
  unterscheiden. `Output::symbols` ist linear interpoliert mit der
  Phase relativ zum aktuellen 10er-Fenster. Ausgaben erfolgen bei
  Lock, gültigem Timing und ausreichender Leistung. Entscheidungspegel-
  Tracking ist standardmäßig aus und kann die Abtastphase nachführen.
  Es korrigiert die ausgegebenen Hz-Werte nicht durch Offset oder Gain.
  Etwa alle 48 gültig verarbeiteten Symbole liefert der Timing-Pfad
  ein ausgerichtetes 480-Sample-Eye-Fenster.
- M17 bezieht die Phase auf die acht Sync-Symbole, mit entsprechendem
  Preamble-Test für LSF/BERT und vorläufiger Stream-Akquisition
  ohne Preamble. Nach dem Scan im Sample-Raster dienen bis zu
  184 Payload-Entscheidungen pro Frame als Messwerte bei ausreichender
  Leistung. Frameperiodendauer ist 1920 Samples oder 40 ms,
  Nachsuche um den Soll-Sync ±4 Samples. Der Eye-Block wird in
  480er-Gruppen aus dem ausgerichteten Strom ab fünf Samples nach
  dem letzten Sync-Symbol gesammelt. Das Eye-Sammeln wird nicht
  zusätzlich pro Payload-Sample leistungsgesteuert. Für M17 sind
  184 Payloadwerte aufeinanderfolgender Frames durch acht fehlende
  Sync-Symbole getrennt. Das gilt auch bei fortbestehendem Lock.
- `bool Modulation::symbol(float deviation)` wird von der GUI
  für beide Protokolle und von der DMR-CLI bei `--measurements`
  aufgerufen. `ModulationReading` enthält kumulative `symbols`,
  `valid`, `offset`, `inner`, berechnetes `outer() = 3*inner`,
  `rms`, `relative`, `display_center` und optionale `ToneLevels`.
  Das Fenster enthält 256 Entscheidungen bei 64 Hop. Der 512er-Ring
  dient zusätzlich dem Histogramm mit 160 Bins. Das Eye speichert
  standardmäßig 200 Traces zu je zwei Symbolen, 20 Samples, und
  rendert ein 300×480-Zählerfeld.
- `fit_levels` startet aus den interpolierten 10-/90-Prozent-
  Quantilen. Bis zu fünf Iterationen klassifizieren relativ zum
  aktuellen Zentrum und Hub bei −2/0/+2 und passen
  `y = offset + step*q` für `q ∈ {−3,−1,+1,+3}` per kleinster
  Quadrate an. **Gewichtet wird pro Symbol**, dadurch bestimmen
  häufigere Level den Fit stärker. Gültig bei endlichen Eingangswerten,
  `200 < step < 1300` Hz, normalisierter MSE <0,5 und mindestens
  neun Entscheidungen je Level. RMS ist die Wurzel der mittleren
  quadrierten Abweichung vom symmetrischen Fit, relativ wird durch
  `inner` geteilt. Das ist keine direkte Messung gegen nominale
  ETSI-Level oder eine TX-Referenz. `ToneLevels::hz` ist ein
  separater adaptiver Vier-Mittelwert-Fit, bis zu fünf Iterationen
  aus den symmetrischen Schwellen, danach Mittelpunkt-Schwellen.
  Minimum neun je Cluster, bei einer zu kleinen Gruppe bleibt die
  letzte erfolgreiche Iteration erhalten. Asymmetrie ist
  `((μ−1−μ−3)−(μ+3−μ+1))/2` in Hz.
- `offset` ist der Fit-Offset. `ToneLevels::center_hz()` ist das
  arithmetische Mittel der vier Cluster und die Referenz für die
  Einzeltonwerte in der GUI-Tabelle. `display_center` ist ein
  geglätteter Anzeige-DC-Wert, zeitlich aus der Entscheidungssumme
  und 4800 Bd abgeleitet, mit 2 s Zeitkonstante bzw. 0,4 s bei
  Fehler über 350 Hz. Ein physikalischer Senderoffset erfordert
  eine Referenz bzw. Korrektur des SDR-Fehlers. GUI-Zahlen verwenden
  eine weitere Glättung mit 2 s Zeitkonstante, höchstens vier
  Aktualisierungen pro Sekunde. Plotmarker verwenden bis zu
  64 letzte angenommene Fits, und ungültige Fits können zuvor
  gemessene Zahlen halten.
- Der DMR-RF-Gate-Wechsel setzt die interne Timing-Akquisition
  zurück. Die gemeinsame GUI-/CLI-Modulation verwirft bei gewöhnlichen
  Pausen ihren Symbolring nicht. Rx-Filterwechsel in der GUI setzt
  Timing, Modulation und Messglättung neu auf. FIR-/Leistungshistorien
  im ChannelFrontend bleiben dabei vorgewärmt. Start/Stop und Retune
  bauen die Empfangsstufen neu auf. Neuinitialisierungen von RawFrontend
  bei Capture-Start oder kalibrierungsabhängigem Gain-Wechsel sind
  keine expliziten Segmentmarken im Symbolstrom. Es gibt keinen
  Replay-Seek. Die aktuell angenommene Reihenfolge ist daher keine
  Kontiguitätsgarantie.

**Messabgriff für M1** sind die in Hz gelieferten `Output::symbols`
und `M17Samples::symbols` an diesen Abtastpunkten für unbedingte
Levelstatistik unter festgehaltenem Receive-Filter und Gating. Sie
liefern keine Sender-Ground-Truth. Die Arrays enthalten weder
Sampleindizes/Fractions noch Qualitätsklassifizierung, Segment-ID
oder Slot. DMR-Timing-Ereignisse führen einen Sampleindex und Phase
für Ereignisse, keine fortlaufende Referenz je ausgegebenem Symbol.
Zeitgebundene Nachbarschaften und Slotkohorten benötigen M2.
Für die unabhängige FM-Analyse kann später der Narrow-Abgriff
`fm48` genutzt werden. Wide-IQ besitzt aktuell keinen FM-Abgriff.

### Weitere Messdefinitionen

| Fassung im Checkout | Semantik |
| --- | --- |
| DMR Sync-BER | Hard-Decision-Bitfehler auf bis zu 64 erkannten 48-Bit-Syncwörtern. Sync-Fallback durch lokale Mittelung fließt nicht ein. |
| DMR Channel SNR, Voice BER, Zeit | `10 log10((P_signal−P_noise)/P_noise)` aus Aktiv-/Idle-Leistungswerten. GUI hält den letzten gültigen SNR außerhalb der Messung. Voice BER basiert auf dem optionalen Plugin und 120 gemessenen Frames. Elapsed wird auf der 48-kS/s-Achse beim Übergang in Measuring gestartet und bei Ende gehalten, mit Snapshot-Auflösung. |
| M17 Sync-BER, BERT, Frameverluste | Bitfehler und Bits angenommener 16-Bit-Syncs, getrennt von PRBS9-BERT-Fehlern nach FEC und Sequenzsynchronisation. Gezählt werden fehlende 40-ms-Syncpositionen zwischen empfangenen Syncs, solange die Nachsuche aktiv ist. Nach drei aufeinanderfolgenden fehlenden Syncs endet Lock. Idle und offenes Dateiende sind keine bestätigten Frameverluste. |
| RF-PSD und Kanalpegel | FFT bei 48 kS/s, Default 4096 Bins, Hann, 50 % Überlappung. Dichte `|FFT|²/(Fs·Σw²)` in dBFS/Hz. Mittel aus bis zu 12 aktiven Fenster-PSDs, Aktualisierung alle zwei aktiven Fenster. Integral über −6,25 bis +6,25 kHz liefert Kanalpegel in dBFS. |
| Bandmetriken | Wide erforderlich. ACP für benachbarte 12,5-kHz-Bänder relativ zu Kanalleistung. Out-of-channel verwendet floorkorrigierte Leistung. Noise floor ist der Median aus ±20,5 bis ±22 kHz. OBW99 ist der 0,5–99,5-%-Bereich der kumulierten, floorbereinigten Leistung innerhalb ±10 kHz, mit separater Floor-Schätzung bei ±18,75–19,5 kHz und Residualrauschtest gegen das 1-%-Budget. Ungültige OBW99 ist intern NaN und erscheint in der GUI als fehlender Wert. |
| Wasserfall und Kalibrierung | 512 Spalten, 235 Zeilen, neues Bild nach zwei FFT-Hops auch im Idle. Default-Abstand 85,333 ms, letzte Zeilen neu unten. GUI-Farbband/Pegelpipette und optionaler OpenGL-3D-Wasserfall. Passender Kalibrierungs-Offset addiert dB auf dBFS bzw. dBFS/Hz für dBm bzw. dBm/Hz, der DSP-Trigger bleibt dBFS. |

## GUI, Konfiguration und Export

Die aktuelle GUI hat **ein** Fenster. Links zeichnet `Plots` Spectrum,
Waterfall, Eye und Histogram. Rechts liegen Reception mit Quellenwahl,
SDR/Gains/Bandbreite/Trigger, Start und Capture, Audio/Timeslot,
Reception Status bzw. Replay Information und Measurements. Protokoll,
Capture-Format und Filter befinden sich in **Reception**. Plotzentrierung
und 3D-Wasserfall liegen in **View**. **Audio** wählt das Ausgabegerät.
**Extras** enthält Kalibrierung und Konfigurationseditor. M17 blendet
DMR-Slot- und SNR-Zeilen aus und zeigt M17-Link, Frame-/Paketstatus,
Sync-/BERT-BER und Loss. Separate FM-/Transfer-Tabs sind erst im Plan.
Englische Quelltexte und [deutscher Qt-Katalog](../gui/i18n/dmr_analyzer_de.ts)
sind vorhanden.

| QSettings-Gruppe in `dmr-analyzer/receiver.ini` | Vorhandene Schlüssel und Defaults |
| --- | --- |
| `sdr` | `sample_rate` 256000, `tuner_offset_hz` 96000 falls gültig, sonst 80000, `frequency_correction_ppm` 0. Tuner-Offset und 24-kHz-Reserve müssen ins Eingangs-Nyquistintervall passen. |
| `display` | `update_interval_ms` 80 (20–1000), `noise_floor_dbfs_hz` −110, `spectrum_bandwidth_hz` 25000 (1000–48000), `spectrum_bins` 4096 (Zweierpotenzen 512–16384), `spectrum_window` `hann` (auch rectangular, hamming, blackman, blackman-harris), `deviation_half_range_hz` 4000, `histogram_max_count` 50, `eye_trace_count` 200 (1–2000). Optionale `power_calibration_offset_db`, `power_calibration_rf_gain_db`, `power_calibration_if_gain_db`. |
| `gui` | `source`, `file`, `frequency_mhz` (438,3125), `rx_bandwidth_hz` (12000), `threshold_dbfs` (−75), `rf_gain_db`, `if_gain_total_db` mit geräteabhängiger Migration, `timeslot`, `audio`, `audio_device`, `sdr_identity`, `sdr_label`, `receive_filter`, `m17_receive_filter`, älteres `rrc_bypass`, `tracking` (aus), `center` (an), `capture_format` (Raw), `power_calibration_reference_dbm`, `window_geometry`. Protokoll per Dateimetadaten oder Menü, Default DMR. |
| `power_calibration` | Automatische Pegelkorrekturen mit Geräteidentität, Rate, Kanal, Tuner-Offset, PPM, Bandbreite und Gain-Schlüssel. |

Siehe [ReceiverConfig](../gui/receiver_config.hpp), [Display-Defaults](../gui/display_config.hpp),
[Fenster und Menüs](../gui/window.hpp) und [Kalibrierung](../gui/power_calibration.cpp).
Ein absolutes `XDG_CONFIG_HOME` setzt den Basisordner, sonst
`QStandardPaths::GenericConfigLocation`. SDR- und Display-Settings sind
GUI-QSettings. Die aktuellen CLI-Exporte verwenden eigene Optionsdefaults
und lesen diese GUI-Datei nicht.

| Export | Aktuelles Format und Grenze |
| --- | --- |
| `--events FILE` | In beiden Modi Pflicht. DMR `sample_48k,slot,pattern` aus dem Burstdecoder, keine Timing-Ereignisfelder. M17 `sample_48k,frame,crc_ok,source,destination,type,offset_hz,correlation,inverted,lsf_hex` für LSF/LICH. Ungültige CRC lässt Identitätsfelder leer. Die M17-Zähler für Sync, BERT, Loss, Stream und Packet stehen zusätzlich in der CLI-Standardausgabe. |
| `--slot-states FILE` und `--measurements DIR` | Nur DMR. Zustandsänderungen, TG/Quell-ID und Zieltyp/ID je Slot. `modulation.csv` pro 64er Hop mit `symbols,valid,offset_hz,inner_hz,outer_hz,rms_hz,rms_over_inner,display_center_hz`. Bei ungültigem Fit sind gehaltene Werte über `valid=0` gekennzeichnet. Die Einzelclusterwerte sind aktuell GUI-/Core-Daten, keine CSV-Spalten. `histogram.u32` und `eye.u32` sind finale LE-uint32-Zähler (160 bzw. 300×480). |
| `--checkpoints DIR` | Nur DMR. LE-F32 `fm64_hz`, `fm48_hz`, `rrc48_hz`, `aligned48_power`, `symbols_hz`; jeweils Endung `.f32`. Der historische Name `rrc48_hz` bezeichnet den tatsächlichen gewählten Filterausgang auch bei RC oder Bypass. Bei Raw zusätzlich interleaved `channel64.cf32`, `wide64.cf32`. Kein Zeitindex je Symbol und kein allgemeines Metadaten-/JSON-Schema. |
| `--spectrum DIR [--wide-iq WIDE.cf32]` | Beide Protokolle. `spectrum.csv` (Hz und dBFS/Hz, ausgegebener Bereich ±12,5 kHz), `spectrum.txt` (Profil und Zähler, Kanalpegel und weitere Bandmetriken nur bei Wide), `waterfall.ppm` (P6, 8-Bit-RGB, neueste Zeile zuerst im Export). Separate Wide-Datei muss zu Channel-IQ zeit- und längensynchron sein. CLI nutzt standardmäßig 4096/Hann und in den Exports feste Defaultparameter. |
| `--wav FILE` und IQ-Capture | WAV wie oben, Plugin erforderlich. CLI-Live speichert Raw-CU8 per `--record-iq`. GUI-Live speichert Raw-CU8 oder Narrow-Channel-CF32 bei 64 kS/s. `.txt`-Sidecar mit Protokoll, Format, Rate, Kanal/Tuner, PPM, Offset, Bandbreite, Gains, Raw-Replayoptionen und gegebenenfalls ursprünglicher Rate. GUI übernimmt unterstützte Sidecar-Felder. CLI verlangt die Replay-Argumente explizit. |

Der Planbeispielaufruf in M4 benötigt zusätzlich `--events FILE`.
Die Beispiele und die exakten CLI-Optionen wurden gegen
[`src/main.cpp`](../src/main.cpp) und `dmr_replay --help` geprüft.
Das ungekürzte Hilfetranskript befindet sich lokal in
`build/m0-audit/logs/cli-help.txt`. Vorhandene Sidecars können den
Replay-Eingang beschreiben, enthalten aber z. B. weder feste
Aufnahmerevision noch Zeitachsenreferenz/Gruppenlaufzeit oder
Report-Schema. Die TXT-Sidecars des synthetischen M17-Generators
enthalten zusätzliche Parameter, Soll-LSF und Payload-/Dateihashes.

## Reproduzierbare Prüfungen

Linux x86_64 openSUSE Tumbleweed 20261101, Kernel 7.3.1, Intel Core
i7-1255U mit 12 logischen CPUs und AVX/AVX2, GCC 16.2.1, CMake 4.4.4,
GNU Make 4.4.1, Qt 6.12.0, Python 3.13.16 mit NumPy 2.5.3 und SciPy
1.18.1, Codec 2 1.2.0. CMake-Release verwendet `-O3 -DNDEBUG`.
GNU Make nutzt seine Default-Flags `-O2`. CMake aktiviert M17 und
bezieht libm17 c749bb4 statisch. GNU Make hat die DMR-CLI und Qt-GUI,
M17 ist dort ein Stub. FFT und Raw-FIR behalten ihren vorhandenen
x86-SIMD-Dispatch. Apple-Silicon-Neuläufe und die separaten
libm17-Upstream-Unit-Tests mit Unity sind `NOT RUN`.

Die lokal bereits vorhandenen Decoder wurden einzeln identifiziert.
mbelib-Plugin SHA-256
`8db21d7b93a3c68e9e377fb2f3bf41a3140c2bebde82b98e2042513d576a209c`.
Codec-2-Plugin SHA-256
`f40646bbeca18247b09fb6312adb41f883b17627db502b5f0fdc97b735725f0a`.
Zum Reproduzieren auf einem anderen Host können die bestehenden
Plugin-Buildskripte aus dem README verwendet werden. Die Baseline hat
keine Systempakete installiert. Für Linux-Befehle unten ist ein
**neues** Ausgabeverzeichnis vorgesehen.

```sh
set -e
out="$PWD/build/m0-reproduce"
mkdir -p "$out/logs" "$out/make-tree"
export DMR_AUDIO_DECODER_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/dmr-analyzer/decoders"
cmake -S . -B "$out/cmake" -DCMAKE_BUILD_TYPE=Release -DDMR_BUILD_GUI=ON \
  -DDMR_REFERENCE_DIR="$PWD/tests/reference" -DDMR_REFERENCE_AUDIO=ON
cmake --build "$out/cmake" --parallel 3
ctest --test-dir "$out/cmake" --output-on-failure --parallel 3 \
  --output-junit "$out/logs/ctest.xml"
git archive 0a1eed0 | tar -xf - -C "$out/make-tree"
make -C "$out/make-tree" -j2 test gui DMR_REFERENCE_DIR="$PWD/tests/reference" \
  DMR_REFERENCE_AUDIO=1
(cd tests/reference && sha256sum --check SHA256SUMS)
python3 -m unittest discover -s tests -p test_m17_wav_to_iq.py -v
python3 tests/test_m17_replay.py --audio "$out/cmake/dmr_replay"
```

Für Offline-Builds das unveränderte libm17-Tarball lokal bereitstellen,
seinen SHA-256
`1e39009d112dcfca486bd93a7023f06121a48d18f1b2068360cf017d5f0794d1`
prüfen, in ein neues Verzeichnis extrahieren und beim Configure
`-DFETCHCONTENT_SOURCE_DIR_DMR_LIBM17=/absoluter/pfad` ergänzen.
Der Audit verwendete diesen Weg. Der GNU-Make-Build verwendete eine
separate Auspackung des Git-Snapshots, um das vorhandene `build-make/`
des Benutzers zu bewahren.

| Prüfung | Ist |
| --- | --- |
| CMake Release + GUI, CTest mit DMR-Audioreferenz | Exit 0, 12/12. Unit-Tests, M17/DMR CLI und GUI offscreen, Kalibrierungstest mit USB-Fixture und PCM-Session inklusive. |
| GNU Make `test gui` mit Fixture und Audio | Exit 0. CLI und GUI gelinkt, Standalone- und Raw-Replay-Tests sowie DMR-Session und Referenz erfolgreich. |
| DMR-Golden-Dateien | Alle sechs SHA-256-Prüfungen erfolgreich. Direktes Channel-IQ ergab 949379 FM-Samples, 266 akzeptierte Syncs, 52560 Messsymbole, 1095 Eye-Blöcke und 322 Slot-Ereignisse. TS2 84 Voice-Bursts, TS1 stumm. 158229 PCM-Samples stimmen bitidentisch. RF-Rekonstruktion/USB-Fixture ebenfalls 84 TS2-Bursts. Die synthetische Überlauffixture prüft erwartete Fehlerbehandlung. |
| M17-Fälle | CLI/BERT mit falschem Sync, manipulierten PRBS9-Bits und fehlenden Frames. Geprüft sind auch invertierte Polarität, Raten 48/64 und Raw 256 kS/s, CRC, LICH und SMS. GUI-Replay offscreen und Codec-2-Direktvergleich für 3200 und 1600 bestanden. Die vier WAV-Generator-Tests bestanden. |
| Fragmentierung und Toleranzen | Bestehende Tests prüfen variable Blockgrößen, deterministische Events, Zustände, Histogramm/Eye, Spektrum und PCM. Die 0,03-Hz-Toleranz für FM, RX-FM und Symbole sowie 3×10⁻⁹ für ausgerichtete Leistung wurden nicht geändert. RF- und Spektraltoleranzen stehen in den [Referenztests](../tests/reference.py). |
| SIMD-Dispatch | `test_spectrum` mit AVX und erzwungenem Skalarpfad sowie `test_raw` mit AVX2 und erzwungenen Default-Clones, jeweils Exit 0. Breakpoints bestätigten die gewählten Pfade einschließlich beider Raw-FIR-Varianten. |
| Live-SDR, DB0FDA, visueller Desktop/macOS | `NOT RUN`. `--list-devices` Exit 0 mit „No RTL-SDR devices found“. Die nicht zugeordneten lokalen 438,3125-MHz-Dateien stammen laut Sidecar vom gleichen Kanal, identifizieren aber den Sender und das Screenshot-Intervall nicht. Keine neue visuelle Abnahme, kein lokaler macOS-Runner. |

Die Dispatch-Prüfung verwendete GDB am unveränderten Release-Binary.
Bei `test_spectrum` wurde nach `start` im Skalarfall die GCC-
Feature-Maske mit `set ((unsigned int*)&__cpu_model)[3] = 0` gelöscht.
`rbreak fft_scalar` bzw. `rbreak fft_avx` bestätigte die Auswahl;
danach Breakpoint deaktivieren und den Test fortsetzen. Bei
`test_raw` wurden im Default-Fall die zwei bereits aufgelösten
`R_X86_64_IRELATIVE`-Slots von `RawFrontend::filter` und
`filter_fractional` nach `start` auf die jeweiligen
`.default`-Adressen gesetzt. Auflösung mittels `readelf -rW` und
`nm -anC`. In diesem Build waren Slots/Adressen
`0x40a038→0x404e10` und `0x40a088→0x405250`. Adressen aus neuen
Binaries neu ermitteln. Je ein temporärer Breakpoint im ganzzahligen
und fraktionalen Clone bestätigt die Auswahl. Die normalen AVX2-
Adressen dieses Builds waren `0x405a20` und `0x405650`.
Die vier GDB-Protokolle liegen unter `build/m0-audit/logs/`.

### Fixtures und Messprotokoll

`prepare` wiederholt für DMR die unveränderte 19,779-s-Testaufnahme
bis zu exakt 60 s. Die Kopiergrenzen sind bekannte künstliche
Diskontinuitäten, diese Datei dient der Performance, nicht als
historische Symbolkohorte. Für M17 wiederholt der Harness die
versionierte 8-kHz-PCM-Datei bis 60 s und übergibt sie dem bestehenden
WAV-Generator. Das Standard-TX-Signal dauert einschließlich Preamble,
LSF, EOT, Filtertail und Padding 60,221479 s. Der übrige M17-Test
verwendet 350 Hz Offset, komplexes AWGN −50 dBFS und Seed 17.
Baseline-Signale, CSV, Rohdaten und Systemlogs bleiben unter
`build/m0-audit/`. Neuer Ideal-DMR-Pulsformer, Zweipunktmodell und
Fehlereinspeisung gehören zu den späteren gezielten Prüfungen.
Vorhandene synthetische DMR-Timing-/Level- und RF-Tests nutzen
[`test_core.cpp`](../tests/test_core.cpp),
[`test_modulation.cpp`](../tests/test_modulation.cpp) und
[`raw_reference.py`](../tests/raw_reference.py).

```sh
python3 tools/m0_replay_baseline.py prepare "$out/fixtures"
(cd "$out/fixtures" && sha256sum --check SHA256SUMS)
c++ -O3 -std=c++17 -Isrc -Inative tools/m0_symbol_probe.cpp \
  "$out/cmake/libdmr_core.a" "$out/cmake/_deps/dmr_libm17-build/libm17.a" \
  -lm -o "$out/m0_symbol_probe"
"$out/m0_symbol_probe" dmr tests/reference/inputs/dmr_voice_64ksps.cfile
"$out/m0_symbol_probe" dmr "$out/fixtures/dmr.cf32"
"$out/m0_symbol_probe" m17 "$out/fixtures/m17.cf32"
"$out/m0_symbol_probe" m17 "$out/fixtures/m17-noisy.cf32"
"$out/cmake/dmr_replay" "$out/fixtures/m17-noisy.cf32" \
  --protocol m17 --channel-rate 48000 --events "$out/noisy-4096.csv" \
  --spectrum "$out/noisy-4096-spectrum" --block-size 4096
"$out/cmake/dmr_replay" "$out/fixtures/m17-noisy.cf32" \
  --protocol m17 --channel-rate 48000 --events "$out/noisy-1,13,967,75.csv" \
  --spectrum "$out/noisy-1,13,967,75-spectrum" --block-size 1,13,967,75
cmp "$out/noisy-4096.csv" "$out/noisy-1,13,967,75.csv"
diff -rq "$out/noisy-4096-spectrum" "$out/noisy-1,13,967,75-spectrum"
python3 tools/m0_replay_baseline.py measure "$out/cmake" "$out/fixtures" \
  "$out/performance" | tee "$out/logs/performance.jsonl"
```

| Fixture | SHA-256 |
| --- | --- |
| DMR Performance-CF32 | `282d09c231ba685da2245ba19656887c830588e5cf56d0da2417598885e6ec58` |
| M17 clean CF32 | `7c85c85a5da25853d4c45e698f55da7f758769591b5125e4a8cbbca97aeeecba` |
| M17 noisy CF32 | `e8cafa0ca7d61039fcc3cdd7154101b9ea6efe9c71c0c4b9059e5b0ce4cc6221` |

Der Symbol-Probe-Harness ruft ausschließlich vorhandene Stufen auf.
Er verwendet DMR RRC 0,2 oder M17 RRC 0,5 und den jeweiligen
64-/48-kS/s-Channel-IQ-Eingang bei Default-Gate −75 dBFS. Die folgenden
Werte gehören zum letzten gültigen **ungeglätteten** Core-Fit, nicht zum
gemittelten GUI-Panel. Alle Tonwerte sind absolute Hz relativ zur
IQ-Kanalmitte.

| Eingang | Messsymbole, gültige Fits | Offset / inner / outer (Hz) | RMS Hz / relativ | Einzeltonmittel −3 / −1 / +1 / +3 (Hz) | Asymmetrie (Hz) |
| --- | ---: | --- | --- | --- | ---: |
| DMR Golden, direkt | 52560, 802 | 298,90 / 1298,67 / 3896,02 | 787,88 / 0,60668 | −3583,28 / −987,81 / +1553,50 / +4239,78 | −45,41 |
| DMR Performance, wiederholt | 157680, 2413 | −120,17 / 1263,37 / 3790,12 | 839,72 / 0,66467 | −4063,94 / −1193,25 / +991,91 / +3685,06 | +88,77 |
| M17 clean | 276184, 4312 | +0,061 / 800,007 / 2400,021 | 6,367 / 0,00796 | −2399,04 / −801,46 / +799,45 / +2400,91 | −1,93 |
| M17 noisy | 276184, 4312 | +351,066 / 800,065 / 2400,195 | 6,659 / 0,00832 | −2048,38 / −450,34 / +1150,81 / +2751,84 | −1,49 |

Die DMR-Referenz dient primär bit- und signalpfadspezifischer
Regression. Ihr letzter gültiger Fit nahe der oberen erlaubten
Hubgrenze illustriert die Abhängigkeit von Fenster und Gating. Für
einen Sollvergleich zu nominalem DMR-Hub braucht M1 eine bekannte
Symbol-/Pulsformreferenz. Die lokalen DMR-Werte sind keine Nachmessung
der DB0FDA-Screenshotwerte.

Die M17-Sidecars erwarten jeweils einen gültigen LSF `N0CALL → @ALL`
und 1500 Streamframes. Beide Dateien lieferten genau diesen LSF bei
Sample 4410 und 1500 Frames, Sync-BER 0/24016 und null bestätigte
Frameverluste. Die LSF-Sync-Schätzung war +2,503 beziehungsweise
+352,690 Hz bei Korrelation 0,999990 / 0,999991. BERT ist bei diesen
Sprachdateien ohne Messwert (0 beobachtete Bits).
Im verrauschten Replay waren Ereignisse, Standardausgabe und alle
Spektrum-/Wasserfalldateien für beide Blockmuster byteidentisch,
Exit 0. Die erneute Fixture-Erzeugung lieferte dieselben sieben
SHA-256-Werte einschließlich Sidecars.

Die Leistungsintegration aus `spectrum.csv` über `[−6250,6250)`
(Binbreite 11,71875 Hz, Integration in linearer Leistung) ergab im
letzten veröffentlichten FFT-Mittel −50,473 dBFS für DMR Performance,
−6,089 dBFS für M17 clean und −6,089 dBFS für M17 noisy. Das sind
Kanalwerte aus schmalbandigem Replay, ohne Gerätekalibrierung.
OBW99, ACP und unabhängiger Wide-Noise-Floor sind bei diesen Dateien
ohne separaten synchronen Wide-Eingang nicht verfügbar.

### Performance

Pro Modus drei getrennte, sequentielle Läufe über dieselbe
Datei, abwechselnd DMR und M17. CLI mit Ereignis- und Spektrumexport,
Blockgröße 4096, ohne Audio oder DMR-spezifische Zusatzexporte.
GUI offscreen mit neuem INI-Verzeichnis und Default-Konfiguration,
2D-Wasserfall und abgeschaltetem Audio-Plugin. Gemessen wird von der
ersten Sichtbarkeit bis zum Ende des RF-Workers. Die äußere GUI läuft
nach EOF weiter und wird vom Harness per SIGTERM beendet. Der
zeitgesteuerte Ablauf wurde gegen Dateilänge und CI-Replay geprüft.
`wait4` liefert pro Prozess CPU-Zeit und maximalen RSS. Für die GUI
werden Linux-Thread-Ticks in 100-ms-Schritten gelesen. CPU-% beziehen
sich auf **einen logischen Kern**, kurzlebige Randintervalle können
um ein Abtastintervall unterschätzt werden. RSS ist der maximale
Prozess-RSS, kein Leck- oder Allokationsnachweis.

Median und Min–Max aus jeweils drei Läufen. Die CPU-Affinität war
0–11, ohne Pinning. Der Quotient Signalzeit/Wandzeit lag im
gepaceten GUI-Replay bei beiden Protokollen gerundet bei 1,000.

| Messgröße | DMR | M17 |
| --- | ---: | ---: |
| Signalzeit je Lauf | 60,000 s | 60,221 s |
| CLI Wandzeit | 3,336 s (2,796–4,577) | 0,794 s (0,638–0,889) |
| CLI mittlerer IQ-Durchsatz | 1,151 MS/s (0,839–1,373) | 3,641 MS/s (3,250–4,530) |
| CLI CPU, ein Thread | 98,531 % (98,064–99,962) | 99,556 % (99,475–99,906) |
| CLI maximaler RSS | 20,176 MiB (20,051–20,176) | 20,176 MiB (20,176–20,176) |
| GUI Wandzeit | 60,018 s (60,002–60,047) | 60,252 s (60,161–60,278) |
| GUI maximaler RSS | 55,605 MiB (55,543–55,656) | 55,402 MiB (55,395–55,750) |
| GUI-Hauptthread | 10,950 % (8,427–11,113) | 11,054 % (9,942–12,409) |
| `dmr-rf` | 0,500 % (0,400–0,517) | 0,432 % (0,415–0,481) |
| `dmr-channel` | 3,866 % (3,181–3,950) | 2,377 % (2,257–2,654) |
| `dmr-timing` | 6,198 % (4,996–6,450) | 0,748 % (0,714–0,796) |
| `dmr-voice` | 0,783 % (0,649–0,783) | 0,000 % |
| `dmr-plots` | 2,533 % (1,932–2,567) | 2,377 % (2,174–2,605) |
| Qt-Pool, Summe gleichnamiger Threads | 2,317 % (1,732–2,433) | 1,892 % (1,795–1,974) |

Alle sechs CLI-Dateiläufe endeten mit Exit 0. Alle GUI-RF-Worker
beendeten innerhalb des erwarteten Fensters, danach SIGTERM für die
GUI. DMR Performance meldete 2879967 FM-Samples, 798 Syncs, 157680
Messsymbole und 252 Voice-Bursts. M17 meldete 2890631 Samples,
einen gültigen LSF und 1500 Streamframes. USB-Overruns sind beim
Dateireplay **nicht anwendbar**. Die automatisierte USB-Fixture
prüfte `dropped_pairs=0` für erfolgreiches Replay der USB-Daten
und separat einen absichtlich erzwungenen Überlauf (1048576
verworfene Paare, erwarteter Fehler). Reale SDR-Overruns und
Raw-/Live-CPU bleiben offen.

Rohwerte je Lauf stehen in `build/m0-audit/logs/performance.jsonl`
und unter `build/m0-audit/performance/<Lauf>-<Protokoll>/` mit
Ereignis-, Spektrum-, Wasserfall- und Laufzeitdateien. Messungen mit
Audio, echtem Window-Compositor oder 3D-OpenGL sind eine eigene
Lastklasse. Die CPU-Werte hier gelten für den beschriebenen
Replayaufbau und sind keine Wiederholung des früheren Live-Tests.
