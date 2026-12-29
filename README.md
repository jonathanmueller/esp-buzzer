# ESP-Buzzer

Funk-Buzzer für Spielshows. Die Buzzer sprechen über ESP-NOW miteinander, ein Controller am PC verbindet sie mit einer Webseite.

Der Controller meldet sich am PC außerdem als **USB-Tastatur** an: Jedem Buzzer lässt sich eine Taste oder Tastenkombination zuweisen, die beim Buzzern getippt wird. Das geht auch ohne die Webseite.

## Aufbau

| Teil | Hardware | Aufgabe |
| --- | --- | --- |
| Buzzer | Seeed XIAO ESP32-C3, 38 WS2812B-LEDs, Akku | Taster, Licht, Spiellogik. Funktioniert auch ohne Controller. |
| Controller | Seeed XIAO ESP32-S3 am USB-Port | Verbindet Webseite und Buzzer, emuliert eine USB-Tastatur |
| Webseite | Chrome oder Edge | Status, Farben, Tasten, Spielregeln. Über WebUSB, Bluetooth ist noch in Arbeit. |

Es passen höchstens 10 Geräte in ein Netz. Alle brauchen denselben `VERSION_CODE` ([include/_config.h](include/_config.h)).

## Bedienung am Buzzer

| Aktion | Wirkung |
| --- | --- |
| Großer Taster | Buzzern. Die anderen sind gesperrt, solange er leuchtet. |
| Rückseite kurz drücken | Akkustand anzeigen, Bluetooth für 30 s einschalten |
| Rückseite 3 s halten | Ausschalten |
| Beide 2 s halten | Farbe einstellen: kurz drücken wechselt, lang drücken läuft durch den Farbkreis, Rückseite speichert |

Ein Buzzer schaltet sich nach 5 Minuten ohne andere Geräte ab. Ist kein Controller an, auch nach 20 Minuten ohne Buzzern.

Spielmodi sind **Standard** (wer zuerst drückt) und **Simon Says** (ab 2 Buzzern).

Die Tasten werden auf der Webseite zugewiesen und im Buzzer gespeichert.

## Firmware

Mit [PlatformIO](https://platformio.org/):

```sh
pio run -e buzzer_device -t upload       # Buzzer
pio run -e controller_device -t upload   # Controller, Ports in platformio.ini anpassen
```

Nach Änderungen an den Strukturen in [include/comm.h](include/comm.h) `VERSION_CODE` erhöhen, [website/src/util.tsx](website/src/util.tsx) anpassen und alle Geräte neu flashen.

## Webseite

```sh
cd website
yarn install
yarn dev
```

Immer nur eine Seite gleichzeitig mit dem Controller verbinden.
