# DMR Air Interface Analyzer – Entwicklungsplan

**Version:** 1.1 · 12. Dezember 2026  
**Adressat:** Codex / Implementierungsagent im bestehenden DMRAIA-C++17/Qt-6-Repository  
**Ziel:** Erweiterung des DMR-Analyzers zu einem reproduzierbaren Messinstrument für FM-Modulationsqualität und Senderdiagnose.

## 1. Auftrag und Arbeitsweise des Agenten

Dieses Dokument ist eine Implementierungsspezifikation, keine Aufforderung zu einem vollständigen Rewrite. Es sind die Milestones M0 bis M11 in der angegebenen Reihenfolge umzusetzen. Pro Arbeitsauftrag wird genau ein Milestone bearbeitet, sofern der Benutzer nicht ausdrücklich mehrere freigibt. Nach jedem Milestone wird ein überprüfbarer Zwischenstand vorgelegt und auf Freigabe des nächsten gewartet.

Verbindliche Regeln:

- Zuerst `AGENTS.md`, README, Build-Konfiguration, Tests und relevante Implementierung lesen. Lokale Repository-Vorgaben beachten. Keine hier nicht nachgewiesenen Klassen-, Datei- oder Build-Namen voraussetzen.
- Vor Änderungen `git status` und Ausgangsrevision erfassen. Fremde Änderungen nicht überschreiben, zurücksetzen oder löschen. Keine Commits, Pushes oder Installation von Systempaketen ohne entsprechende Freigabe.
- Bestehende Architektur, Bibliotheken, Coding Style und Build-System wiederverwenden. Neue Abhängigkeiten nur begründet und nach Freigabe.
- Vor Implementierung eines Milestones konkrete betroffene Dateien, Datenflüsse, Tests und Abnahmekriterien benennen. Kleine, nachvollziehbare Änderungen bevorzugen.
- Tests tatsächlich ausführen; Ergebnisse mit Befehlen, Exitcodes und Messwerten dokumentieren. Nicht ausgeführte Tests ausdrücklich als `NOT RUN` kennzeichnen. Hardwaretests nicht durch synthetische Tests als bestanden deklarieren.
- Bei fehlender Hardware, Aufzeichnung oder anderer Voraussetzung den unabhängig umsetzbaren Teil abschließen; betroffene Abnahme als `BLOCKED` markieren. Keine Testdaten oder Messwerte erfinden.
- Keine ungefragten Änderungen an Firmware, Repeater, TX-Hardware oder DMR-Replay-Repository. Dieses Vorhaben ist empfangsseitig.
- Numerische Toleranzen in diesem Dokument sind vorgeschlagene Engineering-Abnahmekriterien, keine ETSI-Konformitätsgrenzen. Änderungen daran begründen und vor Verwendung abstimmen; Tests nicht nachträglich auf beobachtete Fehlerwerte zuschneiden.

### 1.1 Statusführung und Übergabe

Eine Markdown-Statusdatei `docs/modulation-analysis-status.md` anlegen (Pfad an Repository-Konvention anpassen). Je Milestone: `TODO`, `IN PROGRESS`, `PASS`, `BLOCKED` oder `FAIL`; Ausgangsrevision, geänderte Dateien, Testbefehle, Soll/Ist, offene Punkte und nächste Schritte. `PASS` erst bei erfüllten Pflichtkriterien einschließlich vereinbarter manueller Abnahme. Unabhängig blockierte Teilaufgaben können getrennt ausgewiesen werden. Am Ende jeder Sitzung einen kurzen Übergabebericht liefern.

## 2. Ausgangslage und Motivation

Der bestehende native C++/Qt-Analyzer unterstützt SDR- und IQ-Dateiquellen, DMR-Synchronisation, Timing Recovery, Eye-Diagramm, Symbolhistogramm, RF-Spektrum, Waterfall, getrennte Timeslots und Audio-Decodierung. RF-, DSP- und GUI-Verarbeitung sind entkoppelt; SIMD-Optimierungen haben im zuletzt berichteten Live-Test die CPU-Last der Threads auf unter 10 % reduziert. Diese Angaben zum Livebetrieb sind Ausgangskontext; M0 reproduziert sie, soweit die Hardware verfügbar ist.

DB0FDA verwendet einen T7F-Sender mit Zweipunktmodulation. Ein DB25-D PRO zeigt bei dessen Empfang IDs, aber keine Sprachwiedergabe; ein AT-D890UV und der Software-Analyzer dekodieren das Signal. Ziel ist die Wiederherstellung der senderseitigen Systemreserve, nicht lediglich eine tolerantere Dekodierung. Die Ursache ist noch nicht nachgewiesen.

### 2.1 Repository-spezifischer Ausgangspunkt (master)

Repository: https://github.com/thinkfat/DMRAIA/tree/master . Die vorangegangene öffentliche Repository-Sichtung (57 angezeigte Commits, kein festgehaltener Commit-Hash) ist Grundlage dieser Revision, nicht Ersatz für M0. Der lokale Checkout hat Vorrang; Abweichungen dokumentieren. Keine Klassen oder CLI-Optionen allein aufgrund dieser Beschreibung neu anlegen.

| Vorhandene Komponente | Vorgabe für die Erweiterung |
|---|---|
| `dmr_core` (C++17) | Gemeinsame, Qt-unabhängige Messalgorithmen |
| `dmr_analyzer` (Qt 6) | Bestehende GUI erweitern, keine zweite Anwendung |
| `dmr_replay` | Bestehende CLI, Messwert- und Checkpoint-Exports ausbauen |
| `src/modulation.hpp`, `src/modulation.cpp` | `dmr::Modulation`, `ToneLevels`, `ModulationReading` erweitern |
| `RawFrontend`, `ChannelFrontend` | Vorhandene DDC-, Filter-, Resampling- und FM-Stufen nutzen |
| DMR und M17 | Protokollparameter aus bestehendem Profil beziehen |
| CMake, GNU Make, GitHub Actions | Beide Build-Wege und Linux/macOS-Kompatibilität erhalten |
| Bestehende Tests und IQ-Referenzen | Weiterverwenden; nicht zur Anpassung an neue Ergebnisse überschreiben |

