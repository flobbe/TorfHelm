# Anforderungen – TorfHelm (LED-Wikingerhelme)

Stand: 2026-12-07 · Status: Entwurf

## 1. Ziel

Mehrere Wikingerhelme haben LED-beleuchtete Hörner. Jeder Helm spielt eigenständig Lichtanimationen ab. Über eine Web-App (Android und iOS) kann man sich per Bluetooth LE mit einem oder mehreren Helmen gleichzeitig verbinden, Animationen auswählen oder selbst gestalten und einfache Einstellungen ändern.

## 2. Feste Rahmenbedingungen

| Thema | Festlegung |
|---|---|
| Controller | Seeed Studio XIAO ESP32-C3 oder ESP32-C6, ein Controller pro Helm |
| Stromversorgung | LiPo-Akku 3,7 V / 1000 mAh. Er versorgt die LEDs **direkt** (ohne 5-V-Boost). Ein harter Ein/Aus-Schalter trennt die Batterie, sonst gibt es keine Bedienelemente am Helm (außer dem BOOT-Taster auf dem XIAO). |
| LEDs | 2 Streifen à 10 × WS2812B, einer pro Horn, an zwei getrennten Datenpins: **D1** und **D10**. Alle 10 pro Horn werden genutzt (F-MAP-7). |
| Funk | WLAN dauerhaft aus (Energiespar), nur BLE aktiv |
| App | Web-App mit Web Bluetooth, statisch gehostet über HTTPS auf dem eigenen Webspace; GitHub Pages ist eine Alternative |
| Betrieb ohne App | Der Helm zeigt auch ohne BLE-Verbindung Animationen an. Die App wird nur zum Umstellen gebraucht. |
| Akku-Messung | Gibt es nicht, also kein Akkustand und keine Unterspannungslogik in der Firmware |
| Akkulaufzeit | mindestens **5 h** Dauerbetrieb |

## 3. Begriffe

- **Effekt**: eine in der Firmware programmierte Animation, die sich über Parameter wie Farben und Tempo anpassen lässt.
- **Eigene Animation**: eine in der App gestaltete Keyframe-Animation, die zum Helm übertragen und dort gespeichert wird.
- **Szene**: der komplette Anzeigezustand eines Helms, also gewählter Effekt oder eigene Animation, Parameter, Horn-Modus und Helligkeit.
- **Start-Szene**: die Szene, die der Helm nach dem Einschalten zeigt.
- **Sperre**: Zustand, in dem ein Helm nur noch Verbindungen von einem bestimmten Handy annimmt.
- **Physische LED**: eine tatsächlich verbaute LED auf dem Streifen eines Horns, gezählt von der Basis zur Spitze.
- **Logische LED**: eine LED, wie Effekte, eigene Animationen und App sie sehen. Die Firmware bildet logische auf physische LEDs ab (F-MAP-*). Einige physische LEDs haben dabei kein logisches Gegenstück.

## 4. Funktionale Anforderungen – Firmware

### 4.1 LED-Ausgabe

- **F-LED-1**: Die Firmware steuert zwei Streifen über zwei getrennte GPIOs an (D1 und D10). Pins und physische LED-Anzahl sind als Konstanten konfigurierbar. D1 und D10 sind auf dem XIAO ESP32-C3 und dem C6 weder Strapping- noch UART-Pins.
- **F-LED-2**: Die Firmware rendert Animationen mit fester Bildrate (Ziel: 50 fps, mindestens 30 fps). Die Tempoangaben sind zeitbasiert, also in ms, und hängen nicht von der Bildrate ab.
- **F-LED-3**: Die LED-Index-Richtung ist fest: Basis → Spitze.
- **F-LED-4**: In der Firmware ist ein fester Maximalwert für die Helligkeit einkompiliert (`MAX_BRIGHTNESS` = **50 %**, also 128 von 255; siehe NF-STROM-2). Die globale Helligkeit aus der App (1–100) bezieht sich auf den Bereich bis zu diesem Maximum: 100 = `MAX_BRIGHTNESS`. Eine dynamische, verbrauchsabhängige Anpassung gibt es nicht.
- **F-LED-5** (optional): Die Helligkeitsstufen 1–100 folgen einer Gamma-Kurve, damit sie für das Auge gleichmäßig wirken.

### 4.1a LED-Mapping (physisch ↔ logisch)

Die Hörner sind an der Basis dick und an der Spitze dünn. An der Basis reichen wegen des großen Abstrahlwinkels weniger LEDs. An der Spitze liegen die LEDs dicht an der Außenwand und wirken heller. Damit das Horn gleichmäßig leuchtet, rechnet die Firmware zwischen logischen und physischen LEDs um.

