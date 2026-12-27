# Zapojení Raspberry Pi Zero 2 W

**BCM GPIO označuje signál v programu. Fyzický pin je pozice 1–40 na konektoru.**
Pin 1 určuj podle označení desky / oficiálního pinoutu, ne podle směru fotografie.
Vše propojuj při odpojeném napájení. GPIO Pi mají logiku 3,3 V.

## Dva HUB75 panely 64 × 32

Pi → **IN levého panelu**, jeho OUT → **IN pravého panelu**. Každý panel má
vlastní napájecí přívod 5 V ze zdroje pro panely. Signály patří na vstupní
HUB75 konektor; tabulka je podle potisku signálů, nikoli pohledu na IDC zástrčku.

| Signál HUB75 | BCM GPIO | Fyzický pin Pi |
|---|---:|---:|
| R1 | 11 | **23** |
| G1 | 27 | **13** |
| B1 | 7 | **26** |
| R2 | 8 | **24** |
| G2 | 9 | **21** |
| B2 | 10 | **19** |
| A | 22 | **15** |
| B | 23 | **16** |
| C | 24 | **18** |
| D | 25 | **22** |
| CLK | 17 | **11** |
| LAT / STB | 4 | **7** |
| OE / OE− | 18 | **12** |
| Všechny kontakty GND | — | **6**, společná zem |

Mapování `regular`, 64 sloupců, 32 řádků, chain=2, **parallel=1**. Další paralelní
řetězce nepovolovat: spotřebovaly by piny ostatních periferií. Signál E se pro
současné panely s adresováním A–D nezapojuje. Některé panely značí horní/dolní
barvy R0/G0/B0 a R1/G1/B1 místo R1/G1/B1 a R2/G2/B2.

Nejprve přímé GPIO podle domluvy, krátké vodiče. Při nestabilitě doplnit
rychlé převodníky 3,3 → 5 V vhodné pro HUB75 (např. 74AHCT245), při zachování
stejného mapování. MatrixPortal S3 je měl zabudované.

## I²C: OLED a senzory

Všechny moduly připojit paralelně:

| Signál modulů | BCM GPIO / napájení | Fyzický pin |
|---|---|---:|
| SDA | GPIO2 | **3** |
| SCL | GPIO3 | **5** |
| VIN/VCC modulu podporujícího 3,3 V | 3,3 V | **1** |
| GND | GND | **9** |

| Modul | Adresa | Další spojení |
|---|---|---|
| SSD1306 128×64 | 0x3C | — |
| ADS1115 | 0x48 | ADDR → GND, MAX9814 OUT → A0 |
| LIS3DH | 0x18 nebo 0x19 | Zachovat současné nastavení SA0 |
| APDS9960 | 0x39 | Alternativa boop senzoru |
| VL53L1X | 0x29 | Alternativa k APDS9960 |

Použít jeden boop senzor; detekce preferuje APDS9960, pak VL53L1X. Předpokládají
se breakout moduly s podporou vstupního napájení 3,3 V. Například u Pololu
VL53L1X patří napájení na VIN, nikoli na výstup regulátoru VDD. Holý čip může
vyžadovat jiné napětí. SDA/SCL nesmějí mít pull-up na 5 V. Pi již pull-upy na
I²C obsahuje; další silné pull-upy nepřidávat bez kontroly stávajících modulů.

MAX9814: VCC → pin **1** (3,3 V), GND → společná GND, OUT → **ADS1115 A0**.
GAIN/A/R ponechat jako dosud. Mikrofonní analogový výstup nepřipojovat do GPIO Pi.

## Tlačítka

| Funkce | BCM GPIO | Fyzický pin | Druhý kontakt |
|---|---:|---:|---|
| Prev | 5 | **29** | GND, např. **39** |
| Next | 6 | **31** | GND |
| Confirm / OK | 16 | **36** | GND |

Vstupy mají interní pull-up; stisk = spojení s GND. Změnu potvrzujeme po 25 ms
stabilního stavu. Samostatné Back není potřeba, zachovává se původní ovládání.

## Ventilátor Noctua NF-A4x10 5V PWM

| Vodič / kontakt ventilátoru | Pi | Fyzický pin |
|---|---|---:|
| +5 V (u tebe červený; tovární konektor má jinou barvu) | 5 V | **4** |
| Černý GND | GND | **34** |
| Modrý PWM vstup | GPIO12, digitální výstup | **32** |
| Nepoužívaný výstup otáček | Nezapojovat | — |

0 % = trvale LOW, 100 % = trvale HIGH (3,3 V). Motor je napájený přes 5 V,
GPIO ovládá pouze řídicí vstup. PWM periférie ani výkonový spínací tranzistor
se pro tuto dvojici stavů nepoužívají. Napájení Pi musí počítat i s ventilátorem
(podle výrobce maximálně 70 mA). Při řádném zastavení aplikace se nastaví ON.

## Napájení a první kontrola

- Pi napájet běžným 5V přívodem PWR IN. Panely přímo z dostatečně dimenzovaného
  5V zdroje, nikdy přes piny 2/4 Pi.
- Propojit zem zdroje panelů, HUB75, Pi, senzorů a ventilátoru. Proud panelů vést
  vlastními napájecími vodiči; nesmí protékat tenkými zemními vodiči přes Pi.
- Při oddělených zdrojích propojit GND, nepropojovat automaticky jejich +5V větve.
- Nejdřív panel test R/L, potom jednotlivé I²C moduly, tlačítka a ventilátor.

Zdroje: [Raspberry Pi GPIO](https://www.raspberrypi.com/documentation/computers/raspberry-pi.html#gpio),
[HUB75 regular](https://github.com/hzeller/rpi-rgb-led-matrix/blob/master/wiring.md),
[Noctua specifikace](https://www.noctua.at/en/products/nf-a4x10-5v-pwm/specifications).