Quellen im Repository: `README.md`, `Receiver.md`, `CMakeLists.txt`, `src/modulation.hpp`, `src/modulation.cpp`; weitere Dateien anhand des lokalen Checkouts ermitteln. Die bisherige Sichtung ergab folgende Details, die M0 ausdrücklich bestätigt oder korrigiert:

- RawFrontend liefert einen schmalbandigen und einen synchronisierten breitbandigen IQ-Zweig (je 64 kS/s); ChannelFrontend liefert FM in Hz bei 48 kS/s vor dem RX-Matched-Filter. Wide IQ hat laut Dokumentation einen Cutoff von 21 kHz; Filterdefinition und tatsächlichen Durchlassbereich prüfen.
- RX-Filter RRC 0.2, RC 0.5 und Bypass sind verfügbar. Die bisherigen Eye- und Decision-Level-Werte stammen aus der gefilterten Symbolstufe, nicht unmittelbar aus dem rohen FM-Signal.
- Modulation bestimmt bereits individuelle Cluster iterativ, verfügt über symmetrischen Fit, Asymmetrie und RMS-Fehler. Beobachtete Defaults: Fenster 256 Symbole, Schritt 64, Mindestcount 9, bis zu fünf Iterationen, Histogrammring 512. Diese Defaults nicht ohne Freigabe verändern.
- Die beobachtete Schnittstelle `bool symbol(float deviation)` übermittelt keine explizite Kontiguität oder Symbolidentität. M2 benötigt zusätzliche Metadaten vom realen Timing-/Decoderpfad.
- Bestehende CSV-, Histogramm- und DSP-Checkpoint-Exports sowie synthetischer M17-IQ-Generator und Blockgrößentests sind wiederzuverwenden.

### 2.2 Referenzmessung DB0FDA

Werte aus dem bereitgestellten Screenshot (keine IQ-Datei Bestandteil dieses Dokuments):

| Messgröße | Wert |
|---|---:|
| Eingestellte Kanalmitte | 438,312500 MHz |
| RX-Bandbreite | 12000 Hz |
| Geschätzter Carrier Offset | −1087,5 Hz |
| Sync-Korrelation | 0,996 |
| Sync BER / Voice BER | 0,00 % / 0,63 % |
| Channel SNR | 33,1 dB |
| Symbol-Fit inner / outer | 701,1 / 2103,3 Hz |
| RMS-Abweichung (bestehende Definition) | 241,9 Hz / 0,345 relativ |
| Decision Levels −3, −1, +1, +3 | −1921,4; −917,3; +624,7; +2214,0 Hz |
| Benachbarte Abstände | 1004,1; 1542,0; 1589,3 Hz |
| Pair-center asymmetry (bestehende Definition) | −292,6 Hz |
| OBW99 | 7,86 kHz |

Die drei oberen Symbolmittelwerte lassen sich mit einem linearen Gain von ca. 1,208 beschreiben. Der negative äußere Symbolwert liegt rund 569 Hz über der Extrapolation dieser Geraden. Das ist ein Indiz für einseitige Kompression, aber kein Beweis für statisches Clipping. Pulsformung, ISI, Timing, Empfangsfilter und Fehlklassifikation können die Statistik beeinflussen. Der gemessene Carrier Offset enthält möglicherweise SDR-Frequenzfehler und Schätzbias. Bestehende Metriken nicht ungeprüft als normgerechte Modulationsmessungen interpretieren.

## 3. Architektur und verbindliche Messkonventionen

```text
IQ-Quelle -> DDC / Kanalfilter -> FM-Diskriminator -> bestehender DMR-Pfad
     |                                     |         Timing / Symbolreferenz
     +-> optional separater Messfilter ----+--> FM-Messpfad / Statistik
                                                -> begrenzte Snapshots -> GUI
```

Das Diagramm ist funktional, nicht als vorgegebene Klassenstruktur zu verstehen. Der unabhängige FM-Pfad benötigt ggf. einen eigenen Diskriminator hinter seinem Messfilter. Vorhandene Stufen dürfen geteilt werden, wenn Bandbreite, Latenz und Semantik identisch sind.

- Diskriminator: `f[n] = Fs/(2*pi) * arg(z[n] * conj(z[n-1]))`, in Hz relativ zur dokumentierten DDC-Mitte; Fs ist die tatsächliche Rate an dieser Stufe. Erstes Sample nach Reset ungültig. Phasendifferenzen außerhalb des eindeutigen Bereichs nicht als korrekte Frequenz interpretieren.
- Datenstufen ausdrücklich unterscheiden: `raw_fm_hz` (nach definiertem Messfilter, vor Korrekturen), `symbol_sample_hz` (am dokumentierten Sampling-/Filterpunkt, ohne adaptive Skalierung), `decoder_normalized` (nur Dekodierung). Bestehende Offsetkorrekturen nur mit dokumentierter Rückrechnung für Messungen nutzen.
- Nominale DMR-Levels in aufsteigender Frequenz: −1944, −648, +648, +1944 Hz; Symbolrate 4800 Bd, Ts = 1/4800 s. Für M17 und künftige 4FSK-Protokolle ausschließlich die verifizierten Nominalwerte, Pulsformung und Symbolrate des vorhandenen Protokollprofils verwenden. Keine DMR-Konstanten im gemeinsamen Messalgorithmus. Dibit-Mapping und Polarität anhand vorhandener Implementierung/Referenztests verifizieren.
- Messzeit über Sampleindex und Rate, nicht GUI-Wanduhr. Verzögerungen, Resampling, Gruppenlaufzeit und Diskriminator-Halbsamplebezug bei Referenzvergleich berücksichtigen.
- Physikalischer Carrier Offset, Fit-Offset und Anzeige-DC-Offset sind verschiedene Größen. Ohne unmodulierten Referenzträger bzw. bekannte Symbolfolge bleibt Carrier Offset eine Schätzung.
- RF-Gating auf Signalenergie und optional Amplitudenqualität, nicht grundsätzlich DMR-Sync. DMR-Statistiken nur aus gültigen Symbolfenstern. Kein Mischen über Signalunterbrechung, Tune, Rate-/Filterwechsel, Replay-Seek, Start/Stop oder verlorene Samples hinweg.
- DMR-Messungen pro Timeslot optional getrennt; nie Symbolnachbarschaften über nicht zusammenhängende Burstgrenzen konstruieren. Bei kontinuierlich nachgewiesenem Symbolstrom kann separat slotübergreifend ausgewertet werden.
- Fehlerhafte/fehlende Werte als ungültig bzw. JSON `null` darstellen, nicht als Nullmessung. Counts, Messdauer, Datenqualität und verwendete Parameter anzeigen.
- Messfenster, Filter, Referenzmodell, Normalisierung und Klassifikationsmethode exportieren. Keine adaptive Entzerrung oder Gain-Korrektur in der physikalischen Messung verstecken.
- Messpfad unabhängig von Qt testbar halten; bestehendes DSP-Modul erweitern, nicht duplizieren. Keine GUI-Aufrufe, I/O oder unbeschränkte Speicherallokation im Echtzeitpfad.

