# BLE-Protokoll – TorfHelm (LED-Wikingerhelme)

Protokoll-Version: **1** · Firmware ab 0.4.0

Dieses Dokument beschreibt die Schnittstelle zwischen Helm-Firmware und Web-App. Ändert sich das Protokoll inkompatibel, werden `PROTOCOL_VERSION` in `include/config.h`, `PROTOCOL_VERSION` in `webapp/js/protocol.js` und dieses Dokument gemeinsam angepasst (NF-STIL-4).

Alle Zahlen sind **little-endian**. Farben werden als `0xRRGGBB` übertragen.

## 1. Service und Characteristics

Service-UUID: `1fb6c830-ebb2-4534-aa90-33e320ae3658` (wird im Advertising gesendet, F-BLE-2)

| Name | UUID | Eigenschaften | Inhalt |
|---|---|---|---|
| Info | `399e1084-3a36-4f7c-afb5-42d69c1bba45` | READ | JSON, Abschnitt 3 |
| Effektkatalog | `11b34987-3b2d-4afc-bb4e-129f77c3b87b` | READ / WRITE | JSON pro Effekt, Abschnitt 4 |
| Szene | `6e6024c4-84eb-4e0f-85cf-5a9d90fe480c` | READ / WRITE / WRITE_NR / NOTIFY | 41 Byte binär, Abschnitt 5 |
| Befehl | `35765ed4-a2b2-4789-b0f1-2ef95ad7b635` | WRITE / NOTIFY | Abschnitt 6 |
| Datentransfer | `dfdb8933-6cdc-438c-b485-b49e38297aeb` | READ / WRITE / WRITE_NR / NOTIFY | Animationen hoch- und herunterladen, Abschnitt 7 |
| Auth | `1f1c2387-c20c-4d55-b2a6-515eb7eeaddd` | READ / WRITE | Schlüssel und Client-ID, Abschnitt 2 |
| OTA | `020664ea-6536-414e-b95a-73e25361bb78` | WRITE / WRITE_NR / NOTIFY | Firmware-Update, Abschnitt 8 |
| Gerätename | `3c1d9d6b-8a4e-4d2f-9b7a-5e0f2c6a1d48` | READ / WRITE | UTF-8, 1–20 Byte, wird im NVS gespeichert |

Antworten per Notify gehen nur an die Verbindung, die die Anfrage gestellt hat. Ausnahmen: Szene (an alle, F-BLE-4) und OTA. Die App sollte eine MTU von mindestens 30 Byte haben; übliche Werte liegen bei 185 bis 517.

## 2. Authentifizierung und Sperre

Direkt nach dem Verbinden schreibt die App 32 Byte in **Auth** (F-APP-5):

| Byte | Inhalt |
|---|---|
| 0–15 | fester Schlüssel (F-SEC-2), siehe `src/access_control.cpp` und `webapp/js/protocol.js` |
| 16–31 | Client-ID: zufällig, einmalig von der App erzeugt und lokal gespeichert (F-LOCK-2) |

Danach liest die App **Auth** und bekommt ein Byte zurück:

| Wert | Bedeutung |
|---|---|
| 0 | abgelehnt (falscher Schlüssel) |
| 1 | Schreibzugriff erlaubt |
| 2 | Helm ist von einem anderen Handy gesperrt. Der Helm trennt die Verbindung nach 1 s (F-APP-12). |

Ohne gültigen Schlüssel ignoriert der Helm alle Schreibzugriffe. Lesen geht immer (F-SEC-3). NimBLE kann einen Schreibzugriff nicht mit einem ATT-Fehler ablehnen. Abgelehnte Schreibzugriffe auf Szene und Gerätename erkennt die App daran, dass beim erneuten Lesen der alte Wert zurückkommt.

Ist der Helm gesperrt, muss eine neue Verbindung innerhalb von 2 s die passende Client-ID senden, sonst trennt der Helm sie (F-LOCK-3). Gesperrt und entsperrt wird über die Befehle `LOCK` und `UNLOCK` (Abschnitt 6). Die Sperre liegt nur im RAM und endet mit einem Neustart (F-LOCK-5).

## 3. Info

READ liefert JSON, z. B.:

```json
{"fw":"0.4.0","proto":1,"chip":"esp32c6","leds":10,"effects":5,"anims":2,"maxAnims":16,"maxKeyframes":64,"lock":0}
```

