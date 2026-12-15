# UART-Protokollreferenz

Zwei Dialekte. Die FAP erkennt automatisch, welcher vorliegt.

| | **compat** (Original-5Ghost-Firmware) | **wrf/2** (eigene Firmware, `src/firmware`) |
|---|---|---|
| Quelle | belegt aus Original-FAP-Quellcode, siehe `PHASE0_AUDIT.md` §5 | festgelegt in diesem Dokument |
| Erkennung | `IDENT:` mit `proto=1` oder gar keine IDENT-Antwort | `IDENT:` mit `proto=2` und `feat=…rssi_track…` |
| AP-Zeilen | `AP:` (SSID **ohne** Escaping) | `AP2:` (SSID percent-encoded) |
| RSSI-Suche | wiederholte `LISTAP`-Sweeps (~1 Wert / 11 s) | Streaming `RSSI_START` (2 Werte / s) |
| Stationen | **nicht genutzt** (`STASCAN` der Original-FW wird nie gesendet, `STA:` ignoriert) | `STA_START` (ab FW 0.2.0, `feat=…sta_scan`) |

## Physik (gilt für beide)

- Flipper: USART1 am GPIO-Header (Pin 13 TX, Pin 14 RX), 115200 Baud 8N1.
  Belegt: Original `uart_helper.c` Z. 170. Board-seitige Pins: **nicht belegt** (offene Frage).
  BW16 hat zwei UARTs: `Serial` = PA7/PA8 (LOG, am USB-CH340) und `Serial1` = PB1 TX / PB2 RX
  (`variant.h` Z. 114–119). Annahme nach delfyRTL: Flipper an `Serial1`. Die eigene Firmware bedient
  deshalb beide und antwortet auf dem Port, über den der Befehl kam.
- Zeilenende `\n`; ein vorangehendes `\r` wird toleriert.
- Max. Zeilenlänge Board → Flipper: 256 Byte. Längere Zeilen verwirft die FAP vollständig.
- Max. Befehlszeile Flipper → Board: 96 Byte (AmebaD-RX-Ring nur 128 Byte, Original-CHANGELOG 2.7.4).
- Immer nur **ein** laufender Befehl: Die FAP sendet keinen neuen Scan, solange ein Sweep läuft.

## Befehle (Flipper → Board)

| Befehl | compat | wrf/2 | Antwort |
|---|---|---|---|
| `HELLO` | ✓ belegt | ✓ | `IDENT:k=v;k=v…` |
| `LISTAP` | ✓ belegt | ✓ | n × `AP:`/`AP2:`, dann `SCAN:OK` oder `SCAN:ERR…` |
| `LISTAP 3` | ✓ belegt (FW ≥ 2.8.0) | ✓ (1–3) | wie oben, Ergebnisse über 3 Runden |
| `STOP` | ✓ belegt | ✓ | keine; beendet Scan/Tracking |
| `RSSI_START <BSSID> <Kanal>` | – (`ERR:UNKNOWN`) | ✓ | `RSSI:`-Zeilen alle 500 ms |
| `RSSI_STOP` | – | ✓ | `RSSI:END` |
| `PING` | – | ✓ | `PONG` (hält zugleich einen RSSI-Stream am Leben) |
| `CAPS` | – | ✓ | `CAPS:listap,rssi_track,sta_scan` |
| `STA_START <BSSID> <Kanal>` | – | ✓ ab 0.2.0 | 1 × pro Sekunde `STAS:`, danach `STA2:` für geänderte Stationen |
| `STA_STOP` | – | ✓ ab 0.2.0 | `STAS:END` (nur wenn aktiv, sonst keine Antwort) |

Die FAP sendet **ausschließlich** diese Befehle. `REGION`, `RGB*` und alle aktiven/störenden Befehle
der Original-Firmware werden nie gesendet.

## Antworten (Board → Flipper)

### `IDENT:`
```
IDENT:brand=5GHOST;fw=2.9.0;proto=1;caps=DSEBHLICKP;board=A1;auth=U;uid=A1B2C3D4   (Original, Beispiel aus Kommentar ghost5.c Z. 9518)
IDENT:brand=WRF;fw=0.2.0;proto=2;feat=listap,rssi_track,sta_scan                     (eigene Firmware)
```
Unbekannte Schlüssel werden ignoriert, Werte auf Puffergröße gekürzt. Die FAP nutzt `brand`, `fw`,
`proto`, `caps` (nur Anzeige) und `feat`. Kein Feature-Gating anhand von `auth`/`uid`.

### `AP:` (compat)
```
AP:<idx>|<ssid>|<bssid>|<kanal>|<security>|<rssi>|<pmf>
AP:<idx>|<ssid>|<bssid>|<kanal>|<security>|<rssi>          (ältere Firmware, pmf fehlt)
```
- `ssid`: leer = verstecktes Netz. Nicht maskiert. Die FAP liest `idx` von links und die festen Felder
  von rechts, damit ein `|` in der SSID nicht die anderen Felder verschiebt.
  Nicht-ASCII-Bytes werden als `?` angezeigt.
- `bssid`: `AA:BB:CC:DD:EE:FF` (auch ohne Doppelpunkte akzeptiert).
- `kanal`: 1–196; > 14 = 5 GHz.
- `security`: Realtek-Bitmaske (WEP 0x1, TKIP 0x2, AES 0x4, SHARED 0x8000, WPA 0x200000,
  WPA2 0x400000, WPA3 0x800000).
- `rssi`: dBm. Werte außerhalb −120…−1 gelten als **ungültig** (nie als 0 dBm).
- `pmf`: 0 aus, 1 optional, 2 erforderlich; leer/fehlend = unbekannt.