## 4. Milestones

### M0 – Repository-Audit und reproduzierbare Baseline

**Aufgaben:** Build- und Testverfahren ermitteln; DSP-Datenfluss samt Raten, Filterbandbreiten, Timingreferenzen, Symbolwerten und vorhandenen Messdefinitionen dokumentieren. Prüfen, ob bestehende Testgeneratoren und Replay-Metadaten verwendbar sind. Bestehende Konfigurationsschlüssel und GUI-Layout erfassen. CPU pro Thread, Overruns, Durchsatz, Speicher und Messwerte für einen festen Replay-Test und, falls verfügbar, Live-SDR erfassen. Reproduzierbaren synthetischen Test-Harness und Statusdatei vorbereiten, soweit nicht vorhanden. Keine funktionalen Änderungen am Decoder.

**Abnahme:** Baseline-Build erfolgreich; bestehende Tests dokumentiert; Datenfluss mit realen Dateien/Symbolen beschrieben; reproduzierbarer Testbefehl und Baseline-Messprotokoll vorhanden. Fehlende DB0FDA-IQ-Datei oder Hardware gesondert markieren. Vor M1 bestätigen, welche Symbolabtastwerte tatsächlich für Messungen geeignet sind.

**Repository-Prüfung in M0:** Lokalen Commit-Hash, tatsächliche Signaturen und Aufrufer von `Modulation::symbol`, `ToneLevels`, `ModulationReading`, `RawFrontend` und `ChannelFrontend` erfassen. Vorhandene Fits und deren Gewichtung, Zentrierung, Klassifikationsverfahren, Window/Hop und Resetverhalten dokumentieren. Mapping von IQ-, FM- und Symbolzeitachsen einschließlich Filterlatenz bestimmen. Bestehende CLI-Hilfe und Exportformate protokollieren. Folgende Befehle sind ein aus der Repository-Sichtung abgeleiteter Startpunkt; tatsächliche Optionen lokal prüfen:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
    -DDMR_BUILD_GUI=ON -DDMR_REFERENCE_DIR="$PWD/tests/reference"
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Zusätzlich den dokumentierten GNU-Make-Build prüfen. Fehlende Referenzdaten separat ausweisen. Vorhandene Checkpoint-Toleranzen (bei der Sichtung 0,03 Hz für bestimmte Signale) unverändert lassen. Baseline für DMR **und** M17 erfassen. M0 ist ein Audit, keine Neuimplementierung vorhandener Infrastruktur.

### M1 – Erweiterte Symbolstatistik und linearer Fit

**Abhängigkeit:** M0.

**Implementierung:** Bestehende `dmr::Modulation` und ihre Clusterzuordnung erweitern. Keine konkurrierende adaptive Entscheidung oder Änderung der bestehenden Decoder-Schwellen. Vorhandenen symmetrischen Fit erhalten; den neuen gleichgewichteten affinen Fit eindeutig separat benennen, sofern die bisherige Definition abweicht. Neue Felder in `ModulationReading` bzw. bestehendem Snapshot-Typ ergänzen. Für jedes der vier Symbolcluster Count, Mittelwert, Stichproben-Standardabweichung (n−1), optional Quantile berechnen. Online-Akkumulation numerisch stabil (z. B. Welford). Für das ausgewählte Messfenster die drei Abstände `d[i]=mu[i+1]-mu[i]` und Abweichung `100*(d[i]/(x[i+1]-x[i])-1) (DMR: 1296 Hz)` ausgeben. Fit `mu[i]=b+g*x[i]+e[i]`, mit nominalen x und gleich gewichteten Clustermittelwerten; standardmäßig alle vier Punkte, optional explizit gewählte Teilmenge (mindestens zwei verschiedene Level; bei zwei Punkten fehlende Residual-Freiheitsgrade anzeigen). Residuen immer für alle verfügbaren Level ausgeben; ausgeschlossene Punkte kennzeichnen. `g` in linear, Prozentabweichung und `20*log10(g)` für g>0; sonst ungültig. `RMS_NL=sqrt(mean(e[i]^2))` über alle vier verfügbaren Level, getrennt von bestehendem RMS-Modulationsfehler. `Q[i]=d[i]/(sigma[i]+sigma[i+1])`, bei nicht belastbarer Varianz ungültig, keine BER-Interpretation. Pair-center asymmetry als bestehende Metrik erhalten und Definition dokumentieren; optional explizit `(mu[-1]+mu[+1]-mu[-3]-mu[+3])/2` als getrennt benannte Größe, falls Definition abweicht.

**GUI:** Bestehenden DMR-Tab erhalten; Detailpanel für Levels, Counts, Streuung, Abstände und Residuen, Fit-Auswahl (alle vier / benutzerdefiniert), Reset und Messfenster. Bestehende geglättete Anzeigen nicht mit Rohstatistik vermischen. Mindestanzahl standardmäßig 30 pro Cluster als zusätzliche Anzeige-Qualitätsschwelle, konfigurierbar; unterhalb als vorläufig kennzeichnen. Nicht mit dem bestehenden Mindestcount für die Clusterberechnung verwechseln; bei Bedarf separate längere Akkumulationsfenster anbieten.

