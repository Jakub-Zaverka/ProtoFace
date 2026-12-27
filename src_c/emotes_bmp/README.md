# Emotes v BMP

Zrcadleni fullscreen emotes kolem osy Y nastavuje `fullscreenFlipY()` v
`../include/panels.h`. `true` pouziva symetricke mapovani panelu jako oblicej
(fyzicky pravy panel zrcadleny, levy beze zmeny). Jen Sleep (`Asset::Night`)
ma `true`; Danger, Question, Slots, Name, Clock, UwU Full a BSOD maji `false`.
Zrcadli se cely vysledny obraz vcetne animovanych casti. Nahledy zobrazuji levy panel.

Posun kvuli fyzickemu zakryti displeje: kresba vsech pus je o 10 px k nosu
(X - 10), oci o 3 px stejnym smerem (X - 3). Rozmery BMP i poloha a velikost
sektoru zustavaji zachovane; pixely za okrajem sektoru jsou oriznute, bez
zmensovani a zalamovani. Shodne jsou posunute MPH prechody v obou stromech
`src` a `src_c`; animovane slzy sleduji posun oka. Fullscreen emotes zustavaji
beze zmeny.

Vsech 21 emotes z menu ma vlastni 64x32 BMP nahled. Jde o jeden staticky snimek fyzickeho LEVEHO panelu; Clock ukazuje 12:34, Sleep vsechny hvezdy a Slots priklad symbolu. Speak a Scream ukazuji klidovy stav READY pred stisknutim Select.

Firmware pouziva editovatelne BMP podklady v `../data/faces/`. Slozene emotes pouzivaji puvodni oci, nos a pusu; nove podklady jsou `angry.bmp`, `annoyed.bmp`, `danger.bmp`, `question_full.bmp`, `name.bmp`, `night.bmp`, `slots.bmp` a jejich animacni dily. `clock.bmp` je prazdne pozadi; cislice jsou `clock_0.bmp` az `clock_10.bmp` (10 = dvojtecka). `night.bmp` je mesic; `star_*.bmp` jsou hvezdy. Slzy pouzivaji `tear.bmp`, Slots pouziva `slots*.bmp`, `slot_symbol_*.bmp` a `slot_lamp.bmp`.

Nahledy nejsou vstup pro firmware. Upravujte podklady v `data/faces`, aby uprava platila i v pohybu. `manifest.json` ukazuje slozeni emotes. Zmena sdileneho nosu/pusy se projevi ve vsech emotes, ktere jej pouzivaji.

Regenerace novych podkladu a nahledu z puvodnich tvaru: `python src_c/scripts/generate_emote_bmps.py` (prepise generovane BMP). Pouze obnoveni nahledu z upravenych BMP: `python src_c/scripts/generate_emote_bmps.py --previews-only`.

Pro nasazeni je nutne nahrat firmware i LittleFS (`pio run -d src_c -t upload`, `pio run -d src_c -t uploadfs`).

BSOD: `../data/faces/bsod.bmp`; automaticky po trech boopech s mezerou nejvyse 2 s mezi sousednimi boopy, na 5 s, nebo rucne z menu.
