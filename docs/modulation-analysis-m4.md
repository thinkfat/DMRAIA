# M4 · DB0FDA-Replay und diagnostischer Bericht

Untersucht wurde ein vom Benutzer DB0FDA zugeordneter Raw-IQ-Mitschnitt.
Wiedergegeben wurden die ersten **30,000 s** mit zwölf Kombinationen
aus RX-Pulsfilter und DDC-Kanalbandbreite. Ausgangspunkt war
`c864904` (`M3_handoff`). Die Decoder und die GUI wurden für die
Untersuchung unverändert verwendet. Die neuen Werkzeuge arbeiten offline.

## Aufnahme und Ausschnitt

| Merkmal | Wert |
| --- | --- |
| Quelldatei | `dmr-iq-20261205-202910-947.cu8` |
| SHA-256 der Quelle | `0df3abf4fa8fbdf21151f25dbe5e2858773ea1983df8e3c427929ce7badfef0f` |
| Intervall | IQ-Paare `[0, 7680000)` bei 256.000 S/s, 30,000 s |
| SHA-256 des Ausschnitts | `38a0ec1d1b51b8744656ae5ff7ede2b68649a5fd18b3feb5411db472aaf2160a` |
| Format | CU8, I/Q verschachtelt |
| Kanalmitte / Tuner / digitaler Offset | 438,500 / 438,596 MHz / +96 kHz |
| Frequenzkorrektur / RF- und IF-Gain | +1 ppm / 21,5 und 22 dB laut Sidecar |
| Vergleichseinstellung | DDC 12 kHz, RX-RRC 0,2, Timing-Tracking aus, Gate −75 dBFS |

Der Screenshot entstand beim DB0FDA-Replay. Laut Benutzer zeigte das
Frequenzfeld noch 438,3125 MHz vom vorherigen Live-Empfang des Hotspots.
Für den DB0FDA-Replay gilt die im Sidecar vermerkte Kanalmitte von
438,500 MHz. Der genaue Zeitpunkt des Screenshots lässt sich nachträglich
nicht rekonstruieren. Seine Messwerte dienen als qualitativer Vergleich
mit dem separat definierten 30-s-Ausschnitt.
Für die Vergleichseinstellung waren 1.439.967
FM-Ausgabesamples bei 48 kS/s verfügbar. Die Zeitbasis beginnt am
ersten IQ-Paar des Ausschnitts und enthält die verarbeitungsbedingten
Verzögerungen aus der [M0-Baseline](modulation-analysis-baseline.md).
I und Q lagen jeweils im Bereich 121–134. Im Ausschnitt erreichte
kein aufgezeichneter Wert einen der beiden CU8-Anschläge.

## Befund in der Vergleichseinstellung

Die vier Pegel pro Fenster wurden vor dem Screenshot-Vergleich um
ihren arithmetischen Mittelpunkt zentriert. Die Abstände stammen
direkt aus den jeweiligen Fenstern. Die Tabelle gibt die Mediane aus
2.241 qualifizierten, überlappenden 512-Symbol-Fenstern an. Die kleinsten
Cluster-Counts pro Fenster lagen bei 95, 87, 96 und 111 in Frequenzreihenfolge.

| Messgröße | Replay | Screenshot |
| --- | ---: | ---: |
| Symmetrischer Offset (Hz) | −910,3 | −1087,5 |
| Symmetrischer Hub innen / außen (Hz) | 692,7 / 2078,0 | 701,1 / 2103,3 |
| Symmetrischer RMS-Fehler (Hz) / relativ | 217,9 / 0,314 | 241,9 / 0,345 |
| Vier zentrierte Pegel (Hz) | −1908,8 / −911,3 / +627,7 / +2190,0 | −1921,4 / −917,3 / +624,7 / +2214,0 |
| Drei Pegelabstände (Hz) | 997,7 / 1538,4 / 1561,8 | 1004,1 / 1542,0 / 1589,3 |
| Paarmitten-Asymmetrie (Hz) | −282,1 | −292,6 |
| Gain aus den oberen drei Mittelwerten | 1,1967 | ca. 1,2081 |
| Residuum des untersten Pegels zu diesem Fit (Hz) | +557,6 | ca. +569 |
| Sync-Korrelation | 0,9954 | 0,996 |
| Letzte gleitende Sync-BER / Voice-BER (%) | 0,000 / 1,08 | 0,00 / 0,63 |
| Channel SNR (dB) | — | 33,1 |
| OBW99 (kHz) | 7,792 | 7,86 |