| Feld | Bedeutung |
|---|---|
| `fw` | Firmware-Version |
| `proto` | Protokoll-Version. Weicht sie ab, zeigt die App einen Hinweis (F-BLE-6). |
| `chip` | Ziel-Chip, wählt die passende Firmware-Datei für das Update |
| `leds` | logische LEDs pro Horn (`N_LOGICAL`, F-MAP-6) |
| `effects` | Anzahl eingebauter Effekte; IDs sind `0 … effects-1` |
| `anims`, `maxAnims` | belegte und maximale Animations-Plätze |
| `maxKeyframes` | maximale Keyframes pro Animation |
| `lock` | aus Sicht der lesenden Verbindung: 0 = nicht gesperrt, 1 = von mir gesperrt, 2 = von einem anderen Handy gesperrt |

## 4. Effektkatalog

Ein BLE-Wert fasst höchstens 512 Byte, deshalb wird der Katalog pro Effekt gelesen (F-EFF-2):

1. WRITE: 1 Byte Effekt-ID
2. READ: JSON dieses Effekts (`{}` bei ungültiger ID)

```json
{"id":2,"name":"Lauflicht","params":[
  {"name":"Farbe","type":"color","min":0,"max":16777215,"default":16711680},
  {"name":"Schrittdauer (ms)","type":"number","min":20,"max":1000,"default":120},
  {"name":"Schweiflänge","type":"number","min":0,"max":19,"default":2},
  {"name":"Richtung","type":"choice","min":0,"max":2,"default":0,"choices":["Aufwärts","Abwärts","Hin und Her"]}]}
```

Parametertypen: `color` (Wert `0xRRGGBB`), `number` (Bereich `min … max`), `choice` (Index in `choices`). Ein Effekt hat höchstens 4 Parameter. Effekt-IDs ändern sich nie, neue Effekte bekommen neue IDs.

## 5. Szene

41 Byte, READ / WRITE / WRITE_NR. Nach jeder angenommenen Änderung geht ein Notify an alle Verbindungen (F-BLE-4).

| Offset | Typ | Inhalt |
|---|---|---|
| 0 | u8 | Format-Version = 1 |
| 1 | u8 | Horn-Modus: 0 = gespiegelt, 1 = getrennt, 2 = durchgehend |
| 2 | u8 | Helligkeit 1–100 (F-LED-4) |
| 3 | u16 | Tempo-Faktor in %, 25–400 (100 = normal) |
| 5 | 18 Byte | Ebene 0: im Modus gespiegelt und durchgehend beide Hörner, im Modus getrennt das linke Horn |
| 23 | 18 Byte | Ebene 1: rechtes Horn im Modus getrennt, sonst ungenutzt |

Aufbau einer Ebene:

| Offset | Typ | Inhalt |
|---|---|---|
| 0 | u8 | Quelle: 0 = Effekt, 1 = eigene Animation |
| 1 | u8 | Effekt-ID bzw. Animations-Platz (0–15) |
| 2 | 4 × u32 | Effekt-Parameter. Bei Animationen und für nicht vorhandene Parameter 0. |

Der Helm lehnt eine Szene ab, wenn ein Wert außerhalb seines Bereichs liegt (auch in der ungenutzten Ebene) oder eine benutzte Animation nicht existiert (NF-ROB-1). Im Modus „durchgehend“ wird eine Animation auf beiden Hörnern gespiegelt gezeigt, weil Animationen pro Horn definiert sind (F-KEY-1).

Änderungen gelten nur bis zum Ausschalten (F-PERS-1). Gespeichert wird mit dem Befehl `SAVE_START_SCENE`.

## 6. Befehle

WRITE: `[Befehl, Daten…]`. Die Antwort kommt per Notify an die anfragende Verbindung: `[Befehl, Ergebnis, Daten…]`.

| Code | Befehl | Daten | Antwort |
|---|---|---|---|
| `0x01` | `SAVE_START_SCENE` | – | `[0x01, Ergebnis]` |
| `0x02` | `LIST_ANIMATIONS` | – | pro Animation `[0x02, 0, Platz, Keyframes, Namenslänge, Name…]`, am Ende `[0x02, 0, 0xFF]` |
| `0x03` | `DELETE_ANIMATION` | Platz | `[0x03, Ergebnis, Platz]` |
| `0x04` | `RENAME_ANIMATION` | Platz, Name (UTF-8, 1–20 Byte) | `[0x04, Ergebnis, Platz]` |
| `0x05` | `LOCK` | – | `[0x05, Ergebnis]`; erfordert die Client-ID bei der Authentifizierung |
| `0x06` | `UNLOCK` | – | `[0x06, Ergebnis]`; nur das sperrende Handy |

Ergebniscodes (auch für den Datentransfer):

