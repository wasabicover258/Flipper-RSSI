# Oberfläche der FAP (ab 0.2.0)

![Alle Ansichten mit Mock-Daten](img/ui_preview_mock.png)

*Bild: Ausgabe des Host-Renderers mit **erfundenen Mock-Daten** (SSIDs „Demo-…“, Stationen
`02:53:49:4D:…`). Zeigt nur das Layout, keine echten Messwerte.*

## Aufbau

| Datei | Aufgabe |
|---|---|
| `src/fap/ui.h` | alle Layout-Konstanten (128×64, Ränder, Zeilenhöhen, Grundlinien) und Renderer-Schnittstelle |
| `src/fap/ui.c` | wiederverwendbare Renderer, ohne Wissen über WLAN |
| `src/fap/views.c/.h` | eine Funktion je Ansicht; liest Session- und UI-Zustand, sendet nie |
| `src/fap/wifi_rssi_finder.c` | Eingaben, Ansichtswechsel, UART, Timer |
| `src/fap/tests/host_canvas.c` | Canvas-Nachbau für den PC (u8g2-Dekoder) |
| `src/fap/tests/ui_preview.c` | rendert jede Ansicht mit Mock-Daten, prüft Ränder |

## Konstanten (`ui.h`)

| Name | Wert | Bedeutung |
|---|---|---|
| `UI_W`, `UI_H` | 128, 64 | Display |
| `UI_MARGIN` | 2 | linker/rechter Rand |
| `UI_STATUS_H` | 10 | Statusleiste (invertiert), Grundlinie 8 |
| `UI_TOP` | 11 | erste Inhaltszeile |
| `UI_ROW_H` | 10 | Listenzeile, Grundlinie +8 |
| `UI_LIST_ROWS` | 4 | sichtbare Listenzeilen |
| `UI_HINT_LINE`, `UI_HINT_BL` | 53, 62 | Hinweisleiste unten |
| `UI_SCROLL_W` | 3 | Scrollbalken |
| `UI_ELLIPSIS` | `..` | Kürzungszeichen |

## Renderer (`ui.c`)

`ui_status_bar` · `ui_status_activity` (drei Punkte, nur solange etwas läuft) · `ui_hint_bar`
(OK/Zurück/Pfeil-Symbole + Text) · `ui_list_row`, `ui_row` (Auswahl als abgerundeter Rahmen) ·
`ui_mark` (gefüllt/halb/leer/Kreuz) · `ui_scrollbar` · `ui_list_scroll` · `ui_signal_bars`
(veraltet = gepunktet) · `ui_meter` (−100…−30 dBm mit Peak-Strich) · `ui_detail_row` · `ui_message` ·
`ui_dialog` · `ui_tag` (invertiertes Etikett, z. B. „ALT“, „VOLL“) · `ui_fit` (Kürzen nach Pixelbreite).

## Regeln

1. **Nur eingebaute Schriften**, nur ASCII (keine Umlaute in den Schriften: „ae“, „oe“, „ue“).
2. **Statusleiste:** links Titel, rechts nur echte Werte (Board-Kennung, Zähler, Kanal, dBm). Keine Uhr,
   kein Akku, keine Platzhalter.
3. **Kürzen:** Text, der nicht passt, wird mit `..` nach Pixelbreite gekürzt; rechte Spalte hat Vorrang
   vor der linken (Werte bleiben vollständig, Namen werden gekürzt).
4. **Auswahl:** hängt an BSSID/MAC. Neue Scans, Sortierwechsel und neue Stationen verschieben den Cursor nicht.
5. **Veraltete Werte:** RSSI älter als 3 s (Suche) bzw. 10 s (Stationen) → „ALT“, `--` oder gepunktete Balken.
   Fehlende Werte werden nie als 0 dBm gezeigt.
6. **Mock-Daten** gibt es nur im Host-Renderer; die App selbst zeigt nie erfundene Werte.

## Tasten je Ansicht

| Ansicht | Hoch/Runter | Links/Rechts | OK | Zurück |
|---|---|---|---|---|
| Menü | Auswahl | – | öffnen | App beenden |
| Scan | – | – | nochmal (nach Fehler) | abbrechen (`STOP`) |
| Netze | Auswahl | Sortierung Signal/A-Z/Kanal | AP-Details | Menü |
| AP-Details | – | Rechts: Stationen | RSSI-Suche | Netze |
| RSSI-Suche | Wert ↔ Verlauf | – | Peak zurücksetzen | AP-Details (`RSSI_STOP`/`STOP`) |
| Stationen | Auswahl | Filter alle ↔ zugeordnet | Station-Details | AP-Details (`STA_STOP`) |
| Station-Details | blättern | – | Legende der Belege | Stationen |
| Kanäle | – | 2,4 ↔ 5 GHz | – | Menü |
| Dialog | – | – | schließen | schließen |

## Vorschau erzeugen

`sh tools/run_tests.sh` baut die Vorschau automatisch, wenn ein ufbt-SDK installiert ist
(`~/.ufbt/current/lib/libu8g2.a`). Die Schriften werden dabei aus dem SDK gelesen und **nicht** im
Repository gespeichert. Ergebnis: `build/ui_png/*.png` und `build/ui_png/_overview.png`.
Der Test schlägt fehl, wenn eine Ansicht außerhalb von 128×64 zeichnet.