Die obere Dreipunktgerade hat einen Offset-Median von −1060,8 Hz.
Der gleichgewichtete Fit aller vier Pegel ergibt Gain 1,0677 und
Offset −921,6 Hz. Sein Vier-Pegel-Residual-RMS beträgt 152,9 Hz.
Dieser Wert bezieht sich auf Clustermittelwerte. Der symmetrische
RMS-Fehler oben bezieht sich auf einzelne Entscheidungen. Das
10.–90. Perzentil des unteren Residuals reicht von +525,4 bis
+590,9 Hz. Diese Streuung beschreibt die überlappenden Fenster.

Die Sync-Korrelation ist das Mittel der 705 akzeptierten Syncs.
Die BER-Werte sind die letzten verfügbaren gleitenden Empfängerschätzungen.
Der Sync-Schätzer berücksichtigt bis zu 64 verwendbare Sync-Wörter. Die
Voice-BER stützt sich auf die letzten bis zu 120 vom installierten Plugin
gelieferten Sprachframe-Statistiken. Es wurde kein PCM exportiert.
Der lokale Lauf nutzte `dmr-audio-mbelib.so` mit SHA-256
`8db21d7b93a3c68e9e377fb2f3bf41a3140c2bebde82b98e2042513d576a209c`.
Der Channel-SNR-Schätzer hatte im gewählten Ausschnitt keine gültige
Rauschreferenz. OBW99 stammt aus dem letzten RF-Spektrumsnapshot vor
dem Pulsfilter.

## Faktorieller Sweep

Alle Filter und Bandbreiten liefen auf denselben IQ-Paaren. In jeder
DB0FDA-Zeile waren 2.241 M1-Fenster qualifiziert. Die ideale synthetische
Referenz nutzt einen analytischen TX-RRC 0,2 über zehn Symboldauern
und eine unabhängige Phasenintegration bei 768 kS/s. Sie wird als
CU8 bei 256 kS/s mit demselben DDC-Offset eingespeist. Seed 37 und
alternierende direkte TS1-/TS2-Syncs liefern 256 Bursts ohne
hinzugefügtes AWGN. Das synthetische Signal ist eine Kontrolle für
den Empfangspfad, mit anderem Pegel und anderen Daten als der Mitschnitt.
Alle 567 M1-Fenster pro Referenzlauf waren qualifiziert. Die Zellen
mit Hz-Werten geben Mediane an.

| RX-Filter | DDC (kHz) | DB0FDA gültige Hard Decisions | DB0FDA oberer Gain | DB0FDA unteres Residuum (Hz) | DB0FDA RMS (Hz) | Ideal unteres Residuum (Hz) | Ideal RMS (Hz) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| RRC 0,2 | 10 | 137.815 | 1,1902 | +573,6 | 226,1 | +1,2 | 32,4 |
| RRC 0,2 | 12 | 139.254 | 1,1967 | +557,6 | 217,9 | −0,1 | 28,5 |
| RRC 0,2 | 14 | 139.426 | 1,1982 | +556,9 | 217,0 | −0,3 | 27,1 |
| RRC 0,2 | 16 | 139.461 | 1,1985 | +556,8 | 217,1 | −0,5 | 26,8 |
| RC 0,5 | 10 | 131.592 | 1,1117 | +523,6 | 280,5 | −11,2 | 178,5 |
| RC 0,5 | 12 | 132.339 | 1,1183 | +512,3 | 271,9 | −11,8 | 168,4 |
| RC 0,5 | 14 | 132.558 | 1,1195 | +511,8 | 270,0 | −12,1 | 166,5 |
| RC 0,5 | 16 | 132.666 | 1,1197 | +511,8 | 269,9 | −12,1 | 166,1 |
| Bypass | 10 | 125.305 | 1,3226 | +909,4 | 317,2 | +48,9 | 175,4 |
| Bypass | 12 | 131.143 | 1,2936 | +781,6 | 300,8 | +25,5 | 165,0 |
| Bypass | 14 | 131.445 | 1,2842 | +747,6 | 306,5 | +7,7 | 175,0 |
| Bypass | 16 | 130.598 | 1,2819 | +733,3 | 320,5 | +7,1 | 181,6 |