- **F-MAP-1**: Für die Hörner gibt es eine fest einkompilierte Mapping-Tabelle. Sie legt für jede physische LED fest, ob sie **übersprungen** wird (immer aus) oder welche logische LED sie darstellt und mit welchem **Helligkeitsfaktor** (0–100 %).
- **F-MAP-2**: Effekte, eigene Animationen, Vorschau und Editor der App arbeiten nur mit **logischen LEDs** (Anzahl `N_LOGICAL` pro Horn). Sie gehen davon aus, dass alle logischen LEDs gleich hell wirken.
- **F-MAP-3**: Erst beim Ausgeben an den Streifen wendet die Firmware das Mapping an: übersprungene LEDs bleiben schwarz, die anderen bekommen den Farbwert ihrer logischen LED multipliziert mit dem Helligkeitsfaktor. Dabei rechnet sie mit höherer Genauigkeit und rundet erst am Ende, damit bei geringer Helligkeit keine LEDs „wegfallen“.
- **F-MAP-4**: Beide Hörner verwenden dieselbe Tabelle.
- **F-MAP-5**: Alle LED-Ausgaben laufen über das Mapping, auch die OTA-Fortschrittsanzeige (F-OTA-5).
- **F-MAP-6**: Die App liest `N_LOGICAL` aus dem Info-Bereich (F-BLE-5) und passt Editor und Vorschau daran an.
- **F-MAP-7**: Mapping pro Horn mit 10 physischen LEDs (Index 0 = Basis). Keine LED wird übersprungen, alle werden zur Spitze hin zunehmend gedimmt. Daraus ergibt sich **`N_LOGICAL` = 10**.
  | Physisch | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 |
  |---|---|---|---|---|---|---|---|---|---|---|
  | Logisch | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 |
  | Faktor | 85 % | 80 % | 80 % | 50 % | 45 % | 45 % | 45 % | 40 % | 35 % | 25 % |

  Die Dimmfaktoren sind Startwerte und werden bei Bedarf im Code angepasst.
- **F-MAP-8**: Übersprungene LEDs sind dunkel, ziehen aber weiter ihren Ruhestrom (ca. 0,5–1 mA pro LED).

### 4.2 Horn-Modus

- **F-HORN-1**: Im Standardmodus **gespiegelt** zeigen beide Hörner dieselbe Animation synchron.
- **F-HORN-2**: Im Modus **getrennt** hat jedes Horn eine eigene Szene mit eigenem Effekt, eigenen Parametern und eigener Animation. Die App zeigt die Einstellungen für linkes und rechtes Horn nebeneinander, ohne Umschalten.
- **F-HORN-3**: Im Modus **durchgehend** werden beide Hörner als ein Streifen mit 2 × `N_LOGICAL` logischen LEDs behandelt, von der linken Spitze über den Helm zur rechten Spitze. Die Firmware bildet dafür das linke Horn umgekehrt ab (Spitze → Basis), weil die physische Richtung beider Hörner Basis → Spitze ist.

### 4.3 Eingebaute Effekte

- **F-EFF-1**: Die Firmware enthält einen Satz eingebauter Effekte. Vorschlag für den Start:
  | Effekt | Parameter |
  |---|---|
  | Aus | – |
  | Statische Farbe | Farbe |
  | Lauflicht | Farbe, Tempo, Schweiflänge, Richtung (aufwärts, abwärts, hin und her) |
  | Pulsieren / Atmen | Farbe, Tempo |
  | Feuer / Flackern | Farbpalette (Feuer, Eis, …), Intensität |
  | Regenbogen | Tempo, Richtung |
  | Zwei-Farben-Wechsel / Blinken | Farbe 1, Farbe 2, Tempo |
  | Funkeln (Sparkle) | Grundfarbe, Funkelfarbe, Dichte |
  | Füllen von unten oder von oben | Farbe, Tempo, Ablauf, Richtung |
- **F-EFF-2**: Jeder Effekt beschreibt seine Parameter selbst (Name, Typ, Wertebereich, Standardwert). Die App liest diese Beschreibung vom Helm und baut die Bedienelemente daraus. So braucht ein neuer Effekt in der Firmware keine Änderung an der App.
- **F-EFF-3**: Es gibt die Parametertypen Farbe (RGB), Zahl mit Bereich (z. B. Tempo) und Auswahl (z. B. Richtung oder Palette).
- **F-EFF-4**: Alle Effekte funktionieren in allen drei Horn-Modi, im Modus „durchgehend“ also auf 2 × `N_LOGICAL` LEDs.
- **F-EFF-5**: Die Standardfarbe der Effekte ist **Rot**, weil das Festival in Weihnachtsstimmung ist und meist nur Rot gebraucht wird.

### 4.4 Eigene Animationen (Keyframes)

- **F-KEY-1**: Eine eigene Animation besteht aus einer Folge von Keyframes. Jeder Keyframe enthält die Farben aller **logischen** LEDs eines Horns (`N_LOGICAL` × RGB), eine Haltezeit und eine Übergangszeit zum nächsten Keyframe.
- **F-KEY-2**: Zwischen zwei Keyframes wird entweder hart umgeschaltet oder linear überblendet, wählbar pro Keyframe über die Übergangszeit (0 = hart).
- **F-KEY-3**: Eine Animation läuft endlos in einer Schleife.
- **F-KEY-4**: Eigene Animationen werden auf dem Helm im Flash gespeichert (LittleFS) und bleiben über Neustarts erhalten.
- **F-KEY-5**: Der Helm speichert bis zu **16 eigene Animationen** mit je bis zu **64 Keyframes**. Bei 10 logischen LEDs sind das 30 Byte Farben plus 4 Byte Zeiten pro Keyframe, also etwa 2,2 KB pro Animation und insgesamt höchstens etwa 35 KB.
- **F-KEY-5a**: Eine Animation speichert, für wie viele logische LEDs sie erstellt wurde. Passt die Zahl nicht zur Firmware, etwa nach einer Änderung des Mappings, lehnt der Helm die Animation ab, und die App meldet das.
- **F-KEY-6**: Über BLE lassen sich eigene Animationen auflisten, hochladen, auslesen, umbenennen und löschen.
- **F-KEY-7**: Ein Upload wird erst nach vollständigem und fehlerfreiem Empfang übernommen (Längen- und CRC-Prüfung). Ein abgebrochener Upload hinterlässt keine kaputte Datei.
- **F-KEY-8**: Im Modus „gespiegelt“ gilt eine Animation für beide Hörner, im Modus „getrennt“ kann jedes Horn eine andere zeigen.
- **F-KEY-9**: Eigene Animationen haben keine eigenen Parameter. Auf sie wirken nur die **globale** Helligkeit und ein **globaler** Tempo-Faktor.

