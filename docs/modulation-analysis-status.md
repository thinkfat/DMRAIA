# Status der Modulationsanalyse

[Planrevision 1.1](../DMR_ANALYZER_DEVELOPMENT_PLAN.md) vom
12. Dezember 2026. Ausgangspunkt ist `dev_v2` bei
`0a1eed06cb26894619c6f49103986095e28c6193` (`v1.1.1`).
Der lokale Entwicklungsplan war bei Arbeitsbeginn unversioniert.

| Milestone | Status | Stand |
| --- | --- | --- |
| M0 · Repository-Audit und Baseline | PASS | Build, Regressionen und Replay-Messprotokoll für DMR und M17 abgeschlossen. |
| M0 · DB0FDA-Aufnahme | PASS | Der Benutzer hat die lokale Aufnahme vom 5. Dezember 2026 eindeutig DB0FDA zugeordnet. Aufnahmeparameter stehen im Sidecar. |
| M0 · Live-SDR-Baseline | BLOCKED | Beim M0-Audit war kein RTL-SDR erreichbar. DMR-Hardwareprüfung später unter M2 durchgeführt. Für M17 fehlt eine echte Signalquelle. |
| M1 · Symbolstatistik und linearer Fit | PASS | Implementierung, automatisierte Abnahme und Linux-Replay-Performance für DMR und M17 abgeschlossen. |
| M1 · Visuelle Desktop-Abnahme | PASS | Der Benutzer hat die GUI-Sichtprüfung erfolgreich durchgeführt. Die Qt-Offscreen-Prüfung war ebenfalls erfolgreich. |
| M1 · Prüfung mit physischem RTL-SDR | PASS | Der Benutzer hat die Prüfung erfolgreich durchgeführt. |
| M1–M3 · macOS-Prüfung | TODO | Vom Benutzer verschoben. |
| M2 · Symbolhistorienabhängige Statistik | PASS | DMR- und M17-Beobachtung, Matrix-/Tensor-Export, Regressionen und Linux-Replay-Performance geprüft. |
| M2 · Visuelle Desktop-Abnahme | PASS | Der Benutzer hat die GUI-Sichtprüfung erfolgreich durchgeführt. |
| M2 · Physischer DMR-Empfang | PASS | Zwei 60-s-Mitschnitte ohne gemeldete IQ-Verluste. Reale DMR-Statistik mit TS1 und TS2 bei 438,3125 MHz verifiziert. |
| M2 · Physischer M17-Empfang | BLOCKED | Keine reale M17-Signalquelle verfügbar. |
| M3 · Konditionierte Histogramme und Eye-Diagramme | PASS | Automatisierte Prüfungen und GUI-Abnahme im Live- und Replay-Betrieb bestanden. |
| M4 · DB0FDA-Replay und Diagnose | PASS | Faktorieller Replay mit realem Mitschnitt, synthetischen Kontrollen und reproduzierbarem Diagnosebericht. Der Screenshot dient als qualitativer Vergleich. |
| M5 · Protokollunabhängiger FM-Messpfad | PASS | FM ohne Sync, Bandbreitenprüfung, Replay-Export, CPU-Vergleich und GUI-Abnahme bestanden. |
| M6 · FM-Oszilloskop und Rechteckabgleich | PASS | Automatisierte Tests, Live-Lauf und GUI-Abnahme bestanden. |
| M6 · Live-Lauf | PASS | Vom Benutzer erfolgreich durchgeführt. |
| M6 · Visuelle Desktop-Abnahme | PASS | Der Benutzer hat die GUI mit dem synthetischen 100-Hz-Rechteck erfolgreich geprüft. |
| M6 · Praktischer T7F-Abgleich | NOT RUN | Separate Hardwareprüfung mit kontrollierter Rechteckquelle. |
| M6 · macOS-Prüfung | NOT RUN | Plattformprüfung steht aus. |
| M7 · FM-Basisbandspektrum und Klirrfaktor | PASS | Basisband, Wide-/Narrow-IQ, GUI-Abnahme und Regressionen bestanden. |
| M7 · Visuelle Desktop-Abnahme | PASS | Der Benutzer hat am synthetischen 1-kHz-Signal 5,43 % THD gemessen. |
| M7 · Live-SDR-Empfang und Replay | PASS | Der Benutzer hat die grundlegende Funktion beider Eingabepfade bestätigt. |
| M7 · FM-Messung am Live-Signal | BLOCKED | Ein geeignetes FM-Testsignal für die Prüfung der Messwerte fehlt. |
| M7 · macOS-Prüfung | NOT RUN | Plattformprüfung steht aus. |
| M8 · Manueller Modulationsfrequenzgang und Pegelsweep | PASS | Basisband, IQ-Replay, Wiederholung, Referenzwahl sowie Export und Import automatisiert geprüft. |
| M8 · Manuelle Desktop-Abnahme | PASS | Der Benutzer hat die Transfer-Ansicht mit Ein-Ton-FM-IQ-Dateien und dem synthetischen FM-Stufensweep erfolgreich im Replay geprüft. |
| M8 · FM-Sweep am Live-Signal | BLOCKED | Die erforderliche Testumgebung für einen kontrollierten Live-Sweep fehlt. |
| M8 · macOS-Prüfung | NOT RUN | Plattformprüfung steht aus. |
| M9 · Referenzrekonstruktion und Residualanalyse | PASS | DMR und M17 mit bekannten TX-Symbolen, Basisband-, IQ-, Export- und Qt-Tests bestanden. |
| M9 · Manuelle Desktop-Abnahme | PASS | Der Benutzer hat bestätigt, dass die Kurven zur synthetischen DMR-IQ-Datei und ihrer TX-Symbolreferenz passen. |
| M9 · Physische Vergleichsmessung | BLOCKED | Eine passende reale IQ-Aufnahme mit gesicherter TX-Symbolfolge fehlt. |
| M9 · macOS-Prüfung | NOT RUN | Plattformprüfung steht aus. |
| M10 · Statische und dynamische Übertragungsfunktion | PASS | Basisband-, IQ-, Export- und Qt-Tests für Kennlinie und Welch-Schätzung bestanden. |
| M10 · Manuelle Desktop-Abnahme | PASS | Der Benutzer hat die erfolgreiche Desktop-Abnahme bestätigt. |
| M10 · Explorative DB0FDA-Auswertung | PASS | Die ersten 30 s wurden mit extrahierten Empfängerentscheidungen in M9 und M10 verarbeitet. |
| M10 · DB0FDA-Vergleich mit TX-Referenz | BLOCKED | Eine unabhängige TX-Symbolfolge zur Aufnahme fehlt. |
| M10 · macOS-Build | PASS | Der Benutzer hat den Build für `fbce819` (`M10_handoff`) erfolgreich durchgeführt. |
| M11 · Automatisierung, Abschlussvalidierung und Dokumentation | TODO | Abhängig von M1–M10. |