RRC und RC erfassten je 143.894 DMR-Zeitentscheidungen. Bypass
erfasste 143.899. Die idealen Läufe erfassten je 36.770 oder
36.775 Zeitentscheidungen und akzeptierten 256 Syncs mit
0 % letzter Sync-BER. Für synthetische Zufallsnutzlast wird keine
Voice-BER erhoben. Eine zusätzliche synthetische Kontrolle mit
**−1000 Hz** Trägerversatz bei RRC/12 kHz ergab −999,8 Hz
symmetrischen Offset, +5,6 Hz unteres Residuum und 24,4 Hz RMS.

| RX-Filter | DDC (kHz) | DB0FDA akzeptierte Syncs | Phase (Sample) | Sync-BER zuletzt (%) | Voice-BER zuletzt (%) |
| --- | ---: | ---: | ---: | ---: | ---: |
| RRC 0,2 | 10 | 705 | 1,12 | 0,000 | 1,42 |
| RRC 0,2 | 12 | 705 | 1,10 | 0,000 | 1,08 |
| RRC 0,2 | 14 | 705 | 1,11 | 0,000 | 1,01 |
| RRC 0,2 | 16 | 705 | 1,11 | 0,000 | 0,97 |
| RC 0,5 | 10 | 705 | 1,02 | 0,130 | 3,92 |
| RC 0,5 | 12 | 705 | 1,03 | 0,033 | 3,58 |
| RC 0,5 | 14 | 705 | 1,03 | 0,033 | 3,47 |
| RC 0,5 | 16 | 705 | 1,03 | 0,033 | 3,47 |
| Bypass | 10 | 705 | 1,03 | 0,000 | 4,31 |
| Bypass | 12 | 705 | 1,20 | 0,000 | 2,29 |
| Bypass | 14 | 705 | 1,17 | 0,000 | 2,22 |
| Bypass | 16 | 704 | 1,16 | 0,000 | 2,57 |

Die Phase ist das zirkuläre Mittel der akzeptierten Sync-Phasen
modulo zehn FM-Samples. Der absolute Ursprung ist abhängig vom
Aufnahmebeginn. RRC/12 kHz hielt den einmal erworbenen Lock ohne
Rescue oder Ablauf. 4.640 der 143.894 Entscheidungen waren für
die M2-Historie unsicher. M1 verwendet eine eigene Vier-Ton-Zuordnung
und Mindestcounts pro Fenster. Beide Zahlen beschreiben deshalb
verschiedene Auswahlkriterien.

## Matrix, Tensor, Auge und Lauflängen

Die M2-JSON-Dateien enthalten je Lauf die vollständigen 4×4-Matrizen
und 4×4×4-Tensoren, inklusive TS1 und TS2. Die Tabelle zeigt
die Counts und größten bedingten Residuen relativ zum unbedingten
Mittelwert des aktuellen Pegels. Maxima berücksichtigen Zellen
mit mindestens 30 Beobachtungen. Die Gesamtsicht enthält zusätzlich
Entscheidungen ohne zugeordneten Slot.

| RRC 0,2 / 12 kHz | Entscheidungen | Paare | Tripel | Max. Betrag Matrix (Hz) | Max. Betrag Tensor (Hz) |
| --- | ---: | ---: | ---: | ---: | ---: |
| DB0FDA gesamt | 139.254 | 133.464 | 128.446 | 112,1 | 270,0 |
| DB0FDA TS1 | 63.644 | 61.394 | 59.656 | 122,5 | 302,9 |
| DB0FDA TS2 | 56.530 | 54.592 | 52.778 | 112,8 | 323,2 |
| Ideal gesamt | 36.770 | 36.258 | 35.746 | 9,1 | 36,5 |
| Ideal mit −1000 Hz, gesamt | 36.770 | 36.258 | 35.746 | 18,0 | 48,3 |

Ein Ausschnitt der gepoolten DB0FDA-Matrix in der Vergleichseinstellung:

| Vorgänger | Aktuell −3, Count / Residuum (Hz) | Aktuell +3, Count / Residuum (Hz) |
| --- | ---: | ---: |
| −3 | 10.016 / +17,1 | 11.543 / −112,1 |
| −1 | 5.889 / −29,5 | 8.125 / +39,8 |
| +1 | 6.308 / −18,7 | 9.921 / +37,6 |
| +3 | 11.506 / +24,7 | 10.760 / +50,7 |