### 4.5 Zustand und Persistenz

- **F-PERS-1**: Änderungen aus der App wirken sofort, gelten aber **nur bis zum Ausschalten**. Sie werden nicht automatisch gespeichert.
- **F-PERS-2**: Über die App kann man die aktuelle Szene ausdrücklich **als Start-Szene speichern**. Sie liegt im NVS.
- **F-PERS-3**: Nach dem Einschalten lädt der Helm die Start-Szene. Fehlt sie oder ist sie ungültig, etwa weil die referenzierte eigene Animation gelöscht wurde, zeigt er einen fest einkompilierten Standard-Effekt.
- **F-PERS-4**: Der Gerätename bleibt im NVS gespeichert (max. 20 Byte UTF-8).
- **F-PERS-5**: Der Helm leuchtet **sofort** nach dem Einschalten. Die bisherige Boot-Verzögerung von 3 s entfällt. Firmware wird per BLE-OTA (NF-WART-4) oder über USB geflasht, entweder direkt aus der Web-App (F-USB-*) oder mit PlatformIO. Klappt das automatische Umschalten in den Download-Modus nicht, hilft der BOOT-Taster.
- **F-PERS-6**: Die Sperre (F-LOCK-*) wird **nicht** gespeichert. Nach einem Neustart ist jeder Helm entsperrt.

### 4.6 BLE

- **F-BLE-1**: Der Helm advertised dauerhaft, solange keine Verbindung besteht, und wird nach dem Trennen sofort wieder sichtbar.
- **F-BLE-2**: Das Advertising enthält die Service-UUID (für den Filter der App) und den Gerätenamen (Legacy-Advertising, kompatibel zu allen Smartphones).
- **F-BLE-3**: Die Animation läuft während Verbindungsaufbau, Übertragungen und Trennung ohne sichtbares Ruckeln weiter. Während eines OTA-Updates ist eine vereinfachte Anzeige erlaubt (siehe F-OTA-5).
- **F-BLE-4**: Mindestens 2 Clients können gleichzeitig mit einem Helm verbunden sein, z. B. zwei Handys, sofern der Helm nicht gesperrt ist. Ändert ein Client die Szene, werden alle Clients per Notify informiert.
- **F-BLE-5**: Ein Info-Bereich liefert die Firmware-Version, die Protokoll-Version und die Fähigkeiten (Anzahl LEDs pro Horn, Effektliste, freier Speicher für Animationen, Sperrstatus).
- **F-BLE-6**: Das Protokoll ist versioniert. Die App erkennt inkompatible Firmware-Stände und zeigt einen Hinweis an.

### 4.7 Zugriffsschutz

Ziel: Wer die App hat, kann jeden Helm steuern. Wer nur ein Bluetooth-Handy, aber nicht die App hat (z. B. nRF Connect), soll nicht versehentlich oder aus Neugier etwas verändern können. Die Absicherung soll **einfach** sein und muss keinem gezielten Angriff standhalten.

- **F-SEC-1**: Nach dem Verbinden schreibt die App einen festen Schlüssel (z. B. 16 Byte) in die Auth-Characteristic. Stimmt er, nimmt der Helm für diese Verbindung Schreibzugriffe an, sonst lehnt er alle Schreibzugriffe ab.
- **F-SEC-2**: Der Schlüssel ist in Firmware und App fest im Code hinterlegt und für alle Helme gleich.
- **F-SEC-3**: Lesende Zugriffe auf Name, Szene und Info dürfen ohne Schlüssel möglich sein.

### 4.8 Sperre

- **F-LOCK-1**: Ein verbundenes und authentifiziertes Handy kann den Helm **sperren**. Danach nimmt der Helm nur noch Verbindungen dieses Handys an.
- **F-LOCK-2**: Weil Handys ihre Bluetooth-Adresse regelmäßig wechseln (Privacy-Adressen), wird das Handy nicht an der Adresse erkannt, sondern an einer **Client-ID**. Die App erzeugt sie einmalig zufällig und speichert sie lokal. Beim Sperren merkt sich der Helm diese ID im RAM.
- **F-LOCK-3**: Solange der Helm gesperrt ist, muss jede neue Verbindung innerhalb kurzer Zeit (z. B. 2 s) die passende Client-ID vorweisen, sonst trennt der Helm sie. Bereits bestehende Verbindungen anderer Handys werden beim Sperren getrennt.
- **F-LOCK-4**: Das sperrende Handy kann die Sperre über die App wieder aufheben.
- **F-LOCK-5**: Die Sperre gilt nur bis zum Neustart (F-PERS-6). Danach kann sich wieder jeder verbinden. Das ist zugleich der Notausgang, falls das sperrende Handy weg ist oder seine App-Daten gelöscht wurden.
- **F-LOCK-6** (optional): Der Sperrstatus wird im Advertising signalisiert, damit die App gesperrte Helme schon vor dem Verbinden kennzeichnen kann.

### 4.9 Firmware-Update über BLE (OTA)