## Zusätzliche Features

- **TODO · Fortlaufender Replay-Zeitstempel in der GUI.** Während eines
  IQ-Datei-Replays soll **Replay information** die aktuelle Position seit
  Dateianfang mit Millisekundenauflösung anzeigen. Die Anzeige folgt der
  Sampleposition auch ohne Sync. Nach einem Sprung zeigt sie die neue
  Dateiposition und läuft von dort weiter. Damit lassen sich Messungen und
  Screenshots einem Aufnahmeintervall zuordnen.

## M0-Übergabe

- Soll sind ein erfolgreicher Baseline-Build, dokumentierte Regressionen,
  Signalstufen samt Zeitbezug und ein reproduzierbares Replay-Messprotokoll
  für beide Protokolle. Befehle, Prüfsummen, Ergebnisse und Abweichungen
  stehen in der [M0-Baseline](modulation-analysis-baseline.md).
- Ist sind CMake Release mit Qt, 12/12 CTest, GNU Make CLI/GUI mit
  DMR-Regression, vier Generator-Tests, der Codec-2-Direktvergleich
  und je drei Performance-Läufe über 60 s oder mehr. Die DMR-Referenz
  lieferte 84 TS2-Bursts und bitidentisches PCM. Die M17-Referenz
  lieferte je 1500 Streamframes und einen CRC-gültigen LSF.
  FFT- und Raw-FIR-Tests liefen in den Standard- und SIMD-Varianten.
- Geänderte Dateien sind diese Statusdatei, die M0-Baseline,
  [der Replay-Harness](../tools/m0_replay_baseline.py) und
  [der Symbol-Probe-Harness](../tools/m0_symbol_probe.cpp). Buildprodukte,
  Signale und Rohprotokolle liegen unter `build/m0-audit/`.
- Die geeignete Quelle für M1 sind die nicht normalisierten Hz-Werte
  `Output::symbols` und `M17Samples::symbols` hinter dem gewählten
  RX-Filter am jeweiligen geschätzten Entscheidungszeitpunkt. Für M2
  fehlen Sampleindizes, Segmentgrenzen und sichere Symbolidentitäten.
- Lokale macOS-Ausführung, visuelle Desktop-/3D-Prüfung und
  Live-SDR-Messung sind `NOT RUN`. Die Software-USB-Fixture zählt als
  Regressionstest und ist getrennt von der Hardwareabnahme erfasst.
- Nächster Schritt nach Freigabe ist M1. Zunächst die volle Zuordnung zum
  Nominalprofil und die Referenzebene für den synthetischen DMR-Test
  bestätigen. DB0FDA-Daten bleiben ein separater Eingang für M4.

## M1-Übergabe

- Ausgangspunkt ist `498296e` (`M0 Baseline`) auf `dev_v2`.
  Soll sind vier getrennte Levelstatistiken für DMR und M17, ein
  gleichgewichteter affiner Fit, ein Detailfenster und ein versionierter
  Replay-Export bei unveränderter Decoder- und Legacy-Messfunktion.
