# Aktualizace Pi přes SSH a SCP

Z Windows spouštěj [deploy_pi.ps1](../deploy_pi.ps1) v kořeni tohoto repozitáře.
Posílá aktuální místní zdrojové soubory včetně necommitnutých změn, sestaví je
na Pi a po úspěšných testech přepne službu. Git na Pi nepotřebuje přístup
k tvému repozitáři; používá se jen při stahování připnutých knihoven.

## Předpoklady

Na Pi už musí být jednou nainstalovaný a spuštěný ProtoFace podle
[README.md](README.md), Raspberry Pi OS Lite se systemd, Python 3 a funkční SSH/SCP.
Skript slouží k dalším aktualizacím; první konfiguraci GPIO a Wi-Fi provádí
instalační postup. Pi potřebuje místo pro zdroje, sestavení i předchozí verze
a při prvním sestavení také internet pro knihovny.

Ve Windows musí fungovat příkazy `ssh`, `scp`, `tar` a PowerShell 5.1 nebo novější.
Použij účet vytvořený v Imageru s neinteraktivním `sudo`. Výchozí parametry
skriptu jsou `-User pi -Elevation Sudo`; jiné jméno zadej přes `-User`.
Skript zachovává standardní ověřování SSH host key a neukládá hesla.

## Běžná aktualizace

V PowerShellu v kořeni projektu nahraď adresu svou adresou Pi:

```powershell
.\deploy_pi.ps1 -Target 192.168.1.50 -User alan
```

Případně s vlastním uživatelem, klíčem a SSH portem:

```powershell
.\deploy_pi.ps1 -Target protogen.local -User alan -Elevation Sudo -Port 22 -IdentityFile "$env:USERPROFILE\.ssh\id_ed25519"
```

Skript vytvoří archiv zdrojů a assetů, pošle jej pomocí `scp` a ověří SHA256
na Pi. Neodesílá místní `settings.toml`, uložené runtime volby ani build adresáře.
Na Pi běží sestavení v samostatné službě systemd s `-j1`, aby šetřilo RAM Zero 2 W. Dosavadní
aplikace během sestavení dál běží. Selhání přenosu, sestavení nebo testů
nepřepne běžící verzi.

Po sestavení se aktivuje nová verze. **Do 120 sekund od začátku aktivace ji
potvrď přes nové SSH spojení.** Vypíše se konkrétní příkaz, například:

```powershell
.\deploy_pi.ps1 -Target 192.168.1.50 -User alan -Action Confirm -Release 20261227-120000-01234567
```

Použij skutečné ID z výpisu. Zkontroluj také obraz, web a ovládání. Potvrzení
ověřuje běžící binárku dané verze, HTTP `/api/mirror` a připravený HUB75 backend;
fyzické zapojení, senzory a kvalitu obrazu musíš ověřit sám. `Confirm` se záměrně
nespouští automaticky. Vlastní připojení `-User`, `-Port`, `-Elevation`
a `-IdentityFile` použij i pro potvrzení; vypsaný příkaz je už obsahuje.

Pokud je zapnutá správa Wi-Fi aplikací, může SSH při aktivaci krátce vypadnout.
Výchozí instalace ponechává připojení NetworkManageru.
Pokud se na Pi nedostaneš nebo verzi nepotvrdíš včas, nezávislá služba systemd
vrátí předchozí aplikaci, assety, síťový pomocník, nastavení služby, TOML i
runtime volby `pfs`/`speak` ze zálohy. Změny těchto nastavení provedené během
nepotvrzeného provozu se při návratu zahodí. Hlídač není navázaný na SSH;
po restartu Pi obnoví předchozí verzi před spuštěním aplikace.

Lhůta zahrnuje zastavení a spuštění služby. Pokud potřebuješ delší připojení
k Wi-Fi nebo čas na kontrolu, nastav například `-RollbackSeconds 300`.
Automatický návrat je návrat aplikace; nevrací změny systémových balíčků ani
bootovací konfigurace. Přechod z Alpine udělej čistou instalací Raspberry Pi OS,
potom přenes nastavení; tento skript nepřevádí samotný operační systém.