- **F-OTA-1**: Die Firmware lässt sich über BLE aus der Web-App aktualisieren. Die aktuelle `.bin`-Datei liegt **auf dem Webspace** neben der App, mit einer kleinen Versionsdatei (z. B. `firmware.json` mit Version und Prüfsumme). Die App lädt sie beim Update vom Webspace. Wenn ein Service Worker verfügbar ist, darf sie sie zusätzlich zwischenspeichern.
- **F-OTA-2**: OTA erfordert eine Authentifizierung (F-SEC-1) und ist nur möglich, wenn der Helm nicht von einem anderen Handy gesperrt ist.
- **F-OTA-3**: Die Partitionierung sieht zwei App-Slots (OTA_0/OTA_1) und eine LittleFS-Partition vor. Eigene Animationen und NVS bleiben bei einem Update erhalten.
- **F-OTA-4**: Ein Update wird erst nach vollständiger Übertragung und erfolgreicher Prüfung (Länge, Prüfsumme bzw. Image-Validierung des ESP-IDF) aktiviert. Bei Abbruch läuft die alte Firmware weiter.
- **F-OTA-5**: Während des Updates zeigt der Helm den Fortschritt auf den LEDs an, z. B. als Füllbalken. Die App zeigt Fortschritt und geschätzte Restdauer.
- **F-OTA-6**: Startet die neue Firmware nicht korrekt, kehrt der Helm automatisch zur vorherigen Version zurück (App-Rollback des ESP-IDF).
- **F-OTA-7**: Die App zeigt die installierte und die angebotene Firmware-Version an und warnt vor einem Downgrade.

## 5. Funktionale Anforderungen – Web-App

### 5.1 Verbindung

- **F-APP-1**: Die App findet Helme über den Service-UUID-Filter von Web Bluetooth.
- **F-APP-2**: Die App kann **mehrere Helme gleichzeitig** verbunden halten und listet sie mit Name und Verbindungsstatus auf. Die App setzt **keine eigene Obergrenze**, die Grenze ergibt sich allein aus Browser und Handy.
- **F-APP-3**: Jeder Helm muss pro Sitzung einzeln über den Geräte-Dialog des Browsers hinzugefügt werden, weil Web Bluetooth das so verlangt. Wo der Browser es unterstützt (`navigator.bluetooth.getDevices()`), verbindet die App bekannte Helme ohne erneute Auswahl neu.
- **F-APP-4**: Bricht eine Verbindung ab, zeigt die App das deutlich an und bietet eine Neuverbindung an, möglichst automatisch.
- **F-APP-5**: Direkt nach dem Verbinden sendet die App automatisch den Schlüssel (F-SEC-1) und die Client-ID (F-LOCK-2).

### 5.2 Steuerung

- **F-APP-6**: Für jeden Helm lassen sich Effekt bzw. eigene Animation, Parameter, Horn-Modus, Helligkeit und Tempo-Faktor wählen.
- **F-APP-7**: **Gruppensteuerung**: Man kann mehrere oder alle verbundenen Helme auswählen und ihnen dieselbe Szene schicken. Die Szene wird nacheinander an alle Helme gesendet. Phasengleiches Abspielen ist **nicht** gefordert.
- **F-APP-8**: Änderungen an Reglern wie Helligkeit, Tempo oder Farbe werden live übertragen. Bei schnellen Änderungen wird nur der jeweils neueste Wert gesendet.
- **F-APP-9**: Über die Schaltfläche „Als Start-Szene speichern“ wird die aktuelle Szene pro Helm oder für die ausgewählte Gruppe gespeichert.
- **F-APP-10**: Gerätename ändern.
- **F-APP-11**: **Helm sperren / entsperren**: Für jeden verbundenen Helm gibt es neben dem Verbindungsstatus einen Schalter „für andere sperren“ (F-LOCK-*). Die App zeigt den Sperrstatus deutlich an. Beim Sperren weist sie in einer kurzen Meldung darauf hin, dass die Sperre bis zum Ausschalten gilt.
- **F-APP-12**: Ist ein Helm von einem anderen Handy gesperrt, zeigt die App beim Verbindungsversuch eine verständliche Meldung („Helm ist gesperrt“) statt eines technischen Fehlers.

### 5.3 Animations-Editor

- **F-APP-13**: Ein Editor zeigt ein Horn als `N_LOGICAL` gleich große LEDs. Man wählt eine Farbe und tippt LEDs an, um sie einzufärben.
- **F-APP-14**: Keyframes lassen sich hinzufügen, duplizieren, löschen und umsortieren. Pro Keyframe werden Halte- und Übergangszeit eingestellt. Ein neuer, leerer Keyframe hat 100 ms Haltezeit und 500 ms Übergang.
- **F-APP-15**: Die App zeigt eine Live-Vorschau der Animation im Browser, auch ohne verbundenen Helm.
- **F-APP-16**: Animationen werden lokal in der App (Browser-Speicher) verwaltet und können auf einen oder mehrere Helme hochgeladen werden.
- **F-APP-17** (optional): Animationen lassen sich als Datei exportieren und importieren, z. B. um sie auf andere Handys zu übertragen.
- **F-APP-17a**: Der Editor bietet vordefinierte Animationen als Vorlagen an (z. B. Zuckerstange, Weihnachtslichter, Herzschlag, Glut, Blaulicht, Regenbogen-Treppe, Blitz). Eine Vorlage wird für die LED-Anzahl des verbundenen Helms erzeugt und als normale Animation in „Meine Animationen“ abgelegt, wo man sie ändern und hochladen kann.

