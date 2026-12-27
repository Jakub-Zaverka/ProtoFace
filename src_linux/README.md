# ProtoFace pro Raspberry Pi OS / Pi Zero 2 W

Nativní C++17 aplikace sdílí `core.cpp`, vykreslování, BMP/MPH assety, senzory,
kalibrace i OLED menu s `src_c`. ESP32 sestavení zůstává samostatné. ESP-NOW
tento port nepoužívá. Ventilátor má pouze 0/100 %, běžným GPIO.

**[Zapojení GPIO](wiring.md)** · **[Aktualizace přes SCP](deploy.md)**

## Příprava Pi přes SSH

V Raspberry Pi Imageru vyber **Raspberry Pi OS Lite (64-bit)** pro Zero 2 W.
Nastav svého uživatele, hostname, Wi-Fi, zemi a povol SSH. Příklady níže používají
uživatele `alan` a hostname `protogen.local`; nahraď je svými hodnotami.
Používáme systemd a vestavěný NetworkManager (Bookworm a novější).

Před připojením periferií lze vše spustit s `--headless`. V tomto režimu funguje
web a aplikační logika, GPIO jsou virtuální a připojení dál zajišťuje OS.
Headless sám nespravuje domácí Wi-Fi ani AP.

Pro skutečný hardware uprav `/boot/firmware/config.txt`:

```ini
dtparam=i2c_arm=on,i2c_arm_baudrate=400000
dtparam=spi=off
dtparam=audio=off
```

