

```
                    ┌───────────────┐
                    │   (antenna)   │
             EN  ─┤ ●             ● ├─ D23   DOOR (reed to GND)
   K1 HX711 DT   ─┤ VP/36     D22  ├─ SCL   OLED SCL
   K2 HX711 DT   ─┤ VN/39     TX0  ├─ ──    leave free (USB serial)
   K3 HX711 DT   ─┤ D34       RX0  ├─ ──    leave free (USB serial)
   K4 HX711 DT   ─┤ D35       D21  ├─ SDA   OLED SDA
   K1 flow       ─┤ D32       D19  ├─ OK button (to GND)
   K2 flow       ─┤ D33       D18  ├─ NEXT button (to GND)
   K1 HX711 SCK  ─┤ D25       D5   ├─ K3 flow
   K2 HX711 SCK  ─┤ D26       TX2  ├─ TEMP DS18B20 data (GPIO17, 4.7 k to 3V3)
   K3 HX711 SCK  ─┤ D27       RX2  ├─ (free)
   K4 HX711 SCK  ─┤ D14       D4   ├─ LIGHT MOSFET module PWM
   spare (GPIO12)─┤ D12       D2   ├─ (free, blue on-board LED)
   (free)        ─┤ D13       D15  ├─ K4 flow
            GND  ─┤ GND       GND  ├─ GND
   5 V from buck ─┤ VIN       3V3  ├─ 3.3 V bus (HX711 VDD, DS18B20, pull-ups, OLED)
                    └─────[USB]─────┘
```

| Keg port | HX711 DT | HX711 SCK | Flow |
|---|---|---|---|
| K1 | GPIO36 (VP) | GPIO25 | GPIO32 |
| K2 | GPIO39 (VN) | GPIO26 | GPIO33 |
| K3 | GPIO34 | GPIO27 | GPIO5 |
| K4 | GPIO35 | GPIO14 | GPIO15 |

| Function | GPIO | Function | GPIO |
|---|---|---|---|
| OLED SDA / SCL | 21 / 22 | Door | 23 |
| NEXT / OK | 18 / 19 | Temp (DS18B20) | 17 |
| Light MOSFET PWM | 4 | free | 2, 12, 13, 16 |
8.67 L) and
   the beer name. Pour a few glasses and the flow K-factor tunes itself.