### 5.4 Firmware-Update

- **F-APP-18**: Die App bietet in einem eigenen, etwas versteckten Bereich (z. B. „Wartung“) das Firmware-Update per BLE (F-OTA-*) und das Flashen per USB (F-USB-*) an.
- **F-APP-19**: Während eines Updates warnt die App davor, die Seite zu verlassen, das Display zu sperren oder den Helm auszuschalten.
- **F-APP-19a**: Unter „Wartung“ kann man bei der Firmware eine kurze Änderungsliste (Changelog) auf Deutsch aufklappen. Versionen, die neuer sind als die auf dem Helm installierte, sind hervorgehoben. Die Einträge stehen in `webapp/changelog.json` und werden bei jeder neuen Firmware-Version ergänzt.

### 5.4a Firmware per USB flashen

Wenn BLE-OTA nicht geht, lässt sich ein Helm per USB-Kabel direkt aus der Web-App flashen: ein neuer XIAO ohne Helm-Firmware, eine Firmware, die nicht mehr startet oder kein BLE mehr anbietet, oder eine geänderte Partitionstabelle (die kann OTA nicht ändern, F-OTA-3). PlatformIO wird dafür nicht gebraucht.

- **F-USB-1**: Im Bereich „Wartung“ kann man einen per USB angeschlossenen Helm mit der Firmware-Version flashen, die auf dem Webspace angeboten wird (`firmware.json`, F-OTA-1). Eine BLE-Verbindung ist dafür nicht nötig.
- **F-USB-2**: Die App nutzt die Web Serial API und das ROM-Bootloader-Protokoll des ESP32. Dafür kommt `esptool-js` von Espressif (Apache-2.0) zum Einsatz. Die Bibliothek liegt als fertiges ES-Modul mit Lizenzdatei lokal im Projekt, z. B. in `webapp/vendor/` (NF-STIL-20). Die App bleibt ohne Build-Schritt lauffähig.
- **F-USB-3**: Die App versetzt den Helm automatisch in den Download-Modus (Reset-Sequenz über USB-Serial-JTAG). Klappt das nicht, zeigt sie eine Anleitung: Helm ausschalten und USB abziehen, BOOT-Taster gedrückt halten, USB einstecken, Taster loslassen, erneut versuchen.
- **F-USB-4**: Die App erkennt den Chip (ESP32-C3 oder -C6) und wählt das passende Image aus `firmware.json`. Gibt es keins, bricht sie mit einer verständlichen Meldung ab. Vor dem Start zeigt sie Chip und angebotene Version. Die installierte Version ist per USB nicht bekannt, eine Downgrade-Warnung wie bei F-OTA-7 entfällt.
- **F-USB-5**: Geschrieben werden Bootloader, Partitionstabelle, `otadata`-Startdaten (`boot_app0.bin`) und die App, jeweils einzeln an ihrem Offset. Ein zusammengeführtes Gesamt-Image ist nicht erlaubt, weil es die Lücken dazwischen und damit den NVS-Bereich überschreiben würde. NVS und LittleFS bleiben so erhalten: Gerätename, Start-Szene und eigene Animationen überstehen das Flashen. Passen sie nach einer geänderten Partitionstabelle nicht mehr, gilt NF-ROB-2.
- **F-USB-6** (optional): Mit der Option „Werkszustand“ löscht die App vorher den gesamten Flash. Weil dabei Name, Start-Szene und eigene Animationen verloren gehen, fragt sie ausdrücklich nach.
- **F-USB-7**: Vor dem Schreiben prüft die App Größe und CRC32 jeder Datei gegen `firmware.json`. Nach dem Schreiben prüft sie jeden Bereich per MD5 im Bootloader (`esptool-js`). Danach startet sie den Helm neu. Schlägt etwas fehl, meldet die App das verständlich und erlaubt einen neuen Versuch. Der ROM-Bootloader ist immer erreichbar, ein Helm kann also nicht unbrauchbar werden.
- **F-USB-8**: Die App zeigt Fortschritt und geschätzte Restdauer und warnt wie bei F-APP-19 davor, die Seite zu verlassen oder das Kabel abzuziehen.
- **F-USB-9**: USB-Flashen braucht Web Serial, also Chrome oder Edge auf dem Desktop (Windows, macOS, Linux). Auf Android geht es nur, wenn der Browser Web Serial über USB unterstützt, auf iOS gar nicht. Fehlt Web Serial, blendet die App die Funktion aus und nennt den Grund. Belegt ein anderes Programm die Schnittstelle (z. B. `pio device monitor`) oder fehlen unter Linux die Rechte (Gruppe `dialout`), zeigt sie einen Hinweis dazu.
- **F-USB-10**: Zugriffsschutz (F-SEC-*) und Sperre (F-LOCK-*) gelten beim USB-Flashen nicht. Wer den Helm per Kabel anschließt, hat physischen Zugriff und gilt damit als berechtigt.
- **F-USB-11**: Der Firmware-Build legt neben dem App-Image auch `bootloader.bin`, `partitions.bin` und `boot_app0.bin` in `webapp/firmware/` ab und trägt sie mit Offset, Größe und CRC32 pro Chip in `firmware.json` ein. Die bisherigen Felder bleiben unverändert, damit BLE-OTA weiter funktioniert. Wo ein Service Worker läuft, speichert er auch diese Dateien zwischen (F-OTA-1).

### 5.5 Auslieferung und Plattformen