### `AP2:` (wrf/2)
Gleiches Feldlayout. SSID-Bytes außerhalb 0x20–0x7E sowie `|` und `%` werden als `%XX` kodiert
(max. 96 Zeichen). Ungültige `%`-Sequenzen machen die Zeile ungültig.

### `RSSI:` (wrf/2)
```
RSSI:<bssid>|<kanal>|<rssi>|<board_ms>
RSSI:<bssid>|<kanal>|-|<board_ms>          (kein Frame in dieser Periode)
RSSI:END                                    (Stream beendet: RSSI_STOP, STOP oder 60 s ohne Befehl)
```

### `STAS:` / `STA2:` (wrf/2, Feature `sta_scan`)

Passive Stationsübersicht für **eine** BSSID auf **einem** Kanal. Regeln der Zuordnung:
`AUDIT_CLIENTS_UI.md` §2.3.
```
STAS:<bssid>|<kanal>|<stationen>|<frames_alle>|<frames_bss>|<verdraengt>|<laufzeit_ms>
STA2:<mac>|<belege>|<letzter>|<rssi>|<rssi_alter_ms>|<frames>|<zuerst_vor_ms>|<zuletzt_vor_ms>
STAS:END
```
- `STAS:` kommt jeden Sekundentakt, auch ohne Stationen. Danach folgen `STA2:`-Zeilen nur für Einträge,
  die sich seit der letzten Meldung geändert haben.
- `belege`: Buchstaben in fester Reihenfolge aus `DRAUPL` (D Daten an AP, R Daten vom AP, A (Re-)Assoziierung,
  U Authentifizierung, P Probe, L Disassoc/Deauth). `letzter` = Buchstabe des letzten Belegs, muss in `belege` vorkommen.
- `rssi` und `rssi_alter_ms` sind beide `-`, wenn die Station selbst noch keinen Frame mit Wert gesendet hat.
- `zuletzt_vor_ms` ≤ `zuerst_vor_ms`, `frames` ≥ 1, `mac` nie Gruppenadresse.
- Die FAP verwirft Zeilen, die eine dieser Regeln verletzen, und zählt sie (Board-Info „Defekte STA-Zeilen“).
  `STA2:` vor der ersten passenden `STAS:`-Zeile und `STAS:` für eine andere BSSID werden ignoriert.
- `STAS:END`: Ende durch `STA_STOP`, durch `RSSI_START`/`STA_START` (Moduswechsel) oder 60 s ohne Befehl.
  `STOP` beendet still (ohne `STAS:END`).
- Firmware-Tabelle: 32 Einträge, Alter max. 300 s; voll → ältester Eintrag ≥ 60 s ungesehen wird ersetzt,
  sonst neuer Eintrag verworfen und in `verdraengt` gezählt.

Beispiel:
```
> STA_START AA:BB:CC:DD:EE:02 149
< STAS:AA:BB:CC:DD:EE:02|149|2|812|341|0|12000
< STA2:12:22:33:44:55:66|DR|D|-58|300|120|11000|300
< STA2:02:53:49:4D:00:02|R|R|-|-|14|9000|1200
> STA_STOP
< STAS:END
```

### Fehler
```
SCAN:ERR[ <grund>]        Scan fehlgeschlagen / Timeout
ERR:UNKNOWN               Befehl unbekannt (normal bei compat für RSSI_START)
ERR:<VERB>:<code>         z. B. ERR:LISTAP:busy, ERR:RSSI_START:radio, ERR:CMD:args,
                          ERR:STA_START:busy (Sweep läuft), ERR:STA_START:radio (Kanal abgelehnt)
```

## Zeitlimits

| Was | Wert | Wo |
|---|---|---|
| IDENT-Wartezeit | 2,4 s, `HELLO` alle 400 ms | FAP `session.c` |
| LISTAP-Sweep | 25 s (× 3 bei `LISTAP 3`) | FAP; Original nutzt denselben Wert |
| aufeinanderfolgende Sweep-Timeouts beim Suchen → Fehler | 3 | FAP |
| RSSI-Stream ohne Wert → „nicht gesehen“ | 3 s | FAP |
| Keep-alive `PING` im Stream | 10 s | FAP |
| Scan-Abbruch in eigener Firmware | 30 s | Firmware `config.h` |
| RSSI-Stream endet ohne Befehl | 60 s | Firmware `config.h` |
| Stationsübersicht endet ohne Befehl (`STAS:END`) | 60 s | Firmware `config.h` |
| Stationsübersicht: keine `STAS:`-Zeile → „keine Antwort“ | 4 s | FAP `session.c` |
| Stationsübersicht: RSSI gilt als aktuell | 10 s | FAP `sta_table.h` |
| Station verschwindet aus der Tabelle | 300 s | Firmware und FAP |

## Versionierung

- `proto` in `IDENT` ist die Protokollversion. Die FAP aktiviert wrf/2-Funktionen nur bei `proto>=2`
  **und** passendem `feat`-Wort. Neue Fähigkeiten kommen als neue `feat`-Wörter hinzu; unbekannte
  Wörter werden ignoriert (vorwärtskompatibel).
- Beispiel: `sta_scan` kam in Firmware 0.2.0 hinzu, `proto` blieb 2. Eine FAP 0.2.0 mit Firmware 0.1.0
  (ohne `sta_scan`) bietet die Stationsübersicht nicht an; eine FAP 0.1.0 ignoriert `sta_scan`.
- Unbekannte Zeilenpräfixe werden gezählt und ignoriert, nicht als Fehler behandelt.