Die bedingten Augen erfassen für jeden Vorgänger die aktuellen
Pegel −3 und +3. Der Bericht erzeugt acht PPM-Bilder pro Kombination
mit den letzten bis zu 200 passenden, vollständigen Spuren. Das
Zeitfenster beträgt ±10 FM-Samples und der orange Strich markiert
das Entscheidungssample. Die Frequenzachse erstreckt sich von
−4.000 bis +4.000 Hz relativ zur eingestellten Kanalmitte. Der
zusammengefasste PNG-Vergleich liegt unter
`build/m4-verification/results/conditioned-eyes.png`.

Die Lauflängen-Auswertung ordnet jedes Symbol der vollständigen Länge
seiner Folge unmittelbar aufeinanderfolgender gleicher Hard Decisions
zu. Das JSON enthält zusätzlich die Position jedes Symbols innerhalb
seiner Folge. M2-Segment-, Zeit- und Slotgrenzen unterbrechen die Folge.
Die Tabelle zeigt Symbol-Counts und Mittelwerte für die äußeren Pegel in
RF-Orientierung. Die wenigen Folgen ab acht Symbolen reichen für keine
belastbare Einordnung.

| DB0FDA RRC/12 kHz, Lauflänge | −3, Count | −3, Mittel (Hz) | +3, Count | +3, Mittel (Hz) |
| --- | ---: | ---: | ---: | ---: |
| 1 | 18.946 | −2872,1 | 21.326 | +1196,9 |
| 2 | 8.466 | −2695,7 | 15.364 | +1336,3 |
| 3 | 4.803 | −2870,7 | 3.549 | +1307,7 |
| 4–7 | 3.407 | −2849,1 | 935 | +1420,4 |
| ≥8 | 16 | −2849,0 | 0 | — |

## Gemessene Filterantwort

Die tabellierten Werte stammen aus Tonmessungen mit den vorhandenen
Implementierungen `RawFrontend` und `ChannelFrontend`. In der DDC
wurde ein komplexer Träger bei bekannter Abweichung zur Kanalmitte
eingespeist. Für die FM-Pulsfilter wurde bei 48 kS/s eine sinusförmige
Frequenzmodulation mit 100 Hz Spitzenhub eingespeist und das
RMS-Verhältnis zum FM-Eingang bestimmt. Beide Messungen schließen
den Filtereinschwingbereich aus. Die RF-Kanalkurve und die
FM-Pulsfilterkurve beziehen sich auf verschiedene Signalstufen.