- Ist sind wiederverwendete Zuordnungsschwellen, Welford-Statistiken,
  wählbare Fit-Level, Segmentwechsel an Messunterbrechungen, deutsche
  Qt-Übersetzung und JSONL-Schema 1. Definitionen, Felder, Bedienung
  und Referenzwerte stehen in der [M1-Dokumentation](modulation-analysis-m1.md).
- Geändert sind die Modulationsmessung und der Profileintrag in `src/`,
  die Messunterbrechungen in `native/analyzer.*` und `src/m17_receiver.*`,
  CLI/JSONL-Export, GUI-Session, Detaildialog und deutscher Katalog,
  CMake/GNU Make, Unit-/Replay-/Qt-Tests und die Dokumentation.
- `cmake --build build/m0-audit/cmake --parallel 3` und `ctest --test-dir
  build/m0-audit/cmake --output-on-failure --parallel 4` mit aktiviertem
  GUI-/M17-Build und DMR-Audioreferenz ergeben 14/14 Tests. In einer
  separaten Kopie ergibt `make -j3 test gui DMR_REFERENCE_DIR=<repo>/tests/reference
  DMR_REFERENCE_AUDIO=1` ebenfalls Erfolg. Der Audio-Decoderpfad war in beiden
  Durchläufen gesetzt. Bestätigt sind 84 TS2-Bursts und bitidentisches PCM
  sowie die skalaren und SIMD-Pfade für FFT und Raw-FIR.
  Der M17-Codec-2-Direktvergleich für 3200 und 1600 sowie die vier
  M17-WAV-Generator-Tests sind ebenfalls bestanden. Rohprotokolle der
  Build-, Regressions- und Performance-Prüfungen liegen lokal unter
  `build/m1-verification/`.
- Gegenüber dem neu gebauten M0 stieg die mediane CLI-CPU-Zeit bei
  deaktivierter Detailstatistik um 1,2 % (DMR) beziehungsweise 2,4 % (M17).
  Die GUI-Replays liefen mit geschlossenem Dialog in Echtzeit, bei
  geringerer medianer DSP-Last als in der M0-Messreihe. Mit aktivem
  JSONL-Export lag der geringste Durchsatz bei 0,674 MS/s. Events und
  Spektrumexporte waren in allen verglichenen Modi byteidentisch zu M0.
- Der Benutzer hat die GUI-Sichtprüfung und die Prüfung mit physischem
  RTL-SDR erfolgreich abgeschlossen. Die macOS-Prüfung wurde auf Wunsch
  des Benutzers verschoben. DB0FDA ist als numerische Screenshot-Fixture
  geprüft.

## M2-Übergabe

- Ausgangspunkt ist `2ad810b` (`M1_handoff`) auf `dev_v2`. Soll sind
  strukturierte Beobachtungen mit Zeitbezug, lückenfreie Matrix- und
  Tensorstatistik und reproduzierbare Exporte für DMR und M17.
- Ist sind zeitbezogene Beobachtungen aus `native/analyzer.*` und
  `src/m17_receiver.*`, die Zeit- und Slotzuordnung in
  `src/symbol_history.*` und der separate Replay-Export über
  `src/history_export.hpp` und `src/main.cpp`. Definitionen, JSON-Felder
  und Referenzwerte stehen in der [M2-Dokumentation](modulation-analysis-m2.md).
- `cmake --build build/m0-audit/cmake --parallel 4` und `ctest --test-dir
  build/m0-audit/cmake --output-on-failure --parallel 4` mit Qt, M17 und
  aktivierter DMR-Audioreferenz ergeben 16/16 Tests. Der separate GNU-Make-Build
  mit `make -j3 test gui DMR_REFERENCE_DIR=<repo>/tests/reference
  DMR_REFERENCE_AUDIO=1` war erfolgreich. Beide verwendeten den
  vorhandenen Audio-Decoderpfad. Die DMR-Regression liefert 84 TS2-Bursts
  und bitidentisches PCM. M17-Codec-2-Direktvergleich, vier WAV-Generator-Tests
  und FFT-/FIR-Tests einschließlich der erzwungenen skalaren Varianten
  waren ebenfalls erfolgreich. Rohprotokolle liegen unter `build/m2-verification/`.
- Automatisiert geprüft sind exakte Kohorten und Modellsollwerte innerhalb
  0,01 Hz, DMR-Slotwechsel, Aussetzer, der Reset und byteidentische M2-Exporte
  bei drei Blockaufteilungen. M17 zeigt 19 getrennte Payloads und erreicht
  im idealen Lauf exakt 3.496 Entscheidungen, 3.477 Paare und 3.458 Tripel.
- Die mediane CLI-CPU-Zeit gegenüber M0 änderte sich bei deaktiviertem
  M2 um −0,77 % für DMR und +0,24 % für M17. Im aktiven Modus verarbeitete
  der langsamste Replay 3,869 MS/s (DMR) beziehungsweise 12,921 MS/s (M17).
  Ereignis- und Spektrumexporte waren im Vergleichslauf byteidentisch.