**Tests:** Reine Statistiktests mit exakt vorgegebenen Leveln, unterschiedlichen Counts, fehlenden Clustern und Nullvarianz. Ideal: g=1, b=0, Residuen=0. Gain 0,8/1,2 und Offset ±1000 Hz unabhängig wiederfinden (direkte Eingabedaten: absolute Fehlertoleranz 1e-6 für g, 0,01 Hz für b/Residuen). DB0FDA-Screenshotwerte als numerische Fixture: Abstände innerhalb 0,1 Hz, Fit über obere drei g≈1,2081 (±0,001), Residuum negatives äußeres Level ca. +569 Hz (±1 Hz). Synthetischer End-to-End-IQ-Test bei hohem SNR mit M0-verifiziertem Pulse-Shaping/Filter, Ziel Gainfehler ≤1 Prozentpunkt und Offsetfehler ≤10 Hz; Referenzfilterbias separat charakterisieren.

**Abnahme:** Tests bestanden, GUI plausibel, bestehende Decoder- und Replay-Tests unverändert erfolgreich.

### M2 – Symbolhistorienabhängige Statistik

**Abhängigkeit:** M1.

**Implementierung:** Die bisherige wertbasierte Schnittstelle `symbol(float deviation)` nicht als Nachweis zeitlicher Nachbarschaft verwenden. Aus dem Timing-/Protokollpfad eine strukturierte Beobachtung ableiten, beispielsweise `SymbolObservation { sample_index, fractional_sample, segment_id, deviation_hz, symbol_level, confidence, protocol, slot }`. Namen/Typen an vorhandene Klassen anpassen. `segment_id` bei jeder Diskontinuität wechseln; Symbolordinal oder Timingreferenz zur Kontiguitätsprüfung nutzen, nicht bloß Aufrufreihenfolge. Klassifikation (bekannt, korrigiert, hard-decision, unsicher) explizit kennzeichnen und nicht fälschlich als TX-Ground-Truth bezeichnen. DMR-Slotinformation optional für M17. Bestehende API bei Bedarf als Adapter erhalten, ohne historische Nachbarschaften zu erfinden. 4×4-Matrix mit Zeilen Vorgängersymbol, Spalten aktuelles Symbol. Zusätzlich 4×4×4-Tensor mit Indizes Vorgänger, aktuell, Nachfolger; Nachfolger erfordert Verzögerung um ein Symbol. Für jede Zelle Count, Mittelwert, Standardabweichung, Residuum zum nominalen Level und zum unbedingten Mittelwert des aktuellen Symbols. Optional Run-Length-Klassen 1, 2, 3, 4–7, ≥8 gleiche Symbole. Zeitliche Kontiguität prüfen, ungültige Samples nicht überbrücken. Separate Statistik pro TS bzw. gemeinsame Statistik über gültige Beobachtungen. Keine Allokation pro Symbol.

**Tests:** Exakte Symbolfolgen mit bekannten Counts, Sequenzabbruch, Slotwechsel und Reset. Statisches Modell auf direkter Symbolebene `y=max(-1920,1.2*x)` ergibt innerhalb eines aktuellen Levels keine systematische Historienabhängigkeit. Dynamisches Modell `y[n]=0.8*x[n]+0.2*x[n-1]` ergibt bei festem aktuellen Symbol unterschiedliche Zeilen mit exakt bekannten Differenzen. Bei realistischem IQ/Pulse-Shaping zusätzlich einen idealen Referenzlauf zur Quantifizierung der normalen bedingten ISI durchführen.

**Abnahme:** DMR- und M17-Profiltests, identische Ergebnisse bei variierter Eingabeblockgröße; alle Counts korrekt; direkte Modelltests innerhalb 0,01 Hz; keine Historienbildung über Lücken; exportierbare Matrix und Tensor. Keine Behauptung, dass bedingte Statistik allein eine eindeutige physikalische Ursachenidentifikation leistet.

### M3 – Konditionierte Histogramme und Eye-Diagramme

**Abhängigkeit:** M2.

**Implementierung:** Bestehende Eye-/Histogramm-Datenpfade und GUI-Komponenten erweitern; deren Samplezeitbezug vor Implementierung prüfen. Transition-Matrix mit wählbarer Darstellung (Mittelwert, Residuum, Standardabweichung, Count); feste Achsenreihenfolge −3, −1, +1, +3. Zellen mit geringer Stichprobe sichtbar markieren. Auswahl eines Vorgänger-/Aktuell-/Nachfolgerfilters, jeweils `Any` möglich. Eye- und Histogrammansicht auf die ausgewählte Kohorte beschränken, unbedingte Ansicht als Default und jederzeit wiederherstellbar. Filter nur auf Darstellung/Messkohorte anwenden, niemals auf Decoder. Eye-Fenster und Zeitpunkt des Entscheidungssamples explizit markieren; Daten zeitlich korrekt mit Symbolreferenz verknüpfen. Begrenzte Dichtebuffer statt unbegrenzter Trace-Speicherung; bei Filterwechsel keine alten Daten als neue Kohorte anzeigen.

**Tests:** Synthetische Folge mit bekannter Kohorte; gezeigte Counts mit M2 abgleichen; Filterwechsel, Reset, Stop/Start, Replay-Seek und beide Slots testen. Visueller Test bei laufender Analyse, keine GUI-Blockade oder Überläufe.

**Abnahme:** Jede Auswahl liefert korrekte Kohorte, Achsen und Counts; `Any` stellt Gesamtdarstellung wieder her. GUI-Abnahme durch Benutzer.

### M4 – DB0FDA-Replay und diagnostischer Bericht

**Abhängigkeit:** M1–M3. Benötigt reale IQ-Datei und korrekte Aufnahmeparameter vom Benutzer.