| Code | Bedeutung |
|---|---|
| 0 | OK |
| 1 | nicht authentifiziert |
| 2 | ungültige Anfrage |
| 3 | nicht gefunden |
| 4 | Speicherfehler |
| 5 | von einem anderen Handy gesperrt |
| 6 | beschäftigt |
| 7 | CRC falsch |
| 8 | ungültiges Animationsformat |
| 9 | Animation passt nicht zur LED-Anzahl der Firmware (F-KEY-5a) |
| 10 | kein Platz mehr |

## 7. Eigene Animationen

### 7.1 Format

Dasselbe Format dient für Upload, Speicherung und Download:

| Offset | Typ | Inhalt |
|---|---|---|
| 0 | u8 | Format-Version = 1 |
| 1 | u8 | Anzahl logischer LEDs, für die die Animation erstellt wurde. Muss `leds` aus Info entsprechen (F-KEY-5a). |
| 2 | u8 | Anzahl Keyframes, 1–64 |
| 3 | u8 | Namenslänge, 1–20 |
| 4 | 20 Byte | Name, UTF-8, mit Nullen aufgefüllt |
| 24 | … | Keyframes |

Ein Keyframe besteht aus `leds × 3` Byte RGB (logische LED 0 = Basis zuerst), dann u16 Haltezeit in ms, dann u16 Übergangszeit in ms (0 = hart umschalten, F-KEY-2). Bei 10 LEDs sind das 34 Byte pro Keyframe. Die Animation läuft in einer Schleife; nach dem letzten Keyframe wird zum ersten übergeblendet.

Auf dem Helm liegt jede Animation in `/anim/<Platz>.bin` in LittleFS, gefolgt von ihrer CRC-32 (u32).

### 7.2 Upload

Über **Datentransfer** (F-KEY-6, F-KEY-7):

1. WRITE `[0x01, Platz, Größe u16, CRC-32 u32]`. Platz `0xFF` wählt den ersten freien Platz, ein belegter Platz wird überschrieben.
2. WRITE_NR `[0x02, Offset u16, Daten…]`, fortlaufend ab Offset 0. Bis zu 180 Byte pro Schreibvorgang.
3. Nach dem letzten Block prüft der Helm CRC und Format, speichert die Animation und antwortet per Notify `[0x01, Ergebnis, Platz]`.

Ein abgebrochener oder fehlerhafter Upload ändert nichts am Speicher. CRC-32 ist die Standard-Variante (wie zlib).

### 7.3 Download

1. WRITE `[0x03, Platz, Offset u16]`
2. READ liefert `[Dateigröße u16, bis zu 480 Byte ab Offset]`. Die Datei enthält die Animation mit angehängter CRC-32. Dateigröße 0 heißt: Platz leer.

## 8. Firmware-Update (OTA)

Über **OTA**, nur mit Authentifizierung (F-OTA-2):

1. WRITE `[0x01, Größe u32, CRC-32 u32]`
2. Notify `[0x00, 0]` (bereit)
3. WRITE_NR `[0x02, Offset u32, Daten…]`, fortlaufend. Die App darf höchstens 8192 Byte über den zuletzt bestätigten Offset hinaus senden.
4. Der Helm bestätigt alle 2048 Byte mit Notify `[0x01, Offset u32]` (geschriebene Bytes).
5. Am Ende Notify `[0x02, Größe u32]`: Image geprüft und aktiviert, der Helm startet nach etwa 1,5 s neu.

`[0x03]` bricht ab. Fehler-Notifies haben die Form `[Code, Offset u32]`:

| Code | Bedeutung |
|---|---|
| `0xE1` | nicht authentifiziert |
| `0xE2` | anderes Update läuft |
| `0xE3` | ungültige Anfrage oder Größe |
| `0xE4` | Block mit unerwartetem Offset |
| `0xE5` | Flusskontrolle verletzt |
| `0xE6` | Flash-Fehler |
| `0xE7` | Prüfung fehlgeschlagen: CRC falsch oder ungültiges Image, z. B. für den falschen Chip |
| `0xE8` | Zeitüberschreitung (15 s ohne Daten) |
| `0xE9` | abgebrochen, auch durch Trennen der Verbindung |

Die neue Firmware gilt erst nach 10 s fehlerfreier Laufzeit als bestätigt. Stürzt sie vorher ab, startet der Bootloader wieder die alte Version (F-OTA-6).

Die App findet die aktuelle Firmware in `firmware/firmware.json` neben der App (F-OTA-1). Beim Build schreibt `scripts/export_firmware.py` diese Datei automatisch:

```json
{"esp32c6": {"version": "0.4.0", "file": "firmware-esp32c6.bin", "size": 828976, "crc32": 1135491235}}
```
