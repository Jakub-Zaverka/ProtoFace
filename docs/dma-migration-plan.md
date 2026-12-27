# Přechod na ESP32-HUB75-MatrixPanel-DMA

## Cíl a výchozí rozhodnutí

Nahradit výstupní ovladač displejů tak, aby PC obraz mohl používat vyšší barevnou hloubku bez vodorovného blikání.

- Prioritou je stabilita a cílová obnova alespoň 200 Hz; skutečných 8 bitů na každé LED není podmínkou.
- Jeden nový DMA ovladač bude obsluhovat přenos i emote. U emote zachovat původní kvantizaci barev a ověřit jejich vzhled; původní fyzické časování Protomatteru se zachová pouze v záložním sestavení.
- Windows aplikace, výběr okna, UDP protokol, RGB888 data a LittleFS obrázky zůstávají kompatibilní.

## 1. Oddělené sestavení a diagnostika

- V `src_c/platformio.ini` zachovat současné prostředí `matrixportal_s3` s Protomatterem a přidat `matrixportal_s3_dma` a samostatný testovací firmware.
- Novou knihovnu připnout na konkrétní ověřený tag nebo commit. Nejprve ověřit sestavení se současnou verzí platformy; nemigrovat současně Arduino framework.
- Pro každý backend kompilovat pouze příslušný zobrazovací adaptér. Nikdy neinicializovat oba ovladače současně.
- Doplnit volnou interní RAM, PSRAM, DMA paměť a největší volný DMA blok. Změřit stav před inicializací, po ní a při přenosu.
- Hodnotu přibližně 2 MiB z dnešního Debugu nepovažovat za důkaz dostupnosti DMA paměti. Počítat přibližně s 64 KiB obrazových bufferů pro osmibitový dvojitý framebuffer a další pamětí na deskriptory.

## 2. Nový zobrazovací adaptér

- Vyměnit implementaci `PanelDisplay` za `MatrixPanel_I2S_DMA`; odstranit z nové varianty přímou obsluhu timeru, bitových rovin a struktur Protomatteru.
- Zachovat vlastnictví displeje výhradně v animační úloze na jádře 1.
- Nastavit dva panely 64 × 32 v řetězci, současné GPIO a dvojité buffery. Zachovat stávající mapování fyzických panelů a orientaci obrazu.
- Inicializovat DMA jednou. Start/Stop přenosu, změna jasu a Display OFF/ON nesmějí vytvářet další instance ovladače; vypnutí zobrazí černý obraz.
- RGB888 zapisovat přímo do zadního bufferu a hotový snímek zveřejnit jedním přepnutím.
- Jas nadále aplikovat jednou v existujícím rendereru; vypnout dodatečnou CIE korekci nové knihovny a ponechat její globální jas na plné hodnotě. Zachovat současné výjimky efektů.
- U emote po dosavadním výpočtu jasu zachovat původní 2bitové barevné úrovně. U PC obrazu používat RGB888; prostorový dithering ponechat pro schválené profily pod 8 bity.

## 3. Výběr stabilního profilu na hardwaru

Nejprve použít testovací firmware bez senzorů a sítě, potom stejný profil ověřit v plném firmwaru.

- Testovat 2, 4, 6 a 8 bitů, s požadavkem knihovny na minimální obnovu 200 Hz.
- Začít hodinami 16 MHz, výchozí fází a automatickým latch blankingem.
- Při řádkových artefaktech ověřit opačnou fázi; pokud nepomůže, opakovat při 10 MHz. Hodiny 20 MHz zkoušet pouze při nedostatečné obnově bez řádkových artefaktů.
- Vybrat nejvyšší hloubku, která projde všemi kontrolami. Při shodě preferovat nižší takt.
- Kontrolovat barevné rohy, čisté RGB, bílou, šedý přechod a tmavé odstíny při všech úrovních jasu.
- Zaznamenat úpravy časování nejnižších bitů provedené knihovnou. Konfigurovaných 8 bitů neprezentovat automaticky jako 256 odlišitelných úrovní LED.

## 4. Integrace a přijetí