**Implementierung/Auswertung:** Identischen Ausschnitt mehrfach mit unveränderten Parametern abspielen. Alle vier Levels, drei Abstände, Fit, Matrix/Tensor, bedingte Eye-Diagramme und Run-Length-Auswertung erfassen. Falls verfügbar sauberes Referenzsignal (z. B. DB0HTV/Hotspot) unter vergleichbaren Bedingungen auswerten. Faktorieller Sweep über RX-Filter RRC 0.2 / RC 0.5 / Bypass und Kanalbandbreiten 10/12/14/16 kHz (nur unterstützte Einstellungen). Je Kombination identisches IQ-Intervall und vorhandene Mess-/Checkpoint-Exports verwenden; gültige Symbolanzahl, Timing, BER und tatsächlichen Filterfrequenzgang dokumentieren. Bypass ist keine ISI-freie Referenz; für jede Filterkombination möglichst auch ideales synthetisches DMR auswerten. Beispiel, Optionen und Aufnahmeparameter lokal verifizieren:

```sh
build/dmr_replay recording.cu8 --raw-rate 256000 --raw-format cu8 \
    --tuner-offset 96000 --channel-bw 12000 --rx-filter rrc-0.2 \
    --measurements results/rrc --checkpoints results/rrc-dsp
```

Die angegebenen Aufnahmeparameter sind nur Beispiele, nicht Metadaten der DB0FDA-Datei. CLI-Hilfe verwenden.  Unterschiede zwischen statischer Kompression, dynamischer ISI, Timing-/Filtereffekten und Klassifikationsbias diskutieren. Carrier Offset nicht ohne Kalibrierung dem Sender zurechnen. Ausreichende Counts je Kohorte angeben.

**Abnahme:** Markdown-/JSON-Bericht mit reproduzierbaren Kommandos oder GUI-Einstellungen, Aufnahmedaten, Tabellen und klarer Trennung von Befund und Hypothese. Bei fehlender Aufnahme `BLOCKED`; Screenshotwerte ersetzen keine Replay-Analyse. Kein bestimmtes Diagnoseergebnis als PASS-Voraussetzung verlangen.

### M5 – Protokollunabhängiger FM-Messpfad

**Abhängigkeit:** M0; regulär nach M4 bzw. dessen dokumentierter Blockierung.

**Implementierung:** Zuerst bestehenden FM-Ausgang des `ChannelFrontend` vor dem RX-Filter als schmalbandigen Messabgriff wiederverwenden. Zweiten, optionalen FM-Diskriminator am vorhandenen Wide-IQ-Zweig ergänzen; keinen parallelen RawFrontend/DDC neu implementieren. Bestehenden Spectrum-Pfad nicht verändern. Sind zusätzliche Messbandbreiten nötig, vorhandene Filter-/Resampling-Bausteine wiederverwenden und separat konfigurieren; bei festem Wide-Filter dessen tatsächliche Bandbreite anzeigen, keine nicht vorhandene Einstellbarkeit vortäuschen. Wide-Pfad bevorzugt für THD/Rechteck, sofern Nachbarkanäle und Filtergrenzen es zulassen. Separater aktivierbarer Messzweig mit dokumentierter Messrate; keine Abhängigkeit von DMR-Sync. Vorhandene RF-/IQ-Daten wiederverwenden. FM-Diskriminator in Hz, Signalenergie-Gating, gültige Sampleintervalle und Metadaten. Ringbuffer mit fester Kapazität, begrenzte Snapshots; bei Überlauf Verlustzähler und Diskontinuität. Standardmäßig DMR-Pfad unverändert; FM-Modus darf DMR optional deaktivieren, falls explizit gewählt. Keine Änderung der DMR-Filterparameter durch FM-Bandbreiteneinstellung. Bandbreite aus maximalem Hub und interessierenden Modulationsfrequenzen ableiten; Carson-Regel als Orientierung, tatsächlichen Filterbias durch Tests bestimmen. Bei unzureichender Rate/Bandbreite Warnung oder ungültige Messung, nicht stillschweigend Ergebnisse liefern.

**Tests:** Unmodulierter komplexer Träger mit Offset 0, ±1000, ±2500 Hz; FM-Sinus 100 Hz und 1 kHz bei bekannten Hüben (z. B. 500/2000 Hz); mehrere unterstützte Raten und Blockgrößen. Für noisefreie IQ-Tests im kalibrierten Durchlassbereich Offsetfehler ≤1 Hz, RMS-Hubfehler ≤1 %. Gating, Dropouts, Filterwechsel und Neustart prüfen.

**Abnahme:** FM-Messungen ohne DMR-Sync korrekt; deaktivierter Messpfad verursacht keine signifikante Mehrlast; Decoder-Regressionssuite bestanden.

### M6 – FM-Oszilloskop und Rechteckabgleich

**Abhängigkeit:** M5.

**Implementierung:** Neuer FM-Tab mit Zeitdiagramm (Hz gegen Sekunden), Zeitbasis 50 µs/div bis 1 s/div soweit Datenrate/Buffer erlauben, skalierbarer Y-Achse, Auto-/Manual-Offset und DC/AC-Anzeige. AC-Kopplung als explizite Mittelwertentfernung oder dokumentierter Hochpass; Rohdaten unverändert. Trigger Free Run, Rising, Falling, optional DMR Sync; einstellbare Schwelle, Hysterese, Pretrigger, Holdoff. Modi Continuous, Normal, Single; Single hält letzten vollständigen Trace. Mittelung nur auf trigger-synchron ausgerichteten Traces gleicher Konfiguration. Min/max-Peak-Erhalt bei GUI-Decimation.

**Messgrößen:** positiver/negativer Hub relativ zu expliziter Referenz, Peak-to-Peak, RMS (DC-Anteil separat), Frequenz; für periodische Rechtecke High-/Low-Plateau, 10–90 % Rise/Fall, Overshoot relativ zum Plateau-Sprung, Settling Time (z. B. ±2 % des Sprungs für verbleibendes Plateau), Droop/Plateau-Slope. Messfenster und Plateau-Definition dokumentieren; bei ungeeigneter Signalform ungültig. Default Plateau-Messbereich mittlere 40 % jeder Halbperiode; Einschwingmessung separat.

