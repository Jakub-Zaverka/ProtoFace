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