## Stav a ruční návrat

```powershell
.\deploy_pi.ps1 -Target 192.168.1.50 -User alan -Action Status -Release 20261227-120000-01234567
.\deploy_pi.ps1 -Target 192.168.1.50 -User alan -Action Rollback -Release 20261227-120000-01234567
```

Stav `pending` čeká na potvrzení, `confirmed` je potvrzený a `rolled_back`
znamená návrat. `queued` čeká na hlídač; sestavení má stavy `starting`,
`building`, `ready` nebo `failed`. Stav kontroluj znovu po krátkém čekání,
pokud právě probíhá aktivace. Ruční návrat je možný i po potvrzení poslední
aktualizace, dokud nebyla nahrazena další aktualizací.

## Pouze sestavit, aktivovat později

```powershell
.\deploy_pi.ps1 -Target 192.168.1.50 -User alan -BuildOnly
.\deploy_pi.ps1 -Target 192.168.1.50 -User alan -Action Activate -Release ID_Z_VYPISU
.\deploy_pi.ps1 -Target 192.168.1.50 -User alan -Action Confirm -Release ID_Z_VYPISU
```

Při ztrátě SSH během sestavování pokračuje sestavení na pozadí. Pomocí `Status`
ověř výsledek; po stavu `ready` pokračuj příkazem `Activate`. Nahrávání stejného
ID se neopakuje; nová aktualizace automaticky dostane nové ID.

## Další volby a soubory na Pi

- `-InstallDependencies`: doplní balíčky přes `apt-get update` a `apt-get install`;
  není běžně potřeba po první instalaci. Neprovádí `apt upgrade` ani `full-upgrade`.
- `-SkipPanelCheck`: pro diagnostiku dovolí potvrzení bez připraveného HUB75;
  stále kontroluje běžící verzi a HTTP. Pro headless test nastav předem
  `PROTOFACE_ARGS="--headless"` v `/etc/default/protoface`.
- `-HttpPort 8080`: port pro kontrolu HTTP, pokud už aplikace běží na jiném portu.
  Nenastavuje port samotné aplikace.
- `-PackageOnly -ArchivePath .\update.tar.gz`: vytvoří archiv bez připojení k Pi.

V `/opt/protoface/releases/ID/` jsou zdroje, build a nainstalovaný `payload`.
`/opt/protoface/current` ukazuje na aktivní payload. Při první aktualizaci vznikne
také kopie původní instalace `baseline-*`. Nastavení zůstává v `/etc/protoface`
a `/var/lib/protoface`. Zálohy nastavení jsou v `/opt/protoface/backups/ID`;
starší verze a zálohy se automaticky nemažou.

Přenosy zůstávají v `/tmp/protoface-upload-ID` do systémového úklidu.
Log sestavení je `/opt/protoface/logs/ID.log`. Log aplikace a hlídače je v journald.
Například přímo na Pi:

```sh
tail -n 80 /opt/protoface/logs/ID.log
sudo systemctl status protoface-deploy-guard protoface
sudo journalctl -u protoface-deploy-guard -u protoface -n 80
```

Aktualizace běžně nevyžaduje restart OS. Po zavedení tohoto způsobu aktualizace
používej tento skript; `install.sh` spravovanou instalaci rozpozná a odmítne ji přepsat.

## Ověření bez zařízení

Transakční testy používají dočasný souborový systém a náhrady systémových služeb:

```sh
python3 src_linux/test/deploy_test.py
```

Ve Windows lze ověřit skutečné balení a příkazy s náhradami SSH/SCP:

```powershell
powershell -NoProfile -File src_linux/test/deploy_ps_test.ps1
```

Tyto testy nekontaktují Pi a nenahrazují ověření skutečných systemd služeb,
SSH připojení ani přechodu Wi-Fi/AP na zařízení.