| Frequenz (Hz) | DDC 10 kHz (dB) | DDC 12 kHz (dB) | DDC 14 kHz (dB) | DDC 16 kHz (dB) | RRC 0,2 (dB) | RC 0,5 (dB) | Bypass (dB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2.000 | −0,00 | +0,00 | +0,00 | −0,00 | −0,08 | −2,51 | 0 |
| 2.400 | −0,00 | +0,01 | −0,01 | +0,01 | −3,10 | −6,02 | 0 |
| 2.880 | −0,00 | +0,03 | −0,02 | +0,02 | −22,21 | −13,74 | 0 |
| 4.800 | −4,41 | −0,41 | +0,01 | +0,02 | −58,58 | −73,28 | 0 |
| 6.000 | −21,19 | −6,01 | −0,80 | +0,03 | −45,39 | −75,96 | 0 |
| 8.000 | −61,36 | −54,86 | −21,21 | −6,01 | −53,52 | −85,30 | 0 |

Die vollständigen Stützstellen von DC bis 10 kHz stehen in
`frequency-response.csv` und `report.json`. Bypass umgeht den
RX-Pulsfilter. Kanalfilter, FM-Diskriminator, Resampling, TX-Pulsform
und Timing beeinflussen das Signal in diesem Modus weiterhin.

## Einordnung

- **Statische Kennlinie:** Der unterste Pegel liegt in allen realen
  Kombinationen deutlich über der Extrapolation der oberen drei.
  Bei RRC/12 kHz beträgt die Abweichung +558 Hz gegenüber −0,1 Hz
  in der idealen Kontrolle und +5,6 Hz mit künstlichem −1-kHz-Versatz.
  Eine einseitige Kompression ist mit dem Befund vereinbar. Der
  aufgezeichnete ADC-Bereich spricht gegen hartes Clipping an den
  CU8-Anschlägen. Analoge Nichtlinearität vor der Quantisierung
  bleibt möglich.
- **Symbolhistorie:** Schon der ideale RX-Pfad weist bedingte
  Abweichungen auf. Bei RRC/12 kHz erreichen sie im Tensor etwa
  37 Hz, gegenüber 270 Hz im Mitschnitt bei derselben Auswahlregel.
  Die Abhängigkeit von Vorgänger und Lauflänge im Mitschnitt ist mit
  zusätzlicher ISI oder einer dynamischen Verzerrung vereinbar.
  Die Kohorten allein trennen TX-Filter, Modulator, Kanal und RX
  nicht eindeutig.
- **Filter und Timing:** Beim realen RRC-Lauf ändert sich das untere
  Residuum zwischen 12 und 16 kHz um weniger als 1 Hz. Der Wechsel
  von RRC zu Bypass bei 12 kHz ändert es um rund 224 Hz. Auch die
  ideale Kontrolle hat ohne RX-RRC eine höhere RMS-Abweichung.
  RRC/12 kHz liefert in diesem Vergleich niedrigere RMS- und
  Voice-BER-Schätzungen als RC/12 kHz und Bypass/12 kHz.
- **Zuordnung und Bezug:** Die M2-Kohorten sind Empfängerentscheidungen
  und keine bekannten TX-Symbole. Der wechselnde Anteil unsicherer
  Entscheidungen kann die Kohortenmittelwerte beeinflussen. Die
  übereinstimmende Richtung des unteren Residuals stammt aus den
  separat ausgewerteten M1-Clustermittelwerten. Der gemessene Offset
  bezieht sich auf die Empfängerabstimmung. Sender- und SDR-Fehler
  lassen sich ohne Frequenzreferenz nicht einzeln beziffern.

Für andere reale Aufnahmen im Workspace fehlt eine eindeutige
Zuordnung zu einer sauberen Referenzquelle. Der physische Vergleich
mit einer zweiten bestätigten Quelle bleibt offen.

## Reproduktion und Abnahme

Vom Repository-Stamm aus, mit einem gebauten CMake-Release-CLI:

```sh
out=build/m4-verification
mkdir -p "$out"
cmake --build build/m0-audit/cmake --parallel 4
c++ -O3 -std=c++17 -Isrc -Inative -Inative/voice -Iinclude \
  tools/m4_probe.cpp build/m0-audit/cmake/libdmr_core.a -ldl -o "$out/m4_probe"

OPENBLAS_NUM_THREADS=1 python3 tools/m4_replay.py \
  build/m0-audit/cmake/dmr_replay "$out/m4_probe" \
  dmr-iq-20261205-202910-947.cu8 "$out/reproduced" --jobs 3
```

Der Runner verwendet NumPy wie die vorhandenen RF-Regressionstests.
Das Zielverzeichnis muss neu sein. Die Voice-BER setzt ein installiertes
Plugin mit Frame-Statistiken voraus. Ohne Plugin bleibt der Wert
ungültig. Der Replay-Aufruf mit `--events`, `--measurements`,
`--checkpoints`, `--level-stats`, `--symbol-history` und
`--spectrum` steht für jede Kombination in `replay.log`.

Die Originalauswertung und die vollständige JSON-Datei liegen unter
`build/m4-verification/results/`. Der Wiederholungslauf RRC/12 kHz
verwendete dieselben IQ-Paare mit Blockgrößen 1/13/967/75/8191
statt 4096. **25 Dateien waren byteidentisch**, inklusive DSP-
Checkpoints, M1-/M2-Export, Augen und Diagnosewerten. Die JSON-Datei
enthält die SHA-256-Prüfsummen zu diesem Vergleich. Alle 25
Parametersätze erzeugten gültige Ergebnisse. Das Diagnosewerkzeug prüfte
zusätzlich die Counts der Augen sowie Counts und Mittel der Lauflängen
gegen den M2-Export. Die 200 Augendiagramme und die zusammengesetzten
Stichprobenvarianzen der Lauflängen wurden separat geprüft.

Auf Linux bestanden die 18 CTest-Prüfungen, die skalaren FIR- und
FFT-Tests sowie GNU Make mit DMR- und Audio-Referenz. Das Verfahren ist offline und erfordert für
den dokumentierten Bericht keinen neuen Live-Empfang. Die macOS-Prüfung
bleibt verschoben.