- V `graphics.cpp` připojit nový adaptér bez změn logiky animací a příjmu snímků.
- Zachovat kompatibilní HTTP API. Doplnit identifikaci backendu, konfigurovanou hloubku a **vypočtenou** obnovu; nezaměňovat ji za měřenou obnovu původního ISR čítače.
- Spustit host testy, sestavení obou backendů a testy barev, orientace, jasu a přepínání bufferů.
- Na panelech ověřit všechny emote, sníh, přechody, Display OFF/ON a opakovaný Start/Stop.
- Provést alespoň desetiminutový RGB888 přenos při 20 FPS se současně aktivní Wi-Fi, senzory a ovládáním.
- Přijmout profil pouze bez viditelného blikání, řádkových artefaktů, restartů a postupného úbytku paměti, s vypočtenou obnovou alespoň 200 Hz. Bez externího měření uvádět obnovu výslovně jako odhad.
- Do dokončení fyzického ověření ponechat Protomatter jako výchozí sestavení. Poté aktualizovat nasazovací skript a dokumentaci; návrat umožnit nahráním původního prostředí bez změny PC aplikace či filesystemu.

## Implementace a použití (2026-12-14)

Softwarová integrace přidává prostředí `matrixportal_s3_dma` a `matrixportal_s3_dma_test`. Výchozí zůstává `matrixportal_s3` s Protomatterem; fyzické přijetí DMA zatím neproběhlo.

### Ovladač, barvy a životní cyklus

- `PanelDisplay` je společné rozhraní bez typů Protomatteru. Filtry zdrojů a oddělené závislosti vybírají právě jeden adaptér. DMA používá přímo `MatrixPanel_I2S_DMA::drawPixelRGB888()`, pro černou `fillScreenRGB888()`, pro zveřejnění `flipDMABuffer()`. Žádný vlastní kodér bitových rovin v DMA cestě není.
- Knihovna je připnutá na Git commit `f17fb7fe9d487e9643f919eb5aeedea8d9d1f8d7` (tag 3.0.14). Kandidát 3.0.13 má chybnou masku v `NO_CIE1931`; ani balíček 3.0.14 z PlatformIO registry neobsahuje shodnou opravu zaokrouhlení a saturace jako tento Git commit. Záměrně se proto používá přesná Git revize, nikoliv registry balíček.
- DMA hloubka je pevná po celou dobu běhu, emote i PC obraz používají stejný ovladač. Emote po dosavadním výpočtu jasu zachovávají dvoubitové hodnoty RGB565; hodnoty se rozloží do rozsahu cílové hloubky a vstup se bitově zarovná pro lineární převod knihovny. Při 8 bitech jde o `0, 85, 170, 255`. Dithering se na emote nepoužívá.
- RGB888 přenos nepřechází přes RGB565. Jas se aplikuje jednou, pod 8 bity následuje statický Bayer 4×4. `NO_CIE1931` vypíná další korekci a globální jas knihovny zůstává 255.
- `PanelOutput` inicializuje hardware nejvýše jednou. OFF odešle černou, ON vynutí úplné překreslení. Ovladač i asset cache zůstávají alokované. Selhání inicializace se neopakuje při dalších ON; další pokus vyžaduje restart.
- ESP32-S3 implementace `flipDMABuffer()` vrací řízení před dokončením přepnutí DMA řetězce. Adaptér před dalším zápisem konzervativně čeká dvě vypočtené periody skenu plus 1 ms; kompletní snímek pak zapíše a jednou přepne buffer. Fyzickou absenci trhání musí potvrdit panelový test.

### Sestavení a nasazení

Profil se nastavuje v sekci `[dma]` souboru `src_c/platformio.ini`: `bits` = 2/4/6/8, `clock_mhz` = 10/16/20, `clock_phase` = 0/1. Výchozí experimentální profil je 8 bitů / 16 MHz / fáze 1, dvojité buffery a interní DMA RAM. Změna profilu vyžaduje nové sestavení a restart.

Latch blanking používá výchozí hodnotu knihovny (2 takty); nejde o automatickou kalibraci. Pro S3 se přes `S3_LCD_DIV_NUM` nastavuje přesný celočíselný dělič 160MHz zdroje, protože samotné pojmenované hodnoty knihovny nejsou přesné: `HZ_10M` je alias 8 MHz a výchozí větev pro 20 MHz nastavuje dělič 7. Číselný takt předaný výpočtu obnovy i skutečný dělič jsou v našich profilech sladěné; diagnostika je stále odhad, nikoliv externí měření.

```powershell
# Sestavení bez nahrání
pio run -d src_c -e matrixportal_s3
pio run -d src_c -e matrixportal_s3_dma
pio run -d src_c -e matrixportal_s3_dma_test

# Nahrání DMA pouze do firmware oddílu, beze změny LittleFS
.\deploy_portal_c.ps1 -Environment matrixportal_s3_dma -FirmwareOnly

# Samostatný panelový test; skript pro něj filesystem automaticky vynechá
.\deploy_portal_c.ps1 -Environment matrixportal_s3_dma_test -Monitor

# Návrat k Protomatteru bez přepisu filesystemu
.\deploy_portal_c.ps1 -Environment matrixportal_s3 -FirmwareOnly
```

