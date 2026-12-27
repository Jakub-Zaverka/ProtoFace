# ProtoFace Mirror pro Windows

Samostatná C# / WPF aplikace pro Windows x64 (Windows 10 verze 2004 nebo novější, případně Windows 11). Zachytává monitor, jeho výřez nebo konkrétní okno aplikace a posílá obraz na dva LED panely MatrixPortalu S3. Bez cloudu a bez zvuku.

## Spuštění

1. Nahrajte novou verzi C++ firmwaru z `src_c` do MatrixPortalu. Stávající LittleFS obraz se nemění.
2. PC a MatrixPortal připojte ke stejné Wi-Fi, případně PC připojte k AP zařízení (SSID podle konfigurace, např. `Alan-Protogen`).
3. Rozbalte celý Windows balíček a spusťte `ProtoFace.Mirror.exe`. Samostatný balíček obsahuje .NET runtime; nevyžaduje jeho instalaci.
4. Z OLED Debug opište IPv4 adresu, klikněte **Připojit**.
5. Nejprve zapněte **Testovací obraz L/R** a spusťte přenos. Je-li třeba, po zastavení upravte prohození panelů a převrácení X/Y. Diagnostika vždy používá celé panorama L/R a respektuje nastavení orientace.
6. Vypněte testovací obraz. V **Zdroj obrazu** zvolte **Monitor / výřez monitoru**, nebo **Konkrétní okno aplikace**. Pro monitor lze vybrat výřez tažením myši (Esc výběr ruší). U okna vyberte položku ze seznamu, případně použijte **Obnovit seznam**. Spusťte přenos.

Režim **Stejný obraz** zmenší zdroj na 64 × 32 a zobrazí jej na obou panelech; **Společná plocha** jej rozdělí do panoramatu 128 × 32. Výchozí poměr stran zachová zdroj s černými okraji; vyplnění okraje ořízne. Nastavení se ukládá do `%LOCALAPPDATA%\ProtoFace\mirror.json`. Přenos se nikdy nespouští automaticky. Náhledy se aktualizují při přenosu a představují přenášený obraz před aplikací jasu a prostorového ditheringu ve firmwaru.

Nová aplikace s novým firmwarem automaticky vyjedná **RGB888 / 24 bitů**, tedy 256 hodnot každého kanálu v přenosu bez mezikroku RGB565. Stav po připojení zobrazí zvolený formát a fyzickou hloubku panelu. Obraz má 12288 bajtů a při 20 FPS jde o přibližně 246 kB/s před síťovou režií. Se starším firmwarem aplikace používá dosavadní RGB565; stará aplikace funguje s novým firmwarem také, ale její přenos zůstává RGB565.

Kvůli blikání osmibitového skenování nyní emotes i PC obraz používají původní **2bitové časování**. Pouze PC obraz má statický prostorový dithering 4 × 4: jemnější odstíny tvoří pixelový vzor bez časového střídání. RGB888 přenos zůstává zachovaný; nejde o 256 fyzických úrovní každé LED. Skutečná obnova panelu je dostupná na `http://IP/api/mirror` jako `panel_refresh_hz` a je nezávislá na FPS přenosu. Výběr okna nevyžaduje další aktualizaci firmwaru.

## Sdílení konkrétního okna

Seznam obsahuje viditelná pojmenovaná okna jiných aplikací, seřazená podle procesu a názvu. Při novém spuštění aplikace vyberte okno znovu; jeho systémový identifikátor se neukládá. Obnovení seznamu zachová výběr pouze tehdy, pokud stále existuje totéž okno téhož procesu.

