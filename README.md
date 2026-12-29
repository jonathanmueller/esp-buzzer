# ESP-Buzzer

Funk-Buzzer für Spielshows

Das Repo enthält die [Firmware](src) für Buzzer und Controller und eine [Webseite](website) zum Konfigurieren.

## Aufbau

| Teil | Hardware | Aufgabe |
| --- | --- | --- |
| Buzzer | Seeed XIAO ESP32-C3, 38 WS2812B-LEDs, Akku | Spielt über ESP-NOW mit den anderen, auch ohne Controller |
| Controller | Seeed XIAO ESP32-S3 am USB-Port | Simuliert am PC eine Tastatur und tippt beim Buzzern die zugewiesene Taste |

## Bedienung am Buzzer

| Aktion | Wirkung |
| --- | --- |
| Großer Taster | Buzzern |
| Rückseite kurz drücken | Akkustand anzeigen, Bluetooth für 30 s einschalten |
| Rückseite 3 s halten | Ausschalten |
| Beide 2 s halten | Farbe einstellen. Kurz drücken wechselt, lang drücken läuft durch den Farbkreis, Rückseite speichert. |

Schaltet sich nach 5 Minuten ohne andere Geräte ab, ohne Controller auch nach 20 Minuten ohne Buzzern.

## Firmware flashen

Mit [PlatformIO](https://platformio.org/):

```sh
pio run -e buzzer_device -t upload
pio run -e controller_device -t upload   # Ports in platformio.ini anpassen
```

Nach Änderungen an den Strukturen in [include/comm.h](include/comm.h) `VERSION_CODE` erhöhen, [website/src/util.tsx](website/src/util.tsx) anpassen und alle Geräte neu flashen.

## Buzzer konfigurieren

Farben, Tasten, Spielregeln und Modus lassen sich auf der Webseite einstellen, in Chrome oder Edge:

```sh
cd website
yarn install
yarn dev
```

Bluetooth ist noch in Arbeit.
