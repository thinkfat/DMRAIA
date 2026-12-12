# Status der Modulationsanalyse

[Planrevision 1.1](../DMR_ANALYZER_DEVELOPMENT_PLAN.md) vom
12. Dezember 2026. Ausgangspunkt ist `dev_v2` bei
`0a1eed06cb26894619c6f49103986095e28c6193` (`v1.1.1`).
Der lokale Entwicklungsplan war bei Arbeitsbeginn unversioniert.

| Milestone | Status | Stand |
| --- | --- | --- |
| M0 · Repository-Audit und Baseline | PASS | Build, Regressionen und Replay-Messprotokoll für DMR und M17 abgeschlossen. |
| M0 · DB0FDA-Aufnahme | BLOCKED | Vorhandene Sidecars auf 438,3125 MHz identifizieren weder Sender noch Screenshot-Intervall. Eine eindeutig zugeordnete IQ-Datei samt Aufnahmeparametern fehlt. |
| M0 · Live-SDR-Baseline | BLOCKED | `--list-devices` meldet keine RTL-SDR-Geräte. Für M17 fehlt zusätzlich eine echte Signalquelle. |
| M1 · Symbolstatistik und linearer Fit | TODO | Wartet auf ausdrückliche Freigabe. |
| M2 · Symbolhistorienabhängige Statistik | TODO | Abhängig von M1. |
| M3 · Konditionierte Histogramme und Eye-Diagramme | TODO | Abhängig von M2. |
| M4 · DB0FDA-Replay und Diagnose | BLOCKED | Abhängig von M1–M3 und identifizierter Aufnahme. |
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