Nepovoluj `w1-gpio` na GPIO4, PWM overlay na GPIO12 ani SPI na GPIO7–11.
HUB75 používá PWM hardware a GPIO18. Do `/etc/modules-load.d/protoface.conf`
dej `i2c-dev`; případně zakaž `snd_bcm2835` v `/etc/modprobe.d/protoface.conf`
řádkem `blacklist snd_bcm2835`. Po změně boot konfigurace restartuj Pi.
Oficiální popis [konfigurace Raspberry Pi OS](https://www.raspberrypi.com/documentation/computers/configuration.html).

## První přenos a instalace

Na Windows v kořeni projektu vytvoř čistý archiv zdrojů a pošli ho přes SCP:

```powershell
.\deploy_pi.ps1 -PackageOnly -ArchivePath .\protoface-source.tar.gz
scp .\protoface-source.tar.gz alan@protogen.local:~/
ssh alan@protogen.local
```

Archiv obsahuje instalátor, veřejné zdroje a assety, vynechává místní hesla
v `settings.toml`, uložený stav a build cache. Existující archiv se nepřepíše.
Na Pi po přihlášení:

```sh
mkdir -p ~/protoface
tar -xzf ~/protoface-source.tar.gz -C ~/protoface
cd ~/protoface
sudo sh src_linux/install.sh --headless
sudo systemctl start protoface
```

Varianta bez `--headless` nainstaluje výchozí volby pro skutečné panely.
Instalátor přidá balíčky přes `apt-get`, sestaví program s HUB75 backendem,
spustí CTest a nainstaluje aplikaci i assety. Službu povolí po bootu, ale hned
ji nespouští. Zachová existující TOML i `/etc/default/protoface`. Sestavuje
jedním procesem kvůli 512 MB RAM; první sestavení stahuje připnuté knihovny.
Potřebuje internet a správný systémový čas.

Pokud už je služba nasazovaná verzovaným deploy skriptem, instalátor ji odmítne
přepsat. Další aktualizace prováděj podle [deploy.md](deploy.md).

## Volby služby a první zapnutí panelů

Volby jsou v **`/etc/default/protoface`**, například pro holé Pi:

```sh
PROTOFACE_ARGS="--headless"
```

Pro skutečný hardware se zachováním Wi-Fi z Imageru:

```sh
PROTOFACE_ARGS="--panel-bits 8 --slowdown 1 --no-network-management"
```

Po úpravě voleb stačí `sudo systemctl restart protoface`.
Před prvním spuštěním služby s panely proveď samostatný test:

```sh
sudo systemctl stop protoface
sudo /usr/bin/protoface --panel-test --run-seconds 30 --panel-bits 8 --slowdown 1
```

Po zavedení verzovaného deploy použij místo `/usr/bin/protoface` binárku
`/opt/protoface/current/bin/protoface` a pro panel test přidej
`--assets /opt/protoface/current/share/protoface`.
Pravý panel má ukázat červené **R**, levý modré **L**. Při prohození přidej
`--swap-halves` a zachovej jej také v `PROTOFACE_ARGS`. Framebuffer je pravý
panel 0–63, levý 64–127. Obnovování vypisuje upstream knihovna do terminálu.

Při chybných pixelech zkontroluj napájení a zem, zkrať vodiče a zkus
`--slowdown 2`. Pokud nestačí, doplň převodníky logických úrovní. Pro lepší
obnovování zkoušej hloubky 8 → 6 → 4 → 2. Cíl je stabilní obraz alespoň 200 Hz;
osmibitová hloubka není zaručená bez fyzického měření.

## Nastavení a přepínání Wi-Fi / AP

První instalace zachová síť z Imageru. Výchozí `--no-network-management`
nebo `--headless` znamená, že ProtoFace síť nepřepíná. Přepínače Wi-Fi v menu
v tomto režimu pouze uloží volbu pro budoucí spravovaný provoz.

Pro přepínání sítě aplikací nejprve nastav `/etc/protoface/settings.toml`
(oprávnění 0600): hlavní a případně záložní SSID/heslo, `AP_SSID`, `AP_PASSWORD`
a `DEVICE_HOSTNAME`. Formát z původního firmware je zachován. Výchozí AP je
`Alan-Protogen`; bez hesla je otevřený. Režim Wifi_Connect / Wifi_Broadcast
zvol webem nebo menu a pak odeber `--no-network-management` z voleb služby
a restartuj ji. Pokud byl aktivní headless, nahraď jej volbami pro hardware.
Přechod může ukončit SSH spojení a změnit adresu.

NetworkManager zůstává zapnutý. Pomocník používá vlastní dočasné profily
`protoface-*`, nemění ani nemaže profily Imageru. Nespouštěj nad `wlan0`
další samostatný hostapd, dnsmasq nebo DHCP klient. Hesla nejdou do argumentů
příkazů ani logů; runtime profily jsou pouze pro roota. Podrobnosti formátu:
[NetworkManager keyfiles](https://www.networkmanager.dev/docs/api/latest/nm-settings-keyfile.html).

Wifi_Connect zkusí hlavní/záložní profil, maximálně dva pokusy po 10 s; s jediným
profilem jej zkusí dvakrát. Potom uloží Wifi_Connect OFF a Wifi_Broadcast ON.
AP má adresu **192.168.4.1**, kanál 1 a DHCP z NetworkManageru. Selhání AP
opakuje po 5 s; odpojení STA zahájí nové dva pokusy. Přepnutí sítě zruší mirror
relaci. Profil AP používá režim NM `shared`, který může sdílet jiné dostupné
připojení; rozsah DHCP vybírá NetworkManager.

Runtime volby v `/var/lib/protoface/pfs` a `speak` mají přednost před TOML jako
původní NVS. Pro první import lze dodat `runtime.pfs` do kořene assetů; automatický
import ESP32 NVS se neprovádí. Historických 50 % ventilátoru znamená 100 %.
Při řádném zastavení se řídicí vodič ventilátoru nastaví na HIGH.

## Provoz a diagnostika

```sh
sudo systemctl status protoface
sudo journalctl -u protoface -n 80
sudo journalctl -u protoface -f
sudo timedatectl set-ntp true
```

HTTP používá port 80, UDP mirror 4242. Funguje stávající desktopový
`ProtoFace.Mirror`; web funguje i bez OLED. Časové pásmo aplikace je Europe/Prague.
Pro mDNS a stejné jméno během bootu nastav hostname také v Imageru/OS.
`/api/mirror` hlásí `platform: linux`, backend a nakonfigurovanou hloubku;
hardwarový refresh a DMA metriky zůstávají `null`. `/api/perf` hlásí digitální
ventilátor a hodnoty pouze 0/100 %. Menu HW Reset po 300 ms restartuje OS.
Služba běží jako root kvůli přímému HUB75 přístupu a GPIO.

Systémové balíčky aktualizuje `sudo apt update` a `sudo apt full-upgrade`.
Kód ProtoFace aktualizuj přes SCP deploy; jeho rollback nevrací systémové balíčky.

## Testy bez Pi

```sh
cmake -S src_linux -B src_linux/build-host -G Ninja -DPROTO_MATRIX=OFF
cmake --build src_linux/build-host -j2
ctest --test-dir src_linux/build-host --output-on-failure
python3 src_linux/test/integration.py src_linux/build-host/protoface
```

Pro Docker je připraven Debian/glibc obraz:

```sh
docker build -t protoface-debian-test -f src_linux/Dockerfile .
docker run --rm -v "$PWD:/work" protoface-debian-test
```

CTest pokrývá jádro, protokol, panelovou matematiku, ukládání a emotes,
NetworkManager profily i deploy transakce. Integrační test spouští skutečný
HTTP/UDP server s `--headless`. Fyzické panely, senzory, Wi-Fi/AP a běžící
systemd služby je ještě nutné ověřit na Zero 2 W. Host testy neměří skutečnou
latenci GPIO ani refresh. ESP32/PlatformIO zůstává samostatný.

Při distribuci binárky dodrž licenci GPL upstream `rpi-rgb-led-matrix` a přilož
odpovídající zdroje a licenční informace ostatních závislostí.