**Tests:** FM-Sinus und 100-Hz-Rechteck, bekannte Offset- und Sprunghöhen, verzögerte/exponentielle Flanken und Überschwingen. Numerische Tests auf Basisbandebene: Hubfehler ≤1 %, Zeitmessung innerhalb max(2 Samples, 2 % des Sollwerts), Frequenz ≤0,1 %. End-to-End-IQ-Test mit ausreichend breitbandigem Messfilter. GUI-Tests für Trigger, Single-Hold und Reset.

**Abnahme:** Ein 100-Hz-Rechteck kann mit brauchbarer Plateau- und Überschwingmessung dargestellt werden. Praktischer T7F-Abgleich bleibt separater Hardwaretest; keine Senderverstellung durch Agenten.

### M7 – FM-Basisbandspektrum und Klirrfaktor

**Abhängigkeit:** M5, GUI nach M6.

**Implementierung:** FFT des reellen FM-Diskriminatorsignals, nicht des HF-IQ-Spektrums. Frequenzachse 0 bis Fs/2; konfigurierbare FFT-Länge, Fenster (Hann als Default), Mittelung, DC-Behandlung. Einseitige RMS-Amplituden-/Leistungsnormalisierung dokumentieren, Fenster-Coherent-Gain und ENBW korrekt berücksichtigen. Grundfrequenz manuell oder automatisch mit Qualitätsprüfung; harmonische Amplituden durch geeignete Mehrbin-Integration mit Fensterkorrektur oder Sinusfit bestimmen. Ausgabe A1 in Hz RMS, H2…HN in dBc, THD in Prozent `100*sqrt(sum(Ak^2,k>=2))/A1`; N und gültige Bandbreite angeben. THD+N optional, nur mit dokumentierter Rauschbandbreite und DC-/Grundwellenentfernung. Kein Ausweis von nicht erfassbaren Harmonischen als 0. dBc bezieht sich hier auf die Basisbandgrundwelle.

**Tests:** 1-kHz-Sinus mit H2=5 % und H3=2 % ergibt THD=5,385 % (±0,1 Prozentpunkte), H2≈−26,02 dBc, H3≈−33,98 dBc (±0,3 dB); binzentrierte und nicht binzentrierte Frequenzen testen. Noisefreier reiner Sinus: THD <0,1 % in direkter Basisbandfixture. End-to-End-IQ-Eigenklirr messen und dokumentieren; bei unzureichender Messbandbreite Ergebnis als bandbegrenzt kennzeichnen.

**Abnahme:** Reproduzierbare FFT-/THD-Werte, korrekte Skalierung und sichtbare Harmonikmarker; keine Verwechslung mit RF-dBFS/Hz.

### M8 – Manueller Modulationsfrequenzgang und Pegelsweep

**Abhängigkeit:** M6, M7.

**Implementierung:** Benutzer erfasst bei extern konstant gehaltenem NF-Eingangspegel einen Messpunkt nach Einschwingen; automatische Frequenz-/Hub-/THD-Erfassung aus FM-Pfad. Felder für tatsächlich gemessene oder eingegebene NF-Spannung, Frequenz, Hub RMS, Peaks, H2/H3, THD, Carrier-Schätzung, Bandbreite und Zeit. Eingangspegel ohne Messung als nominal kennzeichnen. Punkte hinzufügen, löschen, wiederholen und exportieren. Logarithmische Frequenzachse und relative Verstärkung `20*log10(A1/Aref)` bei konstantem Pegel; bei bekannten Eingangsspannungen optional Hz/V. Referenzpunkt explizit wählen (Default 1 kHz falls vorhanden). Messvorschlag 20, 50, 100, 250, 500, 700, 1000, 2400, 4800, 8000 Hz, nur innerhalb kalibrierter Bandbreite. Amplitudensweep ebenfalls als Datensatz erfassbar. Kein absoluter Phasengang ohne synchron erfasste Eingangsreferenz.

**Tests:** Synthetischer bekannter Tiefpass erster Ordnung und Gain-Modell; relative Amplitude an gültigen Messpunkten ±0,3 dB; Wiederholung, Export und Import/Weiterverwendung testen. Für zu geringe SNR oder ungültige Harmonische Qualitätsstatus übernehmen.

**Abnahme:** Vollständiger manueller Sweep ohne DMR-Sync möglich, numerische Ergebnisse exportierbar und reproduzierbar.

### M9 – Referenzrekonstruktion und Residualanalyse

**Abhängigkeit:** M2, M5; M8 abgeschlossen oder blockiert.

**Implementierung:** Protokollspezifische Referenzprofile für DMR und M17; bestehende Generatoren und Profildefinitionen prüfen. Nominale DMR-Pulsform aus vorhandener verifizierter Implementierung oder dokumentierter unabhängiger Referenz ableiten. Keine ungeprüfte Annahme eines beliebigen RRC/RC-Filters. Rekonstruktion aus bekannten TX-Symbolen (bevorzugt), sicher bekannten Sync-Sequenzen oder ausreichend zuverlässig dekodierten Symbolen. Unsichere Symbole und Filtertransienten um Lücken ausschließen. Zeitbasis/Rate und Fractional Delay ausrichten; Offset und Gain als explizite Fitparameter. Empfangsfilter und Diskriminatorwirkung durch kalibriertes Referenzmodell berücksichtigen; bei FM nicht pauschal einen linearen NF-Filter mit dem komplexen RF-Filter gleichsetzen. Residualsignal `y-(b+g*x_aligned)` in Hz, sowohl absolute als auch normalisierte RMS-Werte mit ausdrücklich definierter Bezugsgröße (z. B. 648 Hz) ausgeben. Rohvergleich und kompensierten Vergleich getrennt darstellen. Kein adaptives Equalizing vor der primären Qualitätsmessung.

