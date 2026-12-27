# ProtoFace Mirror v1 / v2

Windows klient komunikuje se současným firmwarem `src_c` přes HTTP na portu 80 a UDP na portu 4242. Přenos běží v místní síti bez cloudu, šifrování a zvuku. Používejte důvěryhodnou Wi-Fi; session ID rozlišuje klienty, nenahrazuje zabezpečení sítě.

## HTTP

Firmware hlásí výstupní barevnou hloubku jako `panel_bits` v `GET /api/mirror` (nyní výchozí 2 bity na kanál se statickým prostorovým ditheringem u PC obrazu). Pole `rgb888:true` oznamuje podporu přenosu v2. Základní `version:1` a `format:"rgb565le"` zůstávají kvůli kompatibilitě se starší aplikací.

`panel_bits` platí pro snímky z PC (výchozí 2). `emote_panel_bits` udává původní hloubku emotes (2) a `active_panel_bits` poslední skutečnou hloubku vykreslování (0 při vypnutém displeji; stav z animační úlohy může mít zpoždění jednoho cyklu logiky). Start/Stop ve výchozím nastavení nemění časování skenování ani nealokuje DMA. Po Stop končí dithering a obnoví se původní emotes.

`panel_refresh_hz` je měřená obnovovací frekvence panelů z ISR čítače za poslední alespoň sekundové okno (po inicializaci/změně hloubky nejprve 0). Je nezávislá na FPS přenosu. `mirror_dithering:"spatial-4x4"` označuje statický Bayerův vzor bez časového střídání. RGB888 přenos zůstává osmibitový, ale fyzický jas LED je kvantovaný; jemnější odstíny vznikají prostorově.

- `GET /api/mirror`: `version:1`, `width:128`, `height:32`, `format:"rgb565le"`, `port:4242`, `timeout_ms:1000`, `available`, `active`, `streaming`, `session`, `received`, `rejected`, `age_ms`. `received` počítá kompletní validní snímky; `rejected` neplatné a staré pakety, nikoliv chybějící pakety. Hodnoty čítačů platí od posledního startu. `age_ms` je stáří posledního kompletního snímku nebo startu relace.
- `POST /api/mirror/start`: bez těla nebo formulář `version=1` pro RGB565, formulář `version=2` pro RGB888. Vrací `session` (nenulové uint32), zvolenou `version`, `port:4242`. 400 pro neznámou verzi, 409 pro obsazenou relaci, 503 pro nedostupný přijímač. Zdrojová IPv4 HTTP klienta se stává povoleným zdrojem UDP. Nový klient před startem ověří příznak `rgb888`.
- `POST /api/mirror/stop`: formulář `application/x-www-form-urlencoded`, `session=<uint32>`. 200 při ukončení/již ukončené stejné relaci, 409 pokud session ID neodpovídá, 400 při chybném vstupu.

Relace vyprší 1000 ms od startu nebo posledního kompletního ověřeného snímku. Částečné snímky ani opakované staré pakety timeout neprodlužují. Stop, timeout nebo změna sítě zruší relaci a zahodí čekající obraz. Nové zrcadlení vyžaduje nový start; firmware se mezitím vrátí k aktuální běžné animaci. Zrcadlení nenastavuje Wi-Fi, jas ani persistentní konfiguraci.

## UDP

Každý datagram má **1048 bajtů**: 24 bajtů hlavičky a přesně 1024 bajtů dat. Vícebajtová čísla jsou little-endian; hlavička se serializuje explicitně, nepřenáší se nativní C struktura.

| Offset | Délka | Význam |
| --- | --- | --- |
| 0 | 4 | ASCII `PFM1` pro RGB565 / `PFM2` pro RGB888 |
| 4 | 1 | Verze `1` / `2` |
| 5 | 1 | Délka hlavičky `24` |
| 6 | 1 | Index části `0..7` / `0..11` |
| 7 | 1 | Počet částí `8` / `12` |
| 8 | 4 | Session ID z HTTP startu |
| 12 | 4 | Pořadí snímku uint32, inkrement po každém snímku |
| 16 | 4 | CRC32 celého obrazu |
| 20 | 4 | Délka celého obrazu `8192` / `12288` |
| 24 | 1024 | Data od offsetu `index * 1024` |

CRC32 je IEEE: reflected polynomial `0xEDB88320`, počáteční `0xFFFFFFFF`, konečný XOR `0xFFFFFFFF`. Kontrolní řetězec `123456789` má CRC `CBF43926`.

Obraz je top-down, řádky zleva doprava. V1 je RGB565 little-endian: červená v bitech 11..15, zelená 5..10, modrá 0..4. V2 obsahuje trojice bajtů **R, G, B**, každý v rozsahu 0..255; bez RGB565 konverze. **Fyzický pravý panel je ve sloupcích 0..63, levý ve sloupcích 64..127**, podle současného `panels.h`. Zdrojové panorama má běžné pořadí levý–pravý; klient přemapuje poloviny před odesláním. Firmware neaplikuje emote flip, překryvy ani úpravu palety; pouze nastavený jas.

Přijímač drží jediný rozpracovaný snímek a frontu délky jedna pro hotový obraz. Novější pořadí opustí rozpracovaný starší snímek; části mohou přijít v libovolném pořadí. Kompletní snímek s chybným CRC je zahozen. Starší a již dokončené snímky se znovu nezobrazují. Pořadí se porovnává modulo 2^32, vzdálenost musí být menší než 2^31. Nejsou retransmise ani dohánění fronty.

## Společný testovací vektor

`mirror-v1-vector.txt`: první řádek je CRC v hex, druhý hex celého prvního datagramu. Celý zdrojový obraz má bajt `i = (i * 37 + 11) mod 256`, session `0x12345678`, sequence `0x10203040`. C++ i C# testy čtou tentýž soubor.

`mirror-v2-vector.txt` používá stejný vzor a identifikátory, ale celý obraz má 12288 bajtů, značku `PFM2`, verzi 2 a 12 částí. Obě implementace testují stejná data. Části odlišných verzí se nesmí míchat v jednom snímku.