- **F-APP-20**: Die App ist vollständig **online im Browser nutzbar**, eine Installation ist nicht nötig. Zusätzlich ist sie als PWA installierbar und nach dem ersten Laden offline nutzbar (Service Worker), wo der Browser das unterstützt. Funktioniert das auf einer Plattform nicht (z. B. Bluefy), ist das kein Fehler.
- **F-APP-21**: Die App wird als statische Dateien über HTTPS auf dem all-inkl-Webspace gehostet. Es gibt kein Backend.
- **F-APP-22**: Unterstützte Plattformen:
  - Android: Chrome oder Edge
  - iOS: Bluefy-Browser, weil Safari kein Web Bluetooth unterstützt. Dort genügt die Online-Nutzung.
  - Desktop: Chrome oder Edge, zum Entwickeln und Testen sowie zum Flashen per USB (F-USB-9)
- **F-APP-23**: Unterstützt der Browser kein Web Bluetooth, zeigt die App plattformspezifische Hinweise an.
- **F-APP-24**: Die Bedienung ist auf Smartphones optimiert: große Touch-Ziele, auch im Dunkeln gut ablesbar (dunkles Design). Farben wählt man direkt auf der Seite statt im Farbdialog des Systems: vorgegebene Farbfelder, dahinter Schieberegler für Farbton, Sättigung und (im Editor) Helligkeit. Schieberegler reagieren auf dem Touchscreen erst auf eine klare Wischbewegung zur Seite oder ein Antippen, nicht schon auf den Beginn einer Scroll-Geste.

## 6. Nicht-funktionale Anforderungen

### 6.1 Strom

- **NF-STROM-1**: WLAN bleibt aus, die CPU läuft mit 80 MHz, die BLE-Sendeleistung ist niedrig (3 dBm) und das Advertising-Intervall lang (200 bis 500 ms).
- **NF-STROM-2**: Die Helligkeit wird **nur** über den festen Maximalwert `MAX_BRIGHTNESS` im Firmware-Code begrenzt (F-LED-4). Es gibt keine dynamische Strombegrenzung. Der Wert wird so gewählt, dass der typische Betrieb, also **rote** Effekte, die Laufzeit aus NF-STROM-4 erreicht. Voll weißes Leuchten ist selten und darf die Laufzeit verkürzen.
- **NF-STROM-3**: Zwischen zwei Frames wird nicht aktiv gewartet. Die CPU idlet über `delay()` bzw. `vTaskDelay()`.
- **NF-STROM-4**: Die Akkulaufzeit beträgt mindestens **5 h** mit dem 1000-mAh-Akku. Grobe Rechnung:
  | Posten | Strom |
  |---|---|
  | Verfügbar: ca. 85 % von 1000 mAh über 5 h | ca. 170 mA im Mittel |
  | ESP32 mit BLE bei 80 MHz | ca. 25–35 mA |
  | Ruhestrom von 20 × WS2812B (auch wenn dunkel) | ca. 10–20 mA |
  | **Bleibt für das Leuchten der LEDs** | **ca. 115–135 mA im Mittel** |

  Bei Rot leuchtet nur ein Farbkanal, also etwa ein Drittel des Weiß-Stroms (grob 12–15 mA pro LED bei vollem Rot). Mit `MAX_BRIGHTNESS` = 50 % und 20 genutzten LEDs (alle gedimmt, im Mittel ca. 53 %) ergibt sich bei dauerhaft vollem Rot grob 65–80 mA. Das liegt deutlich im Budget. Dauerhaftes volles Weiß (ca. 215 mA) liegt darüber und verkürzt die Laufzeit auf grob 4 h, was akzeptiert wird (NF-STROM-2).- **NF-STROM-5**: Die LEDs laufen direkt am LiPo (4,2 V voll bis ca. 3,3 V leer). Mit sinkender Spannung werden Blau und Grün dunkler und die Farben verschieben sich. Das wird akzeptiert. Eine Farbkorrektur ist nicht gefordert, weil es keine Spannungsmessung gibt.

### 6.2 Robustheit

- **NF-ROB-1**: Ungültige Werte aus BLE, etwa außerhalb des Wertebereichs oder in falscher Länge, werden abgelehnt und führen nie zu einem Absturz.
- **NF-ROB-2**: Ist der Flash beschädigt oder voll, läuft der Helm mit dem Standard-Effekt weiter.
- **NF-ROB-3**: Zwischen BLE-Callbacks (NimBLE-Task) und Render-Loop werden Daten threadsicher ausgetauscht, wie im Durchstich mit Mutex bzw. Dirty-Flag. Langsame Operationen wie Flash-Schreiben laufen nicht im BLE-Callback.
- **NF-ROB-4**: Ein Watchdog startet den Helm bei einem Hänger neu.

### 6.3 Wartbarkeit

- **NF-WART-1**: Die Firmware ist in Module gegliedert, z. B. LED-Ausgabe, Effekte, Keyframe-Player, Speicher, BLE-Protokoll, Zugriffsschutz/Sperre und OTA.
- **NF-WART-2**: Ein neuer eingebauter Effekt braucht nur eine neue Effekt-Klasse und einen Eintrag in einer Registry (siehe F-EFF-2).
- **NF-WART-3**: Das BLE-Protokoll ist in einer eigenen Datei dokumentiert, z. B. `PROTOKOLL.md`.
- **NF-WART-4**: Firmware-Updates laufen **über BLE-OTA** (F-OTA-*) und weiterhin über USB, entweder aus der Web-App (F-USB-*) oder mit PlatformIO. Klappt das automatische Umschalten in den Download-Modus nicht, hält man beim Einstecken bzw. Reset den BOOT-Taster gedrückt.