- Der physische RTL-SDR lieferte zwei 60-s-CU8-Mitschnitte ohne vom
  USB-Ring gemeldete Verluste. Bei 438,3125 MHz ergab der DMR-Replay
  281.613 verwertbare Symbolentscheidungen und rund 265.000 Tripel.
  Die Ereignis-CSV stimmt mit dem Live-Lauf überein. JSON und CSV sind
  bei zwei Blockaufteilungen byteidentisch. [Versuchsaufbau und Messwerte](modulation-analysis-m2.md#physical-rtl-sdr-check)
- Die Qt-Offscreen-Regression war erfolgreich. Der Benutzer hat auch die
  GUI-Sichtprüfung erfolgreich abgeschlossen. macOS ist verschoben. Die
  kohortenbasierte Darstellung gehört zu M3.

## M3-Übergabe

- Ausgangspunkt ist `196f8b0` (`M2_handoff`) auf `dev_v2`. Soll sind
  eine wählbare Übergangsmatrix, eine Kohortenauswahl für Histogramm und
  Auge sowie die markierte Entscheidungszeit im Auge. Der Benutzer hat
  die GUI-Abnahme im Live- und Replay-Betrieb erfolgreich abgeschlossen.
- Ist sind `src/cohort.*`, wiederverwendete M2-Zeit- und Slotregeln,
  der Qt-Dialog in `gui/cohort_details.hpp`, die angeschlossenen DSP- und
  Plotpfade, der Datei-Replay-Sprung und der deutsche Qt-Katalog.
  Bedienung, Messbezug und Schritte zur Sichtprüfung stehen in der
  [M3-Dokumentation](modulation-analysis-m3.md).
- `cmake --build build/m0-audit/cmake --parallel 4` und `ctest --test-dir
  build/m0-audit/cmake --output-on-failure --parallel 4` mit Qt, M17 und
  DMR-Audioreferenz ergeben 18/18 Tests. Der GNU-Make-Build mit Qt und
  DMR-Regression verwendet `make -j3 test gui DMR_REFERENCE_DIR=<repo>/tests/reference
  DMR_REFERENCE_AUDIO=1` und war erfolgreich. DMR liefert 84 TS2-Bursts
  und bitidentisches PCM. Die Rohprotokolle liegen unter `build/m3-verification/`.
- Die Kohortenprüfung gleicht alle Filterkombinationen mit M2 ab. Der
  Qt-Test prüft DMR und M17 mit IQ-Dateien, die DMR-Slottrennung, den
  Wechsel der Darstellung und des RX-Filters, Reset, Stop/Start und
  Sprung in einen stillen Dateiausschnitt.
- Die Linux-Offscreen-Replays liefen mit offenem Matrixdialog und aktiver
  Kohorte für beide Protokolle in Echtzeit. Der deaktivierte Vergleich
  mit M0 blieb innerhalb eines CPU-Prozentpunkts. Ein Ausschnitt der
  physischen M2-CU8-Aufnahme wurde über die M3-GUI erfolgreich wiedergegeben.
  Für M3 liegen keine separaten Live-Overrun-Messwerte vor. Die
  macOS-Prüfung bleibt verschoben.

## DB0FDA-Aufnahme für M4

Der Benutzer bestätigte am 13. Dezember 2026 die Zuordnung der lokalen
Datei `dmr-iq-20261205-202910-947.cu8` zu DB0FDA. Laut Sidecar enthält
sie Raw-IQ im CU8-Format mit 256 kS/s. Kanalmitte sind 438,500 MHz,
Tunerfrequenz 438,596 MHz und DDC-Offset +96 kHz. Die konfigurierte
Kanalbandbreite beträgt 12 kHz, die Frequenzkorrektur +1 ppm. RF- und
IF-Verstärkung betragen 21,5 dB beziehungsweise 22 dB.

Die Datei enthält 43.220.992 IQ-Paare (168,832 s). Ihr SHA-256 lautet
`0df3abf4fa8fbdf21151f25dbe5e2858773ea1983df8e3c427929ce7badfef0f`.
Der Screenshot entstand beim DB0FDA-Replay. Das Frequenzfeld zeigte
laut Benutzer noch 438,3125 MHz vom vorherigen Live-Empfang des Hotspots.
Die DB0FDA-Kanalmitte beträgt 438,500 MHz. Der genaue Zeitpunkt des
Screenshots lässt sich nachträglich nicht rekonstruieren. Die Aufnahme liegt lokal im Workspace.
Die ersten 30 s wurden in M4 ausgewertet.

## M4-Übergabe

- Ausgangspunkt ist `c864904` (`M3_handoff`). Soll sind ein
  reproduzierbarer DB0FDA-Replay, dokumentierte Aufnahme- und
  Filterparameter und ein Diagnosebericht mit getrenntem Befund und
  Hypothesen.
- Ist sind zwölf reale und zwölf ideale Kombinationen aus RX-Filter und
  DDC-Bandbreite sowie eine zusätzliche ideale −1-kHz-Offsetkontrolle.
  Die [M4-Dokumentation](modulation-analysis-m4.md) enthält Messwerte,
  Filterantworten, Reproduktionsbefehle und die diagnostischen Grenzen.
  Die Werkzeuge `tools/m4_replay.py` und `tools/m4_probe.cpp` verwenden
  bestehende Checkpoints und die M1–M3-Algorithmen. Der Analyzer wurde
  für M4 funktional unverändert verwendet.
- RRC/12 kHz ergibt Gain 1,1967 aus den oberen drei Mittelwerten und ein
  Residuum von +557,6 Hz für den unteren äußeren Pegel. Die ideale
  −1-kHz-Kontrolle ergibt +5,6 Hz. Per Slot, Matrix/Tensor, bedingte Augen,
  Lauflängen und Zeit-/BER-Daten sind in den lokalen Ergebnissen unter
  `build/m4-verification/results/` nachvollziehbar.
- 25 Dateien waren beim Wiederholen des Baseline-Replays mit anderen
  Blockgrößen byteidentisch. Die vorhandenen CMake-Regressionen mit Qt
  und Audio ergaben 18/18 Tests. GNU Make mit der DMR-/Audioreferenz
  ergab 84 TS2-Bursts und bitidentisches PCM. Die Testbefehle entsprechen
  der M3-Übergabe. Rohprotokolle liegen unter `build/m4-verification/`.
- Die Frequenzanzeige im Screenshot ist als stehengebliebener Live-Wert
  des Hotspots erklärt. Die Screenshotwerte dienen als qualitativer
  Vergleich ohne Zeitabgleich. Eine zweite verifizierte reale Referenzaufnahme
  lag nicht vor. macOS bleibt verschoben.

## M5-Übergabe

- Ausgangspunkt ist `0c9c7a1` (`M4_handoff`). Schmalband verwendet den
  vorhandenen FM-Abgriff vor dem RX-Pulsfilter. Breitband verwendet den
  vorhandenen Wide-IQ-Zweig mit einem optionalen Diskriminator. Beide
  messen mit 48 kS/s und eigener Pegelfreigabe. Der FM-Dialog zeigt den
  mittleren Frequenzversatz, den AC-RMS-Hub und den Bandbreitenstatus.
- Code in `src/fm_measurement.*`, `src/fm_export.hpp`, den bestehenden
  Frontend-, CLI- und Qt-Pfaden sowie der ergänzten Qt-Übersetzung. Das
  CLI exportiert FM-Hz, Gültigkeitsintervalle und Metadaten. Der
  optionale Modus `--fm-only` läuft ohne Protokolldekodierung.
  [Messdefinitionen und Reproduktion](modulation-analysis-m5.md)
- `cmake --build build/m0-audit/cmake --parallel 4` und
  `ctest --test-dir build/m0-audit/cmake --output-on-failure --parallel 4`
  mit Qt, M17 und DMR-Audioreferenz ergeben 21/21 Tests. Der separate
  GNU-Make-Build mit `make -j3 test gui DMR_REFERENCE_DIR=<repo>/tests/reference
  DMR_REFERENCE_AUDIO=1` war erfolgreich. DMR liefert 84 TS2-Bursts und
  bitidentisches PCM. Die Test- und Messprotokolle stehen unter
  `build/m5-verification/`.
- Träger und sinusförmige FM liegen bei den geprüften Raten und
  Bandbreiten innerhalb von 1 Hz Offsetfehler und 1 % RMS-Hubfehler.
  Gate, Unterbrechungen, Pufferüberlauf, Reset, Blockgrößen und der
  Wechsel des Decoder-Pulsfilters wurden separat geprüft.
- Der Benutzer hat den GUI-Test erfolgreich abgeschlossen.
- Bei deaktiviertem FM-Zweig änderte sich die mediane CLI-CPU-Zeit
  gegenüber M4 um −0,82 % für DMR und +0,83 % für M17. Die aktiven
  GUI-Replays liefen für Wide/DMR und Narrow/M17 in Echtzeit. Ein neuer
  physischer Live-SDR-Test und ein macOS-Lauf sind `NOT RUN`.

## M6-Übergabe

- Ausgangspunkt ist `3e99222` (`M5_handoff`). Der FM-Tab nutzt
  die gültigen FM-Samples vor dem RX-Pulsfilter. Zeitbasis, Trigger,
  Holdoff, Single-Hold und triggergerichtete Mittelung arbeiten auf
  Samplenummern. Kopplung, Referenz und Y-Skalierung ändern die Erfassung
  nicht. Die Plot-Aufbereitung läuft im vorhandenen Plot-Worker und
  erhält Minima und Maxima. Die Darstellung lässt sich zwischen
  Linear und Lanczos-Sinc umschalten, auch bei gehaltener Aufnahme.
  Der optionale DMR-Sync-Trigger entfällt.
- Die Messung liefert Hub, AC-RMS, DC-Mittelwert und Frequenz sowie
  Plateau, Flankenzeit, Über- und Unterschwingen, Einschwingzeit,
  Steigung und Drift für geeignete Rechtecke. Der Wide-IQ-Test
  liefert 100,0000 Hz, +1425,00/−575,00 Hz Plateau, 23,86 µs
  Flankenzeit und 7,32 % Überschwingen bei synthetischer idealer
  FM-Rechteckmodulation. Der Empfangspfad beeinflusst die Flankenwerte.
  [Definitionen, Bedienung und Schritte zur Sichtprüfung](modulation-analysis-m6.md)
- Geändert wurden FM-Erfassung und -Auswertung in `src/fm_scope.*`,
  Einbindung in Qt-Session und FM-Tab, deutscher Sprachkatalog,
  CMake/GNU Make und Basisband-, IQ- sowie Qt-Tests. Der vorhandene
  M5-FM-Export bleibt zur Offline-Reproduktion verwendbar.
- CMake Release mit Qt, M17 und DMR-Audioreferenz ergibt 23/23 Tests.
  GNU Make mit `test gui DMR_REFERENCE_AUDIO=1` und dem lokalen
  Referenzverzeichnis ergibt 84 TS2-Bursts und bitidentisches PCM.
  FFT und Raw-FIR wurden zusätzlich ohne die x86-SIMD-Spezialisierungen
  in separaten Buildkopien geprüft. Rohprotokolle stehen lokal unter
  `build/m6-verification/`. Die beiden Scope-Tests liefen zusätzlich
  im DMR-only-Build ohne M17.
- Je ein rund 60 s langer Linux-Offscreen-Replay pro Protokoll und
  Konfiguration lief in Echtzeit. Der Channel-Worker lag bei aktivem
  Oszilloskop bei 4,87 % für DMR/Wide und 2,17 % für M17/Narrow.
  Die Stichprobe mit deaktiviertem Tab lag jeweils unter M5. Für
  eine genaue Schätzung der Mehrlast fehlen Wiederholungen.
- Der Benutzer hat den Live-Lauf und die Desktop-Sichtprüfung erfolgreich
  abgeschlossen. Für die Sichtprüfung diente das synthetische 100-Hz-Rechteck.
- Der praktische T7F-Abgleich mit einem bekannten Rechtecksignal bleibt
  ein separater Hardwaretest. Die macOS-Prüfung steht ebenfalls aus.

## M7-Übergabe

- Ausgangspunkt ist `a6d9107` (`M6_handoff`). Unter **FM Analysis**
  ergänzt **Baseband spectrum** die einseitige Echtwert-FFT am
  48-kS/s-FM-Abgriff. Fenster, FFT-Länge, Leistungsmittelung und
  DC-Anzeige sind einstellbar. Der harmonische Sinusfit arbeitet mit
  automatischer oder manuell gewählter Grundfrequenz. Marker, A1,
  H2…HN, THD und die nutzbare Bandbreite sind sichtbar. Beide Spektren
  verwenden denselben FFT-Code mit eigenen Plänen. Ein begrenzt gepufferter
  Worker verarbeitet den FM-Spektrumspfad im GUI.
- Der Basisbandtest erfüllt bei binzentrierten und nicht binzentrierten
  Tönen die Vorgaben für THD, dBc, Skalierung und Reinton. Wide-IQ
  ergibt 0,057695 % Eigenklirr für den synthetischen Reinton und
  5,433578 % bei eingespeistem H2 = 5 % und H3 = 2 %. Bei Narrow und
  10 kHz IQ-Bandbreite reicht der gültige Bereich bis H2. Die
  nicht erfassbaren Harmonischen haben keine Amplitude oder dBc.
- `--fm-spectrum` schreibt eine versionierte JSONL-Messreihe und
  die Bins des letzten vollständigen Spektrums als CSV. Die M5-Dateien
  bleiben kompatibel. Der IQ-Test bestätigt byteidentische M7-Dateien
  bei anderen Blockgrößen. [Bedienung, Normalisierung und Tests](modulation-analysis-m7.md)
- CMake Release mit Qt, M17 und DMR-Audioreferenz ergibt 26/26 Tests.
  GNU Make mit `test gui DMR_REFERENCE_AUDIO=1` bestätigt 84 TS2-Bursts
  und bitidentisches PCM. FFT, Raw-FIR und das FM-Spektrum wurden auch
  ohne die x86-SIMD-Spezialisierungen geprüft. Die neuen Tests laufen
  über die bestehenden CTest-Aufrufe der CI. Rohprotokolle stehen
  lokal unter `build/m7-verification/`. Der DMR-only-Build bestand
  zusätzlich die Basisband- und Qt-Prüfung für M7.
- DMR- und M17-Replay mit aktivem Spektrum liefen in Echtzeit.
  Der FM-FFT-Worker belegte 0,22 % beziehungsweise 0,18 % eines
  logischen Kerns. Drei Offline-Läufe mit je 60 s kontinuierlichem
  synthetischem Basisband dauerten im Median 0,2894 s.
- Der Benutzer hat die Desktop-Abnahme mit 5,43 % THD am synthetischen
  1-kHz-Signal abgeschlossen und die grundlegende Funktion von
  Live-SDR-Empfang und Replay bestätigt. Für die FM-Messung am Live-Signal
  fehlt ein geeignetes Testsignal. Die macOS-Prüfung steht aus.

## M8-Übergabe

- Ausgangspunkt ist `af803e0` (`M7_handoff`). **Transfer Analysis**
  ergänzt einen manuellen Frequenzgang und einen Pegelsweep am
  FM-Messpfad. Die Erfassung verwendet die 48-kS/s-Samplezeit zum
  Einschwingen, den M7-Harmonikfit und die gültigen FM-Intervalle.
  Messpunkte lassen sich hinzufügen, wiederholen und löschen.
- Die logarithmische Frequenzkurve zeigt relativen Hub zur
  automatisch gewählten oder explizit gesetzten Referenz. Gemessene
  Eingangsspannungen erlauben eine Empfindlichkeitsangabe in Hz/V.
  Nominelle Werte sind gekennzeichnet. Die Tabelle enthält zusätzlich
  AC-RMS, Peaks, H2/H3, THD, Trägerversatz, nutzbare Bandbreite und
  Qualitätsstatus.
- JSON speichert Eingabe, Quelle, FFT-Parameter, Sampleintervalle,
  Messwerte und Referenzwahl für den Wiederimport. CSV ist für
  die externe Auswertung verfügbar. M7-JSONL enthält zusätzlich die
  vorzeichenbehafteten Spitzenhübe und den AC-Effektivwert.
  [Bedienung, Export und synthetischer Sichttest](modulation-analysis-m8.md)
- Der Basisbandtest prüft alle zehn vorgeschlagenen Frequenzen an
  einem bekannten Tiefpass und die Pegelkennlinie innerhalb ±0,3 dB.
  Der Qt-IQ-Replay prüft Messpunkt, Referenzwechsel, Wiederholung,
  Löschen und Pegelmessung ohne Sync. JSON und CSV wurden auf
  Schreibbarkeit und Wiederverwendung geprüft.
- CMake Release mit Qt, M17 und DMR-Audioreferenz ergibt 28/28 Tests.
  GNU Make mit `test gui DMR_REFERENCE_AUDIO=1` bestätigt 84 TS2-Bursts
  und bitidentisches PCM. Die skalare FFT und der Sweep-Test ohne
  x86-FFT-SIMD wurden ebenfalls geprüft. Protokolle stehen lokal
  unter `build/m8-verification/`.
- Wide-IQ ergab +2,045 dB für 500 Hz relativ zu 1 kHz sowie −6,024 dB
  bei halbierter Eingangsspannung. DMR- und M17-Replay mit geöffneter
  Transfer-Ansicht liefen in Echtzeit. Der FM-FFT-Worker belegte
  0,25 % beziehungsweise 0,18 % eines logischen Kerns.
- Der Benutzer hat die Desktop-Abnahme im Replay mit synthetischen
  Ein-Ton-FM-IQ-Dateien und dem FM-Stufensweep mit zehn Frequenzen
  von 20 Hz bis 8 kHz erfolgreich abgeschlossen. Der praktische
  Live-Sweep bleibt wegen fehlender Testumgebung blockiert.
  Die macOS-Prüfung steht aus.

## M9-Übergabe

- Ausgangspunkt ist `3ec243c` (`M8_handoff`). M9 rekonstruiert
  aus bekannten TX-Symbolen die protokollspezifische Nominalreferenz
  und ein synthetisches IQ-Signal für den digitalen Empfangspfad.
  DMR nutzt die TX-Pulsform aus M4, M17 die Form des vorhandenen
  WAV-Generators. Beide Profile sind mit der jeweiligen Spezifikation
  abgeglichen. Der Arbeitsablauf erfordert die bekannte Symbolfolge
  und deren ungefähre zeitliche Lage.
- **View → FM reference and residual…** zeigt Messung, ausgerichtete
  Referenz und Residuum mit gemeinsamer Zeitachse. Unbekannte Symbole,
  Gate-Lücken und Filterränder werden maskiert. Die Ansichten trennen
  unkorrigierten Nominalvergleich, affinen Nominalfit und Vergleich mit
  Empfangsmodell. Der Fit ermittelt Fractional Delay, Offset und Gain.
  Das Clock-Offset kann vorgegeben werden.
- Im ideal kompatiblen Basisband ist das Residual-RMS kleiner als
  1 Hz. Die unabhängigen Wide-Raw-IQ-Tests ergeben 0,864 Hz für DMR
  und 0,903 Hz für M17. Die kalibrierten Narrow-Beispiele liegen
  bei 0,282 Hz bzw. 4,517 Hz. Eingespeistes Clipping bleibt mit
  336,918 Hz bzw. 465,461 Hz sichtbar.
- `--reference-residual` und der Qt-Hintergrundworker verwenden
  dieselbe Auswertung. CSV enthält die zeitbezogenen Werte und
  Gültigkeitsflags. JSON enthält Profile, Messgrenzen, Fit und
  die auf den inneren Nominalhub normierten RMS-Werte.
  [Referenzformat, Herleitung und Prüfschritte](modulation-analysis-m9.md)
- CMake Release mit Qt, M17 und DMR-Audioreferenz ergibt 31/31 Tests.
  GNU Make bestätigt 84 TS2-Bursts und bitidentisches PCM. Die IQ-Tests
  liefen zusätzlich mit skalarer DDC. Protokolle stehen lokal unter
  `build/m9-verification/`.
- Ohne Residualanalyse lagen die medianen CLI-CPU-Zeiten gegenüber
  M8 um 3,1 % (DMR) beziehungsweise 2,3 % (M17) höher. Rekonstruktion
  und Export eines 2-s-Wide-Raw-Ausschnitts dauerten im Median
  0,682 s beziehungsweise 0,664 s. Die manuelle Desktop-Abnahme
  mit der synthetischen DMR-IQ-Datei war erfolgreich. Die
  macOS-Prüfung steht aus. Für die reale Vergleichsmessung fehlt eine
  gesicherte TX-Symbolfolge zur Aufnahme.

## M10-Übergabe

- Ausgangspunkt ist `e66da3c` (`M9_handoff`). Aus der M9-Ansicht
  öffnet **Transfer characteristic…** den Scatterplot mit Hubklassen,
  Quantilen und getrennter Auswahl steigender und fallender Flanken.
  Linearer und quadratischer Fit haben getrennte Abschnitte für
  Anpassung und Validierung. Die Messung verwendet die ausgerichteten
  Samples vor der affinen M9-Korrektur.
- Der dynamische Teil nutzt Welch-Spektren mit Hann-Fenster und 50 %
  Überlappung. Nur gültige zusammenhängende FM-Abschnitte gehen ein.
  Betrag, Phase und Gruppenlaufzeit sind bei zu schwacher Referenz,
  geringer Kohärenz oder zu wenigen Fenstern nicht verfügbar. Die
  entfernte M9-Ausrichtungsverzögerung wird separat angezeigt.
- Synthetisches Clipping, quadratische Kennlinie und ein bekanntes FIR
  sind geprüft. Die FIR-Abweichung liegt innerhalb ±0,5 dB und ±5°.
  Der intakte Wide-IQ-Test ergibt 85 Welch-Fenster, Gain 1,1401 und
  Offset 325,003 Hz. Beim geclippten Signal ergibt die lineare
  Validierung 352,7 Hz RMS. `--identify-transfer` exportiert die
  Kennlinie, Scatterpunkte, Welch-Daten und Fit-Metadaten.
  [Bedienung, Qualitätskriterien und Prüfschritte](modulation-analysis-m10.md)
- Der DB0FDA-Replay mit dem M4-Ausschnitt ergibt erneut
  2.241 qualifizierte Fenster, +557,57 Hz unteres Pegelresiduum und
  −282,13 Hz Paarmitten-Asymmetrie. Eine Kompression negativer
  Spitzen bleibt eine Hypothese. Der explorative Lauf mit 139.250
  Empfängerentscheidungen liefert in jedem der drei 10-s-Abschnitte
  28 qualifizierte Welch-Bins zwischen 93,75 und 2.625 Hz.
  Das Narrow-Validierungs-RMS liegt zwischen 294,5 und 326,2 Hz.
  Dieser Lauf verwendet den Mitschnitt selbst als Quelle der
  Symbolentscheidungen. Die unabhängige TX-Referenz fehlt weiterhin.
- CMake Release mit Qt, M17 und DMR-Audioreferenz ergibt 34/34 Tests.
  GNU Make bestätigt 84 TS2-Bursts und bitidentisches PCM. Die
  Welch-Tests liefen zusätzlich mit skalarer FFT. Im Vergleich zu M9
  zeigte der inaktive M10-Pfad in drei Läufen je Protokoll keinen
  Anstieg der medianen CLI-CPU-Zeit. Die Analyse mit Export für
  den 2-s-Wide-Raw-Ausschnitt lag bei 0,412 s für DMR und 0,395 s
  für M17. Protokolle stehen lokal unter `build/m10-verification/`.
- Der Benutzer hat die manuelle Desktop-Abnahme erfolgreich durchgeführt.
  Der M4-Vergleich und die Hypothesen sind im M10-Bericht dokumentiert.
  Der Benutzer hat außerdem den macOS-Build für `fbce819`
  (`M10_handoff`) erfolgreich durchgeführt. Der zusätzliche Vergleich
  mit einer unabhängigen TX-Symbolfolge bleibt offen.