Testovací firmware nespouští Wi-Fi, senzory ani LittleFS. Na jádře 1 střídá devět vzorů: označené strany a barevné rohy, R/G/B/bílou, všech 256 šedých vstupních kódů, tmavé odstíny, střídání celých červených/modrých snímků a čtyři šedé úrovně. Každý vzor projde všemi pěti úrovněmi jasu, jedna kombinace trvá 3 s. Sériové příkazy: `n` další vzor, `b` další jas, `o` OFF/ON, `a` automatické střídání/pauza. Konzole po sekundě vypisuje paměť a vypočtenou obnovu; knihovna při startu vypíše `lsbMsbTransitionBit`.

### Diagnostika a ověřovací příkazy

`GET /api/mirror` zachovává transportní pole a doplňuje `panel_backend`, `panel_configured_bits`, `panel_refresh_source` (`calculated` nebo `measured-isr`), `panel_clock_hz`, `panel_clock_phase`, `panel_latch_blanking`, `panel_ready`, `panel_error` a `display_enabled`. `active_panel_bits` udává fyzickou skenovací hloubku, `emote_panel_bits` původní kvantizaci emote. `mirror_dithering` je při 8 bitech `none`. `panel_refresh_hz` znamená u DMA výpočet knihovny, u Protomatteru měření čítače ISR; při OFF může obnova dále běžet nad černým snímkem.

`panel_memory.before`, `.after` a `.current` obsahují hodnoty v bajtech: `internal_free`, `psram_free`, `dma_free`, `dma_largest`. DMA hodnoty používají interní DMA schopnou paměť; celkový volný heap se za ni nevydává. Za běhu se snapshot aktualizuje přibližně po sekundě, rovněž během přenosu. Webový Debug doplňuje backend, obnovu se zdrojem a volnou/největší DMA paměť.

```powershell
python src_c/scripts/test_host.py
# Po stažení závislosti sestavením testovacího firmware:
python src_c/scripts/test_dma_library.py
# Všechny čtyři hloubky, pro každou testovací i plný firmware:
python src_c/scripts/build_dma_profiles.py
```

`test_host.py` ověřuje i dvoubitovou kvantizaci všech RGB565 hodnot pro čtyři DMA profily, zachování RGB888, jas, dithering, kompletní snímek před publikací a životní cyklus včetně chybné inicializace. `test_dma_library.py` přebírá skutečnou pixelovou metodu a převod `NO_CIE1931` z připnuté knihovny a spouští je nad host pamětí: kontroluje 256 vstupních úrovní, bílou, původní úrovně emote, obě poloviny řádků a zachování řídicích bitů. Nenahrazuje měření fyzického DMA výstupu.

Sestavovací matice ukládá logy do `src_c/.pio/dma-profile-{bits}.log`; experimentální hloubky mají oddělené build adresáře a poslední osmibitová varianta používá běžnou konfiguraci. Na Windows spouštět PlatformIO sestavení tohoto projektu postupně, protože změna projektové konfigurace může vyčistit build soubory jiných prostředí.

Fyzicky stále zbývá celý kontrolní seznam z části 4 včetně nejméně desetiminutového 20FPS přenosu se senzory a Wi-Fi. Teprve po něm lze vybrat přijatý profil a změnit výchozí backend.

### Výsledky softwarového ověření

- `test_host.py`: prošlo 15 skupin logiky, transportní testy RGB565/RGB888, panelové testy a kontrola 51 MPH souborů i shody assetů.
- `test_dma_library.py`: prošla skutečná pixelová metoda připnuté Git revize pro 2/4/6/8 bitů.
- Sestavení plného DMA firmware a samostatného testu prošlo pro všechny čtyři hloubky při výchozích 16 MHz a fázi 1. Statická RAM sestavení není důkazem dostupnosti paměti pro následné DMA alokace; rozhodují runtime snapshoty.
- Záložní sestavení `matrixportal_s3` s Protomatterem rovněž prošlo; nasazovací PowerShell skript prošel syntaktickou kontrolou.
- Starší `test_bmp_render.py` hlásí `sad_eye at 0 ms differs in 28 pixels`. Extrahovaná `Graphics::dynamic()` je oproti HEAD beze změny, stejně jako BMP assety a podklady testu; tato migrace jejich existující rozdíl neopravuje.
- Nebyl nahrán firmware ani filesystem a nebylo provedeno fyzické měření panelů.