### 6.4 Code-Stil

**Allgemein (Firmware und App)**

- **NF-STIL-1**: Bezeichner und Kommentare im Code sind **englisch**. Dokumentation wie `ANFORDERUNGEN.md` und `PROTOKOLL.md` bleibt deutsch. Kommentare verweisen bei Bedarf auf Anforderungs-IDs, z. B. `// F-MAP-3: round only at the end`.
- **NF-STIL-2**: Kommentare erklären das **Warum** (Hardware-Eigenheiten, Timing, Stromverbrauch, Grenzen von BLE), nicht das Offensichtliche.
- **NF-STIL-3**: Keine magischen Zahlen. Pins, LED-Anzahlen, Zeiten, Grenzen und UUIDs stehen als benannte Konstanten an einer Stelle. Einheiten stehen im Namen, z. B. `STEP_MS`, `ADV_INTERVAL_MS`, `MAX_NAME_LEN`.
- **NF-STIL-4**: UUIDs, Befehlscodes und Struct-Layouts des BLE-Protokolls gibt es je **einmal** in Firmware und App. Beide verweisen auf `PROTOKOLL.md`. Ändert sich das Protokoll, werden Firmware, App, `PROTOKOLL.md` und die Protokoll-Version (F-BLE-6) gemeinsam angepasst.
- **NF-STIL-5**: Einrückung 2 Leerzeichen, keine Tabs, UTF-8, Zeilenende LF, Zeilenlänge möglichst ≤ 120 Zeichen. Eine `.editorconfig` im Projekt legt das fest.
- **NF-STIL-6**: Kein auskommentierter Code und keine Debug-Ausgaben im Commit. Debug-Logs laufen über ein abschaltbares Makro bzw. eine Log-Funktion.

**Firmware (C++)**

- **NF-STIL-7**: Benennung:
  | Element | Stil | Beispiel |
  |---|---|---|
  | Klassen, Structs, Enums | `PascalCase` | `KeyframePlayer`, `HornMode` |
  | Funktionen, Methoden, Variablen | `camelCase` | `renderFrame()`, `logicalIndex` |
  | Konstanten (`constexpr`), Enum-Werte | `UPPER_SNAKE_CASE` | `N_LOGICAL`, `MAX_BRIGHTNESS` |
  | Member-Variablen | `camelCase` mit Präfix `m_` | `m_lastFrameMs` |
  | Dateien | `snake_case` | `led_output.cpp`, `led_output.h` |
- **NF-STIL-8**: Jedes Modul (NF-WART-1) besteht aus `.h` in `include/` bzw. neben der `.cpp` und `.cpp` in `src/`. Header nutzen `#pragma once` und enthalten nur, was andere Module brauchen. Interne Hilfsfunktionen stehen in einem anonymen Namespace.
- **NF-STIL-9**: `constexpr` statt `#define`, `enum class` statt nackter Enums, Integer-Typen mit fester Breite (`uint8_t`, `uint16_t`, `uint32_t`) für alles, was über BLE übertragen oder gespeichert wird.
- **NF-STIL-10**: Keine dynamische Speicherreservierung (`new`, `malloc`, wachsende `std::vector`/`String`) im Render-Loop. Puffer werden beim Start fest angelegt.
- **NF-STIL-11**: Binär-Structs für BLE und Speicher sind `__attribute__((packed))`, little-endian und mit `static_assert(sizeof(...) == ...)` gegen das dokumentierte Layout abgesichert.
- **NF-STIL-12**: Zeiten werden mit `millis()` und vorzeichenlosen Differenzen verglichen (`now - start >= duration`), damit der Überlauf nach ca. 49 Tagen keine Rolle spielt.
- **NF-STIL-13**: Daten, die zwischen NimBLE-Task und Render-Loop geteilt werden, sind im Code als solche gekennzeichnet und nur über die vorgesehenen Zugriffsfunktionen mit Mutex bzw. Dirty-Flag erreichbar (NF-ROB-3).
- **NF-STIL-14**: Eingaben aus BLE werden am Eingang geprüft (Länge, Wertebereich, Version) und danach als gültig behandelt (NF-ROB-1). Fehler werden über Rückgabewerte gemeldet, nicht über Exceptions.
- **NF-STIL-15**: Formatierung per `clang-format` mit einer `.clang-format` im Projekt (Basis: Google-Stil, Einrückung 2, Spaltenlimit 120).

**Web-App (JavaScript)**

- **NF-STIL-16**: Modernes JavaScript als ES-Module (`import`/`export`), `const` vor `let`, kein `var`. Asynchroner Code mit `async`/`await` statt Callback-Ketten.
- **NF-STIL-17**: Benennung: Variablen und Funktionen `camelCase`, Klassen `PascalCase`, Konstanten `UPPER_SNAKE_CASE`, Dateien `kebab-case.js`.
- **NF-STIL-18**: Der BLE-Zugriff ist in einer eigenen Schicht gekapselt (z. B. eine Klasse `Helmet` pro Gerät). Die Oberfläche ruft nie direkt `navigator.bluetooth` oder Characteristics auf.
- **NF-STIL-19**: Jede BLE-Operation fängt Fehler ab und zeigt dem Nutzer eine verständliche Meldung (F-APP-12). Technische Details gehen nur in die Konsole.
- **NF-STIL-20**: Kein Build-Schritt nötig: Die App läuft so, wie sie im Repo liegt. Externe Bibliotheken werden nur eingesetzt, wenn sie deutlich Aufwand sparen, und liegen lokal im Projekt (kein CDN, wegen Offline-Betrieb, F-APP-20).
- **NF-STIL-21**: Formatierung per Prettier (Einrückung 2, einfache Anführungszeichen, Semikolons).

