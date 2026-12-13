# Status der Modulationsanalyse

[Planrevision 1.1](../DMR_ANALYZER_DEVELOPMENT_PLAN.md) vom
12. Dezember 2026. Ausgangspunkt ist `dev_v2` bei
`0a1eed06cb26894619c6f49103986095e28c6193` (`v1.1.1`).
Der lokale Entwicklungsplan war bei Arbeitsbeginn unversioniert.

| Milestone | Status | Stand |
| --- | --- | --- |
| M0 · Repository-Audit und Baseline | PASS | Build, Regressionen und Replay-Messprotokoll für DMR und M17 abgeschlossen. |
| M0 · DB0FDA-Aufnahme | PASS | Der Benutzer hat die lokale Aufnahme vom 5. Dezember 2026 eindeutig DB0FDA zugeordnet. Aufnahmeparameter stehen im Sidecar. |
| M0 · Live-SDR-Baseline | BLOCKED | `--list-devices` meldet keine RTL-SDR-Geräte. Für M17 fehlt zusätzlich eine echte Signalquelle. |
| M1 · Symbolstatistik und linearer Fit | PASS | Implementierung, automatisierte Abnahme und Linux-Replay-Performance für DMR und M17 abgeschlossen. |
| M1 · Visuelle Desktop-Abnahme | PASS | Der Benutzer hat die GUI-Sichtprüfung erfolgreich durchgeführt. Die Qt-Offscreen-Prüfung war ebenfalls erfolgreich. |
| M1 · Prüfung mit physischem RTL-SDR | PASS | Der Benutzer hat die Prüfung erfolgreich durchgeführt. |
| M2 · Symbolhistorienabhängige Statistik | TODO | Wartet auf Abschluss von M1 und ausdrückliche Freigabe. |
| M3 · Konditionierte Histogramme und Eye-Diagramme | TODO | Abhängig von M2. |
| M4 · DB0FDA-Replay und Diagnose | TODO | Aufnahme identifiziert. M2 und M3 sowie die Zuordnung des Screenshot-Intervalls stehen aus. |
| M5 · Protokollunabhängiger FM-Messpfad | TODO | Nach M4 oder dessen dokumentierter Blockierung. |
| M6 · FM-Oszilloskop und Rechteckabgleich | TODO | Abhängig von M5. |
| M7 · FM-Basisbandspektrum und Klirrfaktor | TODO | Abhängig von M5, GUI nach M6. |
| M8 · Manueller Modulationsfrequenzgang und Pegelsweep | TODO | Abhängig von M6 und M7. |
| M9 · Referenzrekonstruktion und Residualanalyse | TODO | Abhängig von M2, M5 und abgeschlossener oder blockierter M8-Abnahme. |
| M10 · Statische und dynamische Übertragungsfunktion | TODO | Abhängig von M9. |
| M11 · Automatisierung, Abschlussvalidierung und Dokumentation | TODO | Abhängig von M1–M10. |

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
  RTL-SDR erfolgreich abgeschlossen. macOS ist `NOT RUN`. DB0FDA ist als
  numerische Screenshot-Fixture geprüft.
  M2 benötigt als eigene Erweiterung zeitbezogene Beobachtungen und
  explizite Freigabe.

## DB0FDA-Aufnahme für M4

Der Benutzer bestätigte am 13. Dezember 2026 die Zuordnung der lokalen
Datei `dmr-iq-20261205-202910-947.cu8` zu DB0FDA. Laut Sidecar enthält
sie Raw-IQ im CU8-Format mit 256 kS/s. Kanalmitte sind 438,500 MHz,
Tunerfrequenz 438,596 MHz und DDC-Offset +96 kHz. Die konfigurierte
Kanalbandbreite beträgt 12 kHz, die Frequenzkorrektur +1 ppm. RF- und
IF-Verstärkung betragen 21,5 dB beziehungsweise 22 dB.

Die Datei enthält 43.220.992 IQ-Paare (168,832 s). Ihr SHA-256 lautet
`0df3abf4fa8fbdf21151f25dbe5e2858773ea1983df8e3c427929ce7badfef0f`.
Das Aufnahmeintervall der Screenshotwerte ist weiterhin offen. Die
Aufnahme liegt lokal im Workspace. Der diagnostische Replay gehört zu M4.