**Tests:** Unabhängig generierte ideale IQ-Referenz, bekannte Fractional Delays, Gain/Offset und absichtlich verfälschte Symbole. Noisefreier Test auf ideal kompatibler Basisbandebene: Residual RMS <1 Hz; IQ-End-to-End-Ziel <1 % von 648 Hz nach verifizierter Modellierung im gültigen Messbereich. Falls die Baseline das Ziel physikalisch nicht zulässt, Ursachen quantifizieren und Abnahmekriterium vor weiterer Implementierung vereinbaren. Keine zirkuläre Validierung allein mit demselben Generator wie der Rekonstruktionscode. Für M17 dieselben Testkategorien mit dessen Profilwerten und unabhängig bestätigter Pulsform wiederholen.

**Abnahme:** Zeitlich deckungsgleiche Referenz-/Mess-/Residualansicht, bekannte Fehler werden wiedergefunden, ungültige Bereiche klar markiert.

### M10 – Identifikation statischer und dynamischer Übertragungsfunktion

**Abhängigkeit:** M9.

**Implementierung:** Scatterplot Referenz-Hub gegen gemessenen Hub; Binning mit Count, Mittelwert, Quantilen und Streuung. Aufsteigende/absteigende Signalflanken separat darstellbar. Optional Fit einfacher statischer Modelle (linear, quadratisch/kubisch, piecewise clipping), Modellparameter und Residualfehler auf getrennten Fit-/Validierungssegmenten. Dynamische Schätzung mit Welch-Spektren: `H=S_yx/S_xx`, mit `S_yx=E[Y*conj(X)]`; Kohärenz `|S_yx|²/(S_xx*S_yy)`. Nur ausreichend angeregte Frequenzbins ausgeben; Schwellen für Referenzleistung, Kohärenz und Segmentzahl dokumentieren. Phase und Gruppenlaufzeit `-d(phi)/d(2*pi*f)` nur in zusammenhängenden gültigen Bereichen; entfernte Laufzeit separat ausweisen. Bei nichtlinearen Signalen H als beste lineare Approximation unter der gegebenen Anregung bezeichnen, nicht als eindeutige physikalische Senderübertragungsfunktion. Optional Vergleich mit statisch korrigierter Referenz, klar gekennzeichnet.

**Tests:** Einseitiges Clipping und quadratische Kennlinie mit bekannten Parametern; gut angeregte Bins eines synthetischen linearen Filters: Betrag ±0,5 dB, Phase ±5° nach bekannter Laufzeitkorrektur; Kohärenz nahe 1 im noisefreien Fall. Mischmodell und Rauschen zur Prüfung von Modellgrenzen. Kein Fit über unzureichend angeregte Bereiche extrapolieren, ohne ihn sichtbar zu kennzeichnen.

**Abnahme:** Statische Kennlinie und dynamische Schätzung mit Qualitätsindikatoren; bei vorhandenen DB0FDA-Daten Vergleich mit M4 und dokumentierte Hypothesen. Keine eindeutige Trennung von Sender, Kanal und SDR ohne zusätzliche Kalibrierung behaupten.

### M11 – Automatisierung, Abschlussvalidierung und Dokumentation

**Abhängigkeit:** M1–M10 (blockierte Hardwareteile separat).

**Implementierung:** Optionaler SCPI-Adapter für externen Generator (USBTMC/TCP), erst nach Auswahl realer Hardware/Protokoll; Mock-Adapter und manuelle Alternative bereitstellen. Sweep-Konfiguration, Abbruch, Timeout, definierte Einschwingzeit, Wiederholung, Metadaten. Kein automatisches Keying oder Ansteuern eines Senders ohne gesonderte Freigabe. Bei Fehler keine Messpunkte als gültig ausgeben. Export-/Import-Schema finalisieren, README mit Messmodi, Beispielen, Einheiten, Einschränkungen und Diagnoseablauf aktualisieren. Abschließende Regression und Performancevergleich zu M0.

**Abnahme:** Mock-Sweep reproduzierbar, Abbruch/Timeout getestet, vollständiger Export, alle automatisierten Tests bestanden; Live- und GUI-Abnahme dokumentiert. Physischer Generator-/T7F-Test nur bei vorhandener Hardware. Schlussbericht nennt sämtliche verbleibenden Einschränkungen.

## 5. Querschnittsanforderungen: GUI, Export, Performance

### GUI

Drei Ansichten: `DMR Analysis` (bestehendes Layout plus Detailstatistik), `FM Analysis` (Oszilloskop, Basisband-FFT, Hub/THD), `Transfer Analysis` (Sweep, Referenz, Kennlinie, Residuum). Gemeinsame Quellen-/Empfangssteuerung und Start/Stop beibehalten; Laufzeitänderbarkeit der bisherigen Parameter nicht regressieren. Neue Einstellungen persistent gemäß vorhandener Konfiguration speichern; rückwärtskompatible Defaults. Bestehende RF-Spektrum-/Waterfall-Skalierung und Timeslot-/Audioanzeige erhalten. GUI-Text nach bestehender Sprachkonvention. Deutschen Qt-Übersetzungskatalog aktualisieren, vorhandene Lokalisierung erhalten. DMR-Ansicht als bestehende protokollabhängige Ansicht interpretieren; M17 muss weiter funktionieren, DMR-spezifische Felder ausblenden statt mit erfundenen Werten füllen.

### Datenexport ab M1 inkrementell implementieren

Vorhandene `dmr_replay`-Exports und CLI-Konventionen erweitern; bestehende Spalten, Checkpoints und Skripte kompatibel halten (neue Felder anhängen oder versionierten separaten Export anbieten). Protokollprofil und Signalstufe mit exportieren. CSV UTF-8, Dezimalpunkt, explizite Einheiten in Spaltennamen; JSON mit Schema-Version und `null` für ungültige Werte. Metadaten: Softwareversion/Revision, Quelle/Datei (optional Hash), UTC-Zeit sofern bekannt, Sampleindex und Messintervall, Format und Rate, RF-/DDC-Frequenz, Kalibrierung, Gains, Filtertyp/-bandbreite, Messrate, Gating, Timing-/Fitmethode, TS, Counts, Fenster und Reset-/Dropout-Status. Roh-FM als Float32 little-endian Hz mit Sidecar-Metadaten; IQ-Export vorhandene Formate CU8/CF32 wiederverwenden. Keine großen Dateien ungefragt im Git-Repository ablegen. Export in Worker oder GUI außerhalb Echtzeitthread; Fehler sichtbar melden. Keine personenbezogenen DMR-IDs für synthetische Fixtures erforderlich.

