# LED-Wikingerhelme

Firmware für die Helme (Seeed XIAO ESP32-C3/-C6) und Web-App zum Steuern per Bluetooth.

- Anforderungen: [ANFORDERUNGEN.md](ANFORDERUNGEN.md)
- BLE-Protokoll zwischen Helm und App: [PROTOKOLL.md](PROTOKOLL.md)

## Ordner

| Ordner | Inhalt |
|---|---|
| `src/`, `include/` | Firmware (PlatformIO, Arduino-Core 3.x) |
| `webapp/` | Web-App: statische Dateien, kein Build-Schritt |
| `webapp/firmware/` | Firmware-Image und `firmware.json` für das Update per App. Wird bei jedem Firmware-Build automatisch erzeugt. |
| `scripts/` | `export_firmware.py` (Build-Schritt), `deploy-lftp.sh` / `deploy-ssh.sh` (Upload auf den Webspace) |
| `partitions.csv` | Flash-Aufteilung: zwei OTA-Slots und LittleFS |

## Firmware

```sh
pio run                 # bauen, legt außerdem webapp/firmware/ an
pio run -t upload       # über USB flashen
pio device monitor      # serielle Ausgabe (115200 Baud)
```

Zum Flashen über USB beim Einstecken bzw. Reset den **BOOT-Taster** gedrückt halten, weil der Helm direkt loslegt und keine Boot-Verzögerung hat.

Nach dem ersten Flashen über USB geht jedes weitere Update auch über die App: Versionsnummer `FIRMWARE_VERSION` in `include/config.h` erhöhen, bauen, Web-App deployen. In der App erscheint unter „Wartung“ dann „Update verfügbar“.

Einen neuen Effekt anlegen: Klasse in `src/effects.cpp` schreiben, ID in `include/effect_registry.h` anhängen, Instanz in die Liste `EFFECTS` eintragen. Die App liest die Parameter vom Helm und braucht keine Änderung.

## Web-App lokal testen

```sh
python3 -m http.server -d webapp 8000
```

Dann `http://localhost:8000` in Chrome oder Edge öffnen. Web Bluetooth braucht HTTPS oder `localhost`. Auf `localhost` wird kein Service Worker registriert, damit Änderungen sofort sichtbar sind.

## Deployment auf den Webspace

Es gibt zwei Skripte, eins für FTPS und eins für SSH. Beide lesen ihre Einstellungen aus der Datei `deploy.env` im Hauptordner (steht in `.gitignore`). Beide geben dem Service Worker einen neuen Cache-Namen, damit installierte Apps die neue Version laden, und setzen die Dateirechte auf 644 (Ordner 755). Mit den Rechten 600 vom NAS meldet der Server sonst „Server unable to read htaccess file“. Die `.htaccess` in `webapp/` leitet auf HTTPS um und setzt die richtigen Dateitypen.

```sh
# für scripts/deploy-lftp.sh (FTPS)
DEPLOY_HOST=w0123456.kasserver.com
DEPLOY_USER=w0123456
DEPLOY_DIR=/helme

# für scripts/deploy-ssh.sh (SSH/rsync)
DEPLOY_SSH=ssh-w0123456@w0123456.kasserver.com
DEPLOY_SSH_DIR=/www/htdocs/w0123456/helme
```

**FTPS** (Voraussetzung: `lftp`). Das Passwort fragt `lftp` ab oder liest es aus `~/.netrc`:

```sh
scripts/deploy-lftp.sh --build
```

**SSH** (Voraussetzung: `rsync`, lokal und auf dem Server). Login und absoluten Pfad im KAS nachsehen und den SSH-Schlüssel einmal mit `ssh-copy-id` hinterlegen. Das Skript löscht im Zielordner Dateien, die es in `webapp/` nicht mehr gibt. Deshalb schreibt es nur in einen neuen oder leeren Ordner oder in einen, in dem schon `sw.js` liegt. Vor dem ersten Mal mit `--dry-run` prüfen:

```sh
scripts/deploy-ssh.sh --dry-run
scripts/deploy-ssh.sh --build
```

## Offene Punkte

- Stromverbrauch am echten Helm messen und `MAX_BRIGHTNESS` (NF-STROM-2, NF-STROM-4) sowie die Dimmfaktoren der LED-Zuordnung (F-MAP-7) danach einstellen.