Snímání používá [Windows Graphics Capture](https://learn.microsoft.com/en-us/windows/apps/develop/media-authoring-processing/screen-capture). Obraz zahrnuje okno včetně jeho rámu, nepřekrývají jej ostatní aplikace a přemístění nebo změna velikosti okna nevyžadují nový výběr. Režimy panelů, poměr stran, převrácení a náhled fungují stejně jako u monitoru. Výřez monitoru se na okno neaplikuje. Ukazatel myši se u okna nesnímá.

Při minimalizaci nebo zavření okna se přenos zastaví s vysvětlením a MatrixPortal obnoví animace. Okno obnovte nebo vyberte jiné a spusťte přenos znovu. Při nezměněném obsahu se opakuje poslední snímek. Snímání nepřepíná na okolní plochu ani na jiné okno. Windows může sdílené okno zvýraznit rámečkem.

Při Stop či jedné sekundě bez kompletního obrazu se vrátí běžné animace. Jas a Display OFF se ovládají stávajícím menu. Při změně sítě nebo ztrátě relace přenos spusťte znovu; po změně adresy nejprve zvolte Připojit. Podporován je jeden klient současně. Obnovení stavu probíhá s odstupem 500 ms, HTTP požadavky mají timeout 3 s. Kontrola stavu probíhá na pozadí a neblokuje UDP obraz; dočasný timeout kontrolního požadavku přenos nezastaví.

## Omezení

- Monitor a jeho výřez se zachytávají přes GDI; konkrétní okno přes Windows Graphics Capture / Direct3D 11. Chráněný obsah, zamčená plocha nebo některé aplikace mohou snímání odmítnout nebo vracet černý obraz. Minimalizovaná okna se nesnímají.
- Při snímání celého monitoru může být vidět i samotná aplikace. Minimalizujte ji nebo vyberte výřez bez ní.
- Cíl je 20 FPS, volitelně 10/30. Skutečné FPS závisí na velikosti výřezu, PC a Wi-Fi. Staré snímky se neřadí do fronty. Zmenšení integruje plochu zdrojových pixelů; velký 4K monitor může být náročnější než malý výřez.
- Po změně rozlišení/zapojení monitorů aplikaci zastavte a znovu otevřete. Výřez se ukládá relativně vůči vybranému monitoru.
- Síť musí umožnit HTTP/TCP 80 a UDP 4242 mezi PC a zařízením. Veřejná Wi-Fi s izolací klientů nebude fungovat.

## Struktura a sestavení

- `ProtoFace.Mirror`: WPF UI, GDI pro monitor, Windows Graphics Capture / Vortice.Direct3D11 pro okna, výběr výřezu a lokální nastavení.
- `ProtoFace.Mirror.Core`: zmenšení a mapování, protokol, HTTP/UDP klient; bez závislosti na WPF.
- `ProtoFace.Mirror.Tests`: konzolové testy bez externích testovacích balíčků, včetně skutečného HTTP/UDP loopbacku.
- `ProtoFace.Mirror.WindowsTests`: grafický integrační test snímání vlastního barevného okna, překrytí, změny velikosti, minimalizace a zavření; vyžaduje odemčenou interaktivní Windows plochu.
- `../protocol`: specifikace a společný testovací vektor.

Z tohoto adresáře, s .NET 8 SDK na Windows:

```powershell
dotnet build ProtoFace.Mirror/ProtoFace.Mirror.csproj -c Release
dotnet run --project ProtoFace.Mirror.Tests -c Release
dotnet run --project ProtoFace.Mirror.WindowsTests -c Release
.\publish.ps1
# Pokud je puvodni aplikace spustena, publikujte do jine slozky:
.\publish.ps1 -PackageName ProtoFace.Mirror-win-x64-rgb888
.\publish.ps1 -PackageName ProtoFace.Mirror-win-x64-windows
```

Publish vytvoří `artifacts/ProtoFace.Mirror-win-x64/` a ZIP vedle něj (nebo jméno podle `PackageName`). První publish může stáhnout runtime a závislosti z NuGetu. Framework-dependent lokální build lze spustit přímo z `ProtoFace.Mirror/bin/Release/net8.0-windows10.0.19041.0/` při nainstalovaném .NET 8 Desktop Runtime.

Firmware a regresní kontroly z kořene repozitáře:

```powershell
python src_c/scripts/test_host.py
pio run -d src_c
```

Firmware se nenahrává automaticky. Použijte běžný postup projektu (`.\deploy_portal_c.ps1 -FirmwareOnly` z kořene repozitáře) nebo PlatformIO upload s odpovídajícím portem. Test na hardwaru má ověřit L/R a barevné rohy, oba režimy, jas, Display OFF/ON, návrat po Stop/výpadku, ovládání přes OLED/web a alespoň 10 minut přenosu při 20 FPS. Zaznamenejte skutečné FPS, odmítnuté pakety a vizuální stabilitu.