### Performance und Regression

- Konstanter Aufwand pro Symbol für Statistik; Welford-Akkumulatoren, begrenzte Buffer und Snapshot-Frequenz. FFT-Pläne und Arbeitsbuffer wiederverwenden. Rechenintensive Referenzanalyse asynchron im lokalen Worker, mit Abbruch und begrenzter Queue; deterministischer Offline-Modus für Replay.
- Baseline-Vergleich auf identischer Hardware, Release-Build, gleicher Quelle/Rate und Messdauer. Vorschlag: drei Läufe von je mindestens 60 s für Replay und sofern möglich Live-SDR; Median und Streuung berichten. CPU als Prozent eines logischen Kerns je Thread dokumentieren.
- Ziel: keine zusätzlichen Overruns/Datendrops im Livebetrieb, deaktivierte Erweiterungen höchstens 5 % relative Mehrlast der DSP-CPU gegenüber Baseline (bei sehr kleiner Baseline alternativ ≤1 Prozentpunkt absolut); keine unbeschränkte Speicherzunahme. Bei aktiven Messmodi CPU/Throughput messen; Echtzeitfähigkeit muss erhalten bleiben, ggf. Analyserate begrenzen oder Offline-Analyse vorsehen. Keine starre universelle CPU-Grenze ohne M0-Messhardware.
- Replay bei gleichen Einstellungen und Sampleintervallen unabhängig von Blockgröße, Wiedergabegeschwindigkeit und GUI-Refresh; numerische Abweichungen innerhalb dokumentierter Gleitkommatoleranz. Wandzeitabhängige GUI-Glättung darf die exportierten Rohstatistiken nicht beeinflussen.
- Vor jedem Milestone-Abschluss bestehende Tests sowie neue Tests ausführen. CMake- und GNU-Make-Builddateien bei neuen Quellen konsistent halten, skalare und SIMD-Pfade erhalten und testen, vorhandene Linux-/macOS-CI erweitern. Nicht lokal verfügbare Plattformen als NOT RUN kennzeichnen; CI-Konfiguration ist kein bestandener CI-Lauf. Live-SDR- und visuelle Checks getrennt ausweisen.

## 6. Gemeinsame synthetische Testbasis

Deterministische Seeds und Referenzparameter speichern. Generator möglichst unabhängig vom Messalgorithmus validieren. Fehler an der physikalisch richtigen Stelle einführen: statische Nichtlinearität auf kontinuierlichem FM-Basisband nach Pulsformung, vor Phasenintegration; dynamische Filter ebenfalls dort, AWGN auf komplexem IQ, Trägerversatz als zusätzliche Frequenz/Phasenrampe. Sampleclock-Fehler durch Resampling. DMR-Decoder nicht verändern, um Tests zu bestehen.

Pflichtfälle: ideales DMR und ideales M17 (profilabhängige Sollwerte), Offset, Gain ±20 %, einseitiges Clipping, quadratische/kubische Kennlinie, Bandbreitenbegrenzung, Zweipunktmodell mit unterschiedlicher Verstärkung beider Zweige, AWGN, Sampleclock-Fehler, Signalunterbrechungen, beide Timeslots, FM-CW/Sinus/Rechteck. Zweipunktmodell als synthetisches Modell kennzeichnen (z. B. `H(s)=(Gref*wc+Gvco*s)/(s+wc)`, wc=2*pi*700 Hz); keine exakte T7F-Simulation behaupten. Tests auf Statistik-, Basisband- und IQ-Ebene trennen.

## 7. Startauftrag für Codex

Nach Ablage dieses Dokuments im Repository kann folgender Auftrag verwendet werden:

> Lies `DMR_ANALYZER_DEVELOPMENT_PLAN.md` vollständig sowie die vorhandenen Repository-Anweisungen. Führe ausschließlich Milestone M0 aus. Ermittle den realen Architektur- und Build-Zustand, führe die vorhandenen Tests aus, erstelle die Baseline und die Statusdatei. Bewahre sämtliche Benutzeränderungen. Dokumentiere alle Abweichungen zwischen Plan und Repository, insbesondere die tatsächlichen Signalstufen und Messdefinitionen. Beginne M1 erst nach meiner Freigabe.

Folgeauftrag nach Abnahme:

> Lies den Entwicklungsplan und die Statusdatei. Implementiere ausschließlich den nächsten freigegebenen Milestone einschließlich der spezifizierten Tests. Berichte Soll/Ist, Befehle, Ergebnisse, geänderte Dateien und verbleibende Blocker. Stoppe nach der Abnahmevorbereitung.

## 8. Prioritäten und offene Voraussetzungen

M0–M4 haben höchste Priorität: Sie ermöglichen die Diagnose vorhandener Aufzeichnungen ohne Eingriff am Repeater. M5–M8 schaffen das Instrument für den Laborabgleich. M9–M10 dienen der erweiterten Identifikation aus DMR-Signalen, M11 dem Abschluss und optionaler Automatisierung.

Die Revision 1.1 basiert auf der vorangegangenen partiellen Sichtung des öffentlichen master-Branches; kein vollständiger Checkout oder Build wurde für diese Revision ausgeführt. M0 verifiziert alle genannten Klassen, Pfade, Signaturen, Optionen und Defaults anhand der lokalen Revision. Reale IQ-Dateien, SDR-Kalibrierung, T7F-Platinenrevision und Generatorhardware wurden nicht geprüft. M4 und Hardwareabnahmen benötigen reale Daten bzw. Hardware. Vorgeschlagene neue Schnittstellen sind keine Behauptung über vorhandenen Code. Bei Konflikten zwischen Plan und Repository Abweichung dokumentieren und kleinste kompatible Lösung wählen; Messsemantik und Abnahmekriterien nicht stillschweigend ändern.