## 7. Vorschlag: Übertragung und Speicherung

Diese Skizze ist ein Startpunkt für die Umsetzung und keine feste Anforderung.

**BLE-Characteristics** (ein Service):

| Characteristic | Eigenschaften | Inhalt |
|---|---|---|
| Info | READ | Firmware-/Protokoll-Version, logische LEDs pro Horn (`N_LOGICAL`), freier Speicher, Sperrstatus |
| Effektkatalog | READ | Effekte mit Parameterbeschreibung (kompaktes JSON, ggf. in Blöcken gelesen) |
| Szene | READ / WRITE / NOTIFY | Aktuelle Szene als kompakter Binär-Struct mit Versionsbyte |
| Befehl | WRITE / NOTIFY | Befehle mit Antwort: „Start-Szene speichern“, „Animation löschen“, „umbenennen“, „Liste anfordern“, „sperren“, „entsperren“ … |
| Datentransfer | WRITE_NR / NOTIFY | Blockweiser Upload und Download eigener Animationen (Sequenznummer, Nutzdaten, CRC am Ende) |
| Auth | WRITE | Fester Schlüssel + Client-ID (z. B. 16 + 16 Byte) |
| OTA | WRITE_NR / NOTIFY | Start (Größe, Version, Prüfsumme), Datenblöcke, Abschluss. Der Helm quittiert per Notify (Flusskontrolle). |
| Gerätename | READ / WRITE | wie im Durchstich |

**Speicher auf dem Helm**:
- NVS: Gerätename, Start-Szene
- RAM (nicht persistent): Sperre (Client-ID des sperrenden Handys), Auth-Status pro Verbindung
- LittleFS: eigene Animationen, eine Datei pro Animation (Header mit Name, Anzahl Keyframes und CRC, danach die Keyframes binär)
- Partitionstabelle (4 MB Flash): NVS, otadata, 2 × App-Slot (je ca. 1,9 MB), LittleFS (mind. 64 KB)

**Firmware-Dateien auf dem Webspace** (`webapp/firmware/`, pro Chip): App-Image für BLE-OTA und USB, dazu Bootloader, Partitionstabelle und `boot_app0.bin` nur für USB (F-USB-11). Offsets beim ESP32-C3/-C6: Bootloader `0x0`, Partitionstabelle `0x8000`, `otadata` `0xE000`, App `0x10000`. Die Offsets stehen in `firmware.json`, damit die App sie nicht fest eingebaut hat.

**Blockgröße beim Transfer**: Die App richtet sich nach der ausgehandelten MTU (je nach Handy etwa 185 bis 512 Byte) und nimmt konservativ maximal 180 Byte Nutzdaten pro Block. Ein OTA-Image von ca. 1 MB dauert damit je nach Handy grob 1 bis 5 Minuten.

## 8. Abgrenzung (nicht im Umfang)

- Akkustandsmessung und Unterspannungsabschaltung
- Bedienelemente am Helm außer dem Hauptschalter (und dem BOOT-Taster fürs USB-Flashen)
- Kryptografisch sicherer Zugriffsschutz (Challenge-Response, Pairing/Bonding), änderbarer Schlüssel
- Dauerhafte Sperre über einen Neustart hinaus
- Phasengenaue oder dauerhafte Synchronisation mehrerer Helme
- Helm-zu-Helm-Kommunikation
- WLAN, Cloud-Anbindung oder Backend-Server
- Native Apps (Android/iOS)
- USB-Flashen beliebiger lokaler Firmware-Dateien aus der Web-App (dafür gibt es PlatformIO bzw. per BLE die Schaltfläche „Datei …“)
- USB-Flashen vom iPhone oder iPad
- Musik- oder Sound-Reaktion

## 9. Offene Punkte

Derzeit keine.

## 10. Vorgeschlagene Umsetzungsreihenfolge

1. Hardware auf zwei Streifen an D1/D10 umstellen, Boot-Verzögerung entfernen, Render-Loop mit fester Bildrate, LED-Mapping physisch ↔ logisch, Horn-Modi „gespiegelt“, „getrennt“ und „durchgehend“
2. Effekt-Registry mit 3 bis 4 eingebauten Effekten, Szene-Struct, `MAX_BRIGHTNESS`
3. Partitionstabelle mit OTA-Slots und LittleFS; BLE-OTA früh umsetzen, damit weitere Updates ohne USB gehen
4. BLE-Protokoll v1 (Info, Effektkatalog, Szene, Befehl, Auth) und `PROTOKOLL.md`
5. Web-App: mehrere Helme verbinden, Szene steuern, Gruppensteuerung, Start-Szene speichern, Firmware-Update
6. Sperre (Client-ID, sperren/entsperren)
7. Keyframe-Player, LittleFS-Speicher und Datentransfer
8. Animations-Editor mit Vorschau in der App
9. Deployment auf all-inkl, PWA und Offline-Betrieb (optional)
10. Weitere Effekte, Feinschliff, Stromoptimierung anhand der Messungen
11. Firmware-Flashen per USB aus der Web-App: Export der Zusatzdateien im Build, `esptool-js` einbinden, Ablauf unter „Wartung“
