# Audit: Stationserkennung und neue Oberfläche (Version 0.2.0)

Stand 15.12.2026. Dieses Dokument trennt **belegt**, **Annahme** und **BLOCKIERT**.
Belegstellen im SDK sind relativ zu `packages/realtek/hardware/AmebaD/3.1.7/` angegeben.

## 1. Ausgangslage (Version 0.1.0)

| Bereich | Stand vor 0.2.0 |
|---|---|
| FAP | AP-Scan 2,4 + 5 GHz, Kanalübersicht, RSSI-Suche für eine BSSID, CSV, Einstellungen. Oberfläche aus Systembausteinen (Submenu, TextBox, VariableItemList) plus eigene Zeichenfunktionen je Ansicht. |
| Firmware | wrf/2 mit `LISTAP`, `RSSI_START/STOP`, `PING`, `CAPS`, `STOP`. Empfang nur über Promiscuous-Modus, keine Sendefunktionen. |
| Stationen (Clients) | **nicht vorhanden**, weder in der FAP noch in der eigenen Firmware. |
| Hardware | Laut Rückmeldung der Nutzerin bzw. des Nutzers über den Web-Flasher geflasht; Scan und RSSI-Suche „funktionieren sehr gut“. **Nutzerangabe, keine Logs**, deshalb in der Testmatrix als „Hardware (Nutzerangabe)“ geführt. |

## 2. Teil 1 – passive Stationserkennung

### 2.1 Technische Nachweise

| Frage | Ergebnis | Nachweis |
|---|---|---|
| Liefert der Treiber Daten- und Management-Frames anderer Geräte? | ja, Modus „alle 802.11-Pakete“ | `RTW_PROMISC_ENABLE_2 = 3 /**< Fetch all 802.11 packets*/` – `system/component/common/drivers/wlan/realtek/include/wifi_constants.h:553` |
| Welche Felder stehen im Callback zur Verfügung? | roher Frame ab Frame Control; Zusatzinfo mit `rssi` | `ieee80211_frame_info_t` (`i_fc`, `i_addr1..3`, `bssid`, `encrypt`, `rssi`) – `…/include/wifi_structures.h:211-224` |
| Wie liest Realtek selbst Adressen und To/From-DS? | `buf+4` = Adresse 1, `buf+10` = Adresse 2, Typ aus `*buf`, DS-Bits aus `i_fc` | Beispiel `promisc_callback_all` – `system/component/common/api/wifi/wifi_promisc.c:388-433` |
| Ist `millis()` im Callback zulässig? | ja, liest nur einen Zähler | `cores/ambd/wiring.c:76` |
| Hat das schon jemand auf diesem Chip gemacht? | ja: Original-5Ghost-Firmware, Befehl `STASCAN`; CHANGELOG meldet auf dem Gerät empfangene Daten- und Management-Frames | `legacy/5g` @ `b3f68d5` (nur lokal, siehe README) |

**Bewertung:** umsetzbar, **nicht BLOCKIERT**. In 0.2.0 implementiert und host-getestet,
**auf Hardware ungetestet**.

### 2.2 Warum nicht der Original-Befehl `STASCAN`?

Die Original-Firmware antwortet auf `STASCAN <bssid> <kanal> 8` mit `STA:<idx>|<mac>|<rssi>|<frames>`.
Wie sie eine Station einem AP zuordnet, steht nur im geschlossenen Firmware-Code. Ohne Beleg der
Zuordnungsregel ließe sich in der App nicht ehrlich sagen, was ein Eintrag bedeutet. Darum:

- Die FAP sendet `STASCAN` **nie**. Zeilen `STA:` werden als unbekannt gezählt und ignoriert.
- Mit Original-Firmware ist die Stationsübersicht **deaktiviert** (Hinweis in AP-Details: „FW 0.2 nötig“).
- Eigene Befehle `STA_START`/`STA_STOP` mit dokumentierten Regeln (`PROTOCOL.md`).

### 2.3 Zuordnungsregeln (nur Header-Felder)

Ausgewertet werden ausschließlich Frame Control, Adresse 1–3 und der RSSI-Wert des Treibers.
Nutzdaten werden weder gelesen noch gespeichert. `B` = BSSID des gewählten AP.

| Frame | Bedingung | Station | Beleg | RSSI übernommen? |
|---|---|---|---|---|
| Daten, ToDS=1, FromDS=0 | Adr1 = B | Adr2 | `D` Daten an AP | ja (Station sendet) |
| Daten, ToDS=0, FromDS=1 | Adr2 = B | Adr1 | `R` Daten vom AP | nein (AP sendet) |
| Management Subtyp 0–3 (Assoc/Reassoc) | Adr3 = B | Gegenstelle von B | `A` | nur wenn Station sendet |
| Management Subtyp 11 (Auth) | Adr3 = B | Gegenstelle von B | `U` | nur wenn Station sendet |
| Management Subtyp 4/5 (Probe Req/Resp) | Adr3 = B | Gegenstelle von B | `P` | nur wenn Station sendet |
| Management Subtyp 10/12 (Disassoc/Deauth) | Adr3 = B | Gegenstelle von B | `L` | nur wenn Station sendet |

Ignoriert: WDS (ToDS=FromDS=1), Ad-hoc (ToDS=FromDS=0 bei Daten), Control-Frames, Gruppenadressen,
Null-Adresse, die BSSID selbst, Frames kürzer als 24 Byte, Protokollversion ≠ 0.
Code: `src/firmware/sta_track.c`, Tests: `src/firmware/tests/test_firmware.c` (`test_sta_track`).

### 2.4 Begriffe in der App

| Belege | Anzeige (kurz / lang) | Bedeutung |
|---|---|---|
| zuletzt `L` | „Abmeldung gesehen“ | Ab- oder Entauthentifizierung mit diesem AP gesehen |
| `D` oder `R` | „wahrsch. zugeordnet“ | Datenverkehr mit genau dieser BSSID gesehen |
| `A` oder `U` | „Anmeldung gesehen“ | Anmeldeversuch gesehen, Daten noch nicht |
| nur `P` | „nur beobachtet“ | nur Probe-Verkehr, keine Zuordnung |

„Aktuell verbunden“ wird **nie** angezeigt. Jede Detailansicht sagt „Verbindung: unbekannt (passiv)“.
„Zuletzt gesehen“ ist immer mit Alter angegeben. RSSI erscheint nur, wenn ein Frame **der Station selbst**
einen Wert lieferte; älter als 10 s → als „alt“ markiert bzw. in der Liste als `--`.

### 2.5 Grenzen (Annahmen und bekannte Lücken)

1. **Nur ein Kanal:** Es wird ausschließlich auf dem Kanal des AP gehört. Stationen auf anderen Kanälen
   (Roaming, Band-Steering) fehlen. Bei 40/80-MHz-Netzen wird nur der primäre Kanal eingestellt.
2. **Modulation (Annahme):** Der RTL8720DN ist laut Hersteller ein 802.11a/b/g/n-Chip. Frames, die nur
   mit 802.11ac/ax-Raten (VHT/HE) gesendet werden, kann er vermutlich nicht dekodieren. Moderne Geräte
   können daher nur über Management-Frames (Basisraten) oder gar nicht erscheinen. **Nicht gemessen.**
3. **2,4-GHz-Uplink:** Das Original-Projekt berichtet, dass der Chip auf 2,4 GHz bestimmte Uplink-Frames
   von Clients nicht hörte. Folge wäre: Stationen erscheinen nur mit `R` (vom AP), ohne RSSI.
4. **Zufällige MACs:** Viele Geräte nutzen lokal verwaltete Adressen (Bit 1 im ersten Byte). Die App
   kennzeichnet sie als „zufällig/lokal“. Ein Gerät kann mehrfach auftauchen.
5. **Schlafende/leise Geräte** senden selten. Keine Liste ist vollständig; die App sagt das im leeren Zustand.
6. **Tabellen:** Firmware 32 Einträge, Alter max. 300 s; ist die Tabelle voll, wird der älteste Eintrag
   verdrängt, wenn er ≥ 60 s nicht gesehen wurde, sonst verworfen und gezählt (`full_drops`, Anzeige „VOLL“).
7. **Zeitangaben** sind relativ („vor 12 s“). Weder Board noch App haben eine verlässliche Uhrzeit dafür.

### 2.6 BLOCKIERT

| Funktion | Grund | Fehlender Nachweis |
|---|---|---|
| Status „aktuell verbunden“ | passiv nicht sicher feststellbar | Assoziationstabelle des AP (nur mit Zugang zum AP selbst) |
| Herstellername aus OUI | Lizenz der OUI-Datenbank für die Weitergabe ungeklärt | geklärte Lizenz einer OUI-Liste |
| Stationserkennung mit Original-Firmware | Zuordnungsregel von `STASCAN` unbekannt | Quelltext oder Dokumentation der Original-Firmware |

### 2.7 Sicherheitsrahmen

Nur Empfang. Die Firmware hat keine Sendefunktion für Frames und ändert weder Sendeleistung noch Region.
Kein Deauth, keine Handshake- oder PMKID-Erfassung, keine Nutzdaten. Stationsdaten liegen nur im RAM
und werden nicht auf die SD-Karte geschrieben (das CSV-Log betrifft nur die RSSI-Suche).

## 3. Teil 2 – Oberfläche

| Vorgabe | Umsetzung |
|---|---|
| Bernstein/Orange, monochrom | Der Flipper Zero hat ein monochromes LCD mit oranger Beleuchtung; die App zeichnet schwarz auf hell. Die Vorschau-PNGs (`tools/ui_preview`) bilden das nach. |
| nur eingebaute Schriften | `FontPrimary`, `FontSecondary`, `FontBigNumbers` (`canvas_set_font`). Keine eigenen Schriften, keine Umlaute (Schriften haben keine). |
| Statusleiste nur mit echten Daten | Titel + Board-Kennung (`WRF 0.2.0`, `suche Board`, `kein IDENT`, `USART belegt`) bzw. echte Zähler. Keine Uhr, kein Akku: beides bewusst weggelassen statt Platzhalter. |
| zentrale Konstanten, wiederverwendbare Renderer | `src/fap/ui.h` (Konstanten), `src/fap/ui.c` (Statusleiste, Listenzeile, Signalbalken, Detailzeile, Dialog, Hinweisleiste, Scrollbalken, Messbalken) |
| Zeichnen getrennt von Logik | `src/fap/views.c` liest nur Session- und UI-Zustand, sendet nie etwas. Eingaben und UART in `wifi_rssi_finder.c`. |
| kontrolliertes Kürzen, stabile Auswahl | `ui_fit()` kürzt mit „..“ nach Pixelbreite. Auswahl hängt an BSSID bzw. MAC, nicht an der Zeilennummer. |
| Ansichten | Menü, Scan, Netze, AP-Details, RSSI-Suche (+ Verlauf), Stationen, Station-Details, Kanäle, Dialoge |

Details: `docs/UI.md`.
