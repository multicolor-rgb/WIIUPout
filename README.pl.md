# WIIUpout — Nintendo Wii U (Aroma)

[English](README.md) | **Polski**

[![Wydanie](https://img.shields.io/github/v/release/multicolor-rgb/WIIUPout?style=flat-square)](https://github.com/multicolor-rgb/WIIUPout/releases/latest)
[![Platforma](https://img.shields.io/badge/platforma-Nintendo%20Wii%20U%20(Aroma)-ff8a1f?style=flat-square)](#instalacja)
[![Format](https://img.shields.io/badge/paczka-WUHB-3fd6ff?style=flat-square)](#instalacja)
[![Strona](https://img.shields.io/badge/strona-GitHub%20Pages-3fd6ff?style=flat-square)](https://multicolor-rgb.github.io/WIIUPout/pl/)

Natywny port [`phoboslab/wipeout-rewrite`](https://github.com/phoboslab/wipeout-rewrite)
na Nintendo Wii U w formie paczki `WIIUpout.wuhb` (Aroma). **Autor portu:
gramodrana.** Bazujemy na wipeout-rewrite autorstwa **Dominica Szablewskiego
(phoboslab)**, commit upstream
[`b425ecb`](https://github.com/phoboslab/wipeout-rewrite/commit/b425ecb3b3250e4fdcb4462b72c3fb9679a1eb59).

| Ekran tytułowy | Wyścig (polski interfejs) | Wyścig z widocznym statkiem |
|---|---|---|
| ![Ekran tytułowy](docs/assets/screenshots/01_title.webp) | ![Wyścig z polskim HUD-em](docs/assets/screenshots/07_race_pl.webp) | ![Wyścig z zewnętrznej kamery ze statkiem AG Systems](docs/assets/screenshots/11_race_ship.webp) |

Więcej zrzutów, w tym statek w menu i nowe strony opcji: [strona projektu](https://multicolor-rgb.github.io/WIIUPout/pl/#screenshots) · [wersja angielska](README.md).

## Instalacja

Potrzebujesz Wii U z [Aroma](https://aroma.foryour.cafe/) i karty SD. Gotowa
paczka zawiera już dane gry — nie trzeba kopiować dodatkowych plików.

1. Pobierz `WIIUpout.wuhb` (148 MB) z
   [najnowszego wydania](https://github.com/multicolor-rgb/WIIUPout/releases/latest)
   i sprawdź zgodność z `SHA256SUMS.txt`.
2. Skopiuj plik na kartę SD (FAT32):

   ```
   /wiiu/apps/WIIUpout/WIIUpout.wuhb
   ```

3. Uruchom **WIIUpout** z Wii U Menu / Homebrew Launcher w Aroma. Aby wrócić do
   Aroma, wybierz **WYJDŹ** w menu głównym.

Zapisy i ustawienia znajdują się w `sd:/wiiu/apps/WIIUpout/saves/`. Przy
pierwszym uruchomieniu pliki z dawnego `sd:/wiiu/apps/wipeout/saves/` są
kopiowane automatycznie, jeśli brakuje ich w nowym miejscu; stare zapisy nie
znikają. `wiiu_settings.dat` (opcje portu) leży obok `save.dat` (rekordy).

## Co jest w paczce

- `WIIUpout.wuhb` — gotowa aplikacja z osadzonymi danymi gry (`content/wipeout/`),
  ikoną, ekranami startowymi TV/DRC i metadanymi.
- `Makefile` — budowanie przez `devkitPPC` + `wut` + port SDL2 dla Wii U;
  finalny krok używa `wuhbtool`.
- `wipeout-rewrite/` — źródła gry; backend Wii U to
  `wipeout-rewrite/src/platform_wiiu.c` i `platform_wiiu.h`.
- `content/wipeout/` — dane gry oraz ekran tytułowy WIIUpout
  (`content/wipeout/wiiupout/wiptitle.rgba`). Katalog nie jest w gicie, patrz
  [Budowanie](#budowanie).
- `assets/` — ikona i splashscreeny TV/DRC.
- `deploy.sh` — wysyłka po FTP przez `curl -T`.
- `img/` — źródłowe grafiki ikony (`ikona.jpeg`) i ekranów startowych (`boot.jpeg`).
- `tools/make_assets.py` — buduje ikonę, splashscreeny i ekran tytułowy z `img/`.
- `docs/` — dwujęzyczna strona GitHub Pages (EN w `/`, PL w `/pl/`).

## Funkcje Wii U

### Ekrany TV i GamePad

W pauzie (`DISPLAY`) oraz w głównym menu (`OPTIONS > DISPLAY`) można wybrać:

| SCREEN MODE | TV | GamePad |
|---|---|---|
| `MIRROR` | pełny obraz | pełny obraz |
| `CLEAN TV` | czysta scena | pełny HUD |
| `CLEAN PAD` | pełny HUD | czysta scena |
| `GAMEPAD ONLY` | wyłączony | pełny obraz |
| `TV ONLY` | pełny obraz | wyłączony |

- `CLEAN` oznacza scenę 3D bez HUD, licznika FPS i napisu „DEMO MODE”.
- Podczas pauzy i ekranów wyników menu jest pokazywane na obu aktywnych
  ekranach, ale HUD znika, więc `CLEAN TV` pozostaje czysty również w pauzie.
- `GAMEPAD ONLY` wyłącza wyjście TV, a `TV ONLY` wyłącza ekran GamePada.
- W trybie `CLEAN` scena jest kopiowana do drugiego bufora zaraz po
  narysowaniu 3D, przed HUD-em; 3D nie jest renderowane drugi raz.
- Wyjścia są prezentowane przez dwa cele SDL Wii U (`SDL_WINDOW_WIIU_TV_ONLY`,
  `SDL_WINDOW_WIIU_GAMEPAD_ONLY`, `SDL_WINDOW_WIIU_PREVENT_SWAP`) z dokładnie
  jednym `GX2SwapScanBuffers()` na klatkę.

### Rozdzielczość i detale

W `DISPLAY` (pauza i menu główne):

- `RENDER RESOLUTION`: `320X180`, `400X225` (domyślnie), `480X270`,
  `640X360`, `800X450` (eksperymentalna).
- `DETAILS`: `LOW`, `MEDIUM`, `HIGH` (domyślnie).

Rozdzielczość dotyczy renderowania wewnątrz gry; obraz jest potem skalowany
do natywnego trybu TV Wii U. Zmiana działa od następnej klatki, bez restartu.
HUD i menu są liczone w logicznym układzie 400×225 i proporcjonalnie
skalowane, więc nie kurczą się przy wyższych rozdzielczościach.

`AUTO RESOLUTION` (`AUTO ROZDZIELCZOŚĆ`, domyślnie `OFF`) traktuje wybraną
rozdzielczość jako maksymalną i dynamicznie obniża ją o jeden krok, gdy średni
czas klatki przekracza ok. 26 ms, a podnosi z powrotem, gdy jest stabilnie
poniżej ok. 17,5 ms. Dzięki stałemu rozmiarowi tekstur zmiana działa w locie,
bez restartu i bez przerw w dźwięku.

`DETAILS` zmienia tylko warstwę graficzną (fizyka, kolizje, AI i broń bez
zmian):

- `HIGH` — obecny obraz, pełny zasięg i wszystkie efekty.
- `MEDIUM` — mniejszy zasięg rysowania, połowa cząsteczek.
- `LOW` — mniejszy zasięg, brak cząsteczek i cieni statków.

640×360 to 2,56× więcej pikseli niż 400×225, a 800×450 — 4× więcej, więc
wyższe ustawienia są świadomym kompromisem jakości i FPS na Espresso.

### Tryb wydajności

`PERFORMANCE MODE` (`TRYB WYDAJNOŚCI`: `OFF` / `ON`, pierwsza pozycja na
stronie `DISPLAY`) to preset tylko dla TV. Po włączeniu pełna klatka trafia
wyłącznie na TV, ekran GamePada jest wyłączony, a cały narzut drugiego ekranu
na klatkę znika: migawka czystej sceny nie jest kopiowana, a obraz nie jest
dublowany. GamePad nadal działa jako kontroler (drążki, przyciski, żyroskop i
wibracje). Tryb nie obniża rozdzielczości ani szczegółów; zapisany
`SCREEN MODE` zostaje bez zmian i wraca po wyłączeniu presetu.

Także poza trybem wydajności migawka czystej sceny jest robiona tylko w
`CLEAN TV` / `CLEAN PAD` i jest pomijana, gdy aktywne jest menu pauzy/wyników,
a lustrzane drugie wyjście FULL jest zasilane bezpośrednio z zablokowanego
bufora głównego, bez kopiowania całej klatki.

### Zmiana ustawień i tekstur bez przycięć w menu

- Przełączniki opcji tylko aktualizują ustawienia w pamięci i kolejkują
  migawkę. Plik `wiiu_settings.dat` zapisuje niskopriorytetowy wątek SDL;
  przejście w tło i wyjście czekają na kolejkę dopiero po zatrzymaniu audio i
  renderowania. Żadne menu, wyjście z pauzy ani zmiana sceny nie blokuje się na
  zapisie karty SD.
- Tekstury strumieniowe są alokowane raz, w maksymalnym rozmiarze (800×450).
  Zmiana rozdzielczości zmienia tylko logiczny rozmiar renderowania i
  prezentowany fragment, więc działa od następnej klatki w menu i pauzie bez
  alokowania/niszczenia tekstur GPU i bez przerw w dźwięku. Układ wyjść jest
  zatrzaskiwany na całą klatkę, a przełączanie TV/GamePada następuje tylko przy
  rzeczywistej zmianie (plus ponowne potwierdzenie po starcie i powrocie z
  HOME).

### Sterowanie żyroskopem

W pauzie (`GYRO`) i w menu głównym (`OPTIONS > GYRO`):

- `GYRO STEERING`: `OFF`, `HYBRID` (drążek + żyroskop), `GYRO ONLY`.
- `SENSITIVITY`: 1–5.
- `INVERT AXIS`: `OFF` / `ON` (kierunek przechyłu).
- `RECENTER GYRO`: ponowne ustawienie położenia neutralnego.

Sterowanie żyroskopowe korzysta z GamePada (VPAD) i działa tylko podczas
aktywnego wyścigu; menu i pauza go ignorują. Neutralne położenie jest łapane
przy starcie, wznowieniu i po naciśnięciu **L3**. GamePad jest czytany
bezpośrednio przez `VPADRead` (przyciski, drążki i żyroskop z jednej kolejki
próbek), a Pro Controller / Classic Controller przez SDL.

### Wibracje GamePada

W `OPTIONS` oraz w menu pauzy dostępny jest przełącznik `VIBRATION`
(`WIBRACJE`) z wartościami `OFF` / `ON` (`WYŁ.` / `WŁ.`).
Domyślnie wibracje są wyłączone; włączenie wykonuje krótki pulse
potwierdzający. Ustawienie jest zapisywane w `wiiu_settings.dat`.

Wibracje obsługuje wyłącznie silnik GamePada (`VPADControlMotor` /
`VPADStopMotor`); Pro Controller i Classic Controller nie mają wibracji.
Gdy opcja jest włączona, krótkie pulse'e pojawiają się przy:

- uderzeniu w ścianę lub podłoże (siła zależna od prędkości),
- zderzeniu z innym statkiem,
- trafieniu miną, rakietą lub pociskiem,
- porażeniu prądem (powtarzany lekki pulse oraz mocniejszy przy trafieniu).

Tarcza blokuje trafienia i wibracje. Wibracje zatrzymują się natychmiast
przy wyłączeniu opcji, pauzie, zakończeniu wyścigu, zmianie sceny oraz
przejściu aplikacji w tło.

### Dotyk GamePada, auto-przyspieszenie i zrzuty ekranu

- **`TOUCH CONTROLS`** (`STEROWANIE DOTYKIEM`, w `OPTIONS > GAMEPAD` oraz w
  pauzie, domyślnie `OFF`) włącza gesty na ekranie GamePada: przesunięcie
  palcem w lewo/prawo/górę/dół nawiguje po menu, tapnięcie zatwierdza/wybierza,
  a przytrzymanie ok. 0,55 s działa jak „wstecz”. Dotyk jest ignorowany podczas
  aktywnego wyścigu, więc nie przeszkadza w sterowaniu.
- **`AUTO THROTTLE`** (`AUTO PRZYSPIESZENIE`, domyślnie `OFF`) automatycznie
  utrzymuje pełny ciąg podczas wyścigu; hamulce powietrzne i sterowanie działają
  bez zmian.
- **`SCREENSHOT`** (`ZRZUT EKRANU`, w menu pauzy) zapisuje bieżącą klatkę jako
  plik BMP (24-bitowy) do `sd:/wiiu/apps/WIIUpout/saves/screenshots/`
  (`shot_000.bmp`, `shot_001.bmp`, …). Zapis następuje na końcu bieżącej
  klatki; krótki pulse wibracji potwierdza wykonanie, jeśli wibracje są włączone.

### Język polski

Gra ma opcjonalny język polski interfejsu. Przełącznik `LANGUAGE`
(`ENGLISH` / `POLSKI`) jest pierwszą pozycją w `OPTIONS` i działa od razu,
bez restartu. Domyślnie aktywny jest angielski.

- Tłumaczone jest całe UI: menu główne, opcje, sterowanie, pauza, wyniki,
  HUD, ekran tytułowy oraz strony `DISPLAY` / `GYRO`.
- Bez zmian zostają: nazwy zespołów, pilotów, klas i torów, credits oraz
  intro (napisy są wypalone w wideo).
- Napisy pochodzą z `wipeout-rewrite/src/wipeout/i18n.h/.c` (tabela EN/PL).
  Font `drfonts` ma tylko `A–Z`, `0–9`, `:` i `.`, więc polskie wielkie
  litery `Ą Ć Ę Ł Ń Ó Ś Ź Ż` dokłada osobny atlas `font_pl.h` (generowany
  przez `tools/make_pl_font.py`). W trybie angielskim oryginalny font jest
  używany bez zmian.
- W napisach nie ma `?` ani `!` — font nie ma takich glifów.
- Na Wii U ekran tytułowy w trybie PL pokazuje `NACIŚNIJ A`.

### Zapis ustawień i migracja

- Ustawienia WIIUpout (ekrany, rozdzielczość, detale, żyroskop, język,
  wibracje, tryb wydajności, auto-rozdzielczość, auto-przyspieszenie, dotyk)
  są w osobnym pliku `wiiu_settings.dat`; `save.dat` z postępami i rekordami ma
  dawny układ. Format `wiiu_settings.dat` to wersja 5; pliki wersji 1–4 są przy
  pierwszym uruchomieniu migrowane bez utraty ustawień (dla wersji 1 język =
  `ENGLISH`; wibracje w wersjach 1/2 = `OFF`; tryb wydajności = `OFF` w każdej
  migracji sprzed v4; nowe opcje v5 = `OFF`).
- Nowy katalog zapisów:
  `fs:/vol/external01/wiiu/apps/WIIUpout/saves/` (logiczne
  `sd:/wiiu/apps/WIIUpout/saves/`).
- Przy pierwszym uruchomieniu pliki z dawnego
  `fs:/vol/external01/wiiu/apps/wipeout/saves/` są kopiowane do nowej
  lokalizacji, jeśli w nowej ich nie ma. Stare zapisy nie znikają.

## Architektura portu

### Wideo

Wykorzystano `render_software` wpuszczany jako tekstura strumieniowa do
renderera GX2 z SDL2 dla Wii U:

- domyślny framebuffer: **400×225** (16:9), format **`SDL_PIXELFORMAT_RGBA8888`**
  (na big-endian Wii U kolejność bajtów w pamięci to R, G, B, A, zgodnie z `rgba_t`),
- wyjście: bieżący tryb TV Wii U (480p / 720p / 1080p) — skalar GX2 powiększa
  obraz z filtrowaniem liniowym; GamePad ma osobny cel 854×480,
- zachowanie proporcji 16:9 przez letterbox/pillarbox na każdym wyjściu,
- bufor CPU jest czyszczony przez `DCFlushRange()` przed prezentacją GX2,
- vsync jest wyłączony (`SDL_RENDERER_ACCELERATED` bez
  `SDL_RENDERER_PRESENTVSYNC`), żeby wolne klatki nie były kwantyzowane przez
  oczekiwanie na 60 Hz do 30/20/15 fps.

W `render_software.c`:

- płaskie trójkąty z nieprzezroczystym kolorem wierzchołków mają szybką
  ścieżkę z całkowitoliczbową modulacją koloru i blendingiem; pętla pikselowa
  jest wyspecjalizowana dla kombinacji depth test/write i trybu blendu, więc
  te sprawdzenia nie są powtarzane dla każdego piksela,
- głębia to 16-bitowy bufor stałoprzecinkowy czyszczony przez `memset`; szybka
  ścieżka interpoluje głębię jako całkowity fixed-point 16.15 i nie używa
  floatów do testu głębi,
- UV z korekcją perspektywy korzysta z instrukcji `fres` Espresso plus jeden
  krok Newtona-Raphsona zamiast pełnego `fdiv` na widoczny piksel; dokładne
  `q == 1` pozostaje równe 1, żeby pikselowo wyrównane tekstury 2D się nie
  przesuwały,
- sprite'y HUD/menu 2D — zarówno płaskie, jak i kolorowe/Gouraud — mają
  affine'ową szybką ścieżkę bez głębi i reciprocala,
- na Wii U niebo jest rysowane po nieprzezroczystej scenie i tylko w piksele,
  których głębia wciąż jest na wartości czyszczenia, co unika cieniowania i
  zapisów nieba pod torem i obiektami,
- trójkąty w całości przed near-plane pomijają kopiowanie w `clip_near()`;
  trójkąty w całości poza płaszczyznami clip-space są odrzucane przed
  dzieleniem perspektywicznym i sortowaniem,
- klucz sortowania jest liczony raz na trójkąt,
- zasięg rysowania (`far_plane`) jest konfigurowalny w runtime przez `DETAILS`,
- długie nagłówki napisów końcowych są automatycznie zmniejszane, aby mieściły
  się w buforze.

### Big-Endian / PowerPC

- TIM/CMP, geometria `.prm/.trv/.trf/.trs/.ttf`, sekcje torów i nagłówki QOA
  są czytane przez jawne funkcje `get_*_le` / `get_*` (kolejność big-endian
  zależna od formatu danych), a nie przez rzutowanie struktur plików.
- Framebuffer/tekstura ekranu: `RGBA8888` (R,G,B,A w pamięci), a nie
  `ABGR8888` używany na platformach little-endian.
- Ekran tytułowy WIIUpout jest generowany jako surowe RGBA
  (`wiptitle.rgba`), kopiowane do tekstury gry.
- Audio: silnik miksuje `float`, backend Wii U konwertuje próbki do
  `AUDIO_S16MSB` (LPCM16 big-endian) wymaganego przez AX.
- Zapis `save.dat` jest natywny dla PowerPC (ten sam układ structu przy
  zapisie i odczycie); nie jest kompatybilny z plikami zapisu z PC.

### Ścieżki

W `wut` karta SD jest montowana jako `fs:/vol/external01`, więc logiczne
ścieżki `sd:/wiiu/apps/WIIUpout/...` są realizowane przez
`fs:/vol/external01/wiiu/apps/WIIUpout/...`. Nie należy wywoływać `mkdir()`
ani `stat()` bezpośrednio na `sd:` — `wut`/newlib nie ma urządzenia `sd`
i część wrapperów (m.in. `mkdir`) indeksuje `devoptab_list[-1]`, co powoduje
crash na konsoli i w Cemu.

Dane gry (`name` zaczyna się od `wipeout/...`):

1. `fs:/vol/content/wipeout/...` (osadzone w WUHB),
2. `fs:/vol/external01/wiiu/apps/wipeout/wipeout/...` (logiczne
   `sd:/wiiu/apps/wipeout/wipeout/...`).

Zapisy: `fs:/vol/external01/wiiu/apps/WIIUpout/saves/` (logiczne
`sd:/wiiu/apps/WIIUpout/saves/`). Katalog jest tworzony przy starcie.

### Intro i ekran tytułowy

Na Wii U build startuje bezpośrednio z ekranem tytułowym WIIUpout
(„WIIUpout / port by gramodrana”). Opcjonalne intro MPEG (`pl_mpeg`) było
niestabilne na 32-bitowym big-endian Espresso; reszta gry, łącznie z menu,
wyścigami, HUD-em i dźwiękiem, działa poprawnie.

## Sterowanie

GamePad (bezpośrednio przez VPAD) oraz Wii U Pro Controller / Classic
Controller (przez surowe API joysticków SDL2):

| Przycisk | Akcja |
|---|---|
| Lewy analog / D-pad ← → | sterowanie (analogowo) |
| D-pad / lewy analog ↑ ↓ | nawigacja w menu |
| A lub ZR | thrust |
| B lub X | broń (B dodatkowo „wstecz” w menu) |
| ZL lub L | lewy airbrake |
| R | prawy airbrake |
| Plus | start / pauza / potwierdzenie |
| Minus | zmiana kamery (Y) / „wstecz” w menu (Select) |
| L3 (wciśnięcie lewego drążka) | recenter żyroskopu |

Wyjście z gry: menu główne → `QUIT` (powrót do menu Wii U/Aroma).
Home/ProcUI jest obsługiwany przez sterownik wideo SDL2: w tle aplikacja nie
renderuje, pauzuje audio i czeka na powrót lub żądanie zamknięcia.

## Audio

- SDL2 Wii U / AX: 44 100 Hz, stereo, `AUDIO_S16MSB`, bufor 2048 ramek
  (ok. 46 ms), podwójne/triple buforowanie po stronie sterownika AX.
- Mikser gry działa w wątku audio SDL2; konwersja float → S16MSB odbywa się
  w `platform_audio_callback()`.
- Audio jest wstrzymywane w tle i wznawiane po powrocie do foregroundu.

## Budowanie

Wymagany jest devkitPro z `devkitPPC`, `wut`, `wiiu-portlibs` (SDL2 2.28/2.32
z flagami Wii U) oraz narzędziami `elf2rpl`/`wuhbtool`:

```sh
export DEVKITPRO=/opt/devkitpro
make -j4
```

lub bez eksportu:

```sh
make DEVKITPRO=/opt/devkitpro -j4
```

Wynik: `WIIUpout.wuhb`.

Repozytorium nie zawiera danych gry. Aby zbudować WUHB z danymi, umieść własną
kopię danych wipEout (PSX NTSC + modele common z PC, zgodnie z wymaganiami
wipeout-rewrite) w `content/wipeout/`; dołączony plik
`content/wipeout/game_data_goes_here.txt` opisuje układ katalogów. W ten sposób
zbudowane jest wydanie WUHB.

Ikona, splashscreeny i ekran tytułowy są budowane ze źródeł w `img/` przez:

```sh
python3 tools/make_assets.py
```

Atlas polskich liter (`wipeout-rewrite/src/wipeout/font_pl.h`) jest już
dołączony do źródeł. Można go odtworzyć lub wygenerować podgląd przez:

```sh
python3 tools/make_pl_font.py
python3 tools/make_pl_font.py --preview /tmp/pl_font.png
```

## Wdrożenie

```sh
./deploy.sh <IP_WIIU> [PORT]
# np.
./deploy.sh 192.168.1.50 50000
```

Skrypt używa `curl -T` i wysyła plik do
`/wiiu/apps/WIIUpout/WIIUpout.wuhb` na SD karty Wii U. Domyślny port to `50000`
(FTPiiU Everywhere); można podać inny jako drugi argument lub przez
`FTPIIU_PORT`. Po wgraniu uruchom **WIIUpout** z menu Aroma. Stare zapisy z
`/wiiu/apps/wipeout/saves/` zostaną automatycznie skopiowane przy pierwszym
uruchomieniu.

## Co zmieniono względem oryginału

Baza: `phoboslab/wipeout-rewrite`, commit `b425ecb` — zmodyfikowano 21 plików
upstream (+864 / −171 linii) i dodano 2 133 linie nowych źródeł Wii U
(`platform_wiiu.c/.h`, `wiiu_options.c/.h`, `i18n.c/.h`, `font_pl.h`).
Szczegółowa, ilustrowana lista jest na
[stronie projektu](https://multicolor-rgb.github.io/WIIUPout/pl/#changes).

- **Nowy backend Wii U** (`platform_wiiu.c/.h`): wideo GX2 i audio AX przez
  SDL2, bezpośredni odczyt VPAD dla GamePada (przyciski, drążki, żyroskop,
  wibracje), joystick SDL dla Pro/Classic Controller, obsługa tła ProcUI.
- **Poprawki big-endian**: jawne funkcje czytające little-endian dla TIM/CMP,
  geometrii, sekcji torów i nagłówków QOA; framebuffer `RGBA8888`; konwersja
  audio float → `S16MSB`; natywny dla PowerPC `save.dat`.
- **Tryby dwóch ekranów**: MIRROR, CLEAN TV, CLEAN PAD, GAMEPAD ONLY, TV ONLY;
  jedno przejście 3D i kopia bufora dla czystego wyjścia; jeden
  `GX2SwapScanBuffers()` na klatkę.
- **Renderer i opcje obrazu**: strumieniowany renderer software, wyłączony
  vsync, rozdzielczość w runtime (320×180 … 800×450), DETAILS LOW/MEDIUM/HIGH,
  szybkie ścieżki renderera i odrzucanie poza clip-space; wyspecjalizowane pętle
  spanów, 16-bitowa głębia fixed-point, reciprocal oparty o `fres`, affine'owe
  blity 2D i niebo rysowane na końcu tylko w pustych pikselach głębi.
- **Tryb wydajności i narzut drugiego ekranu**: preset tylko dla TV, który
  pomija migawki czystej sceny i kopie lustra; migawka czystej sceny jest
  robiona tylko w trybach CLEAN poza menu, a lustrzane wyjście czyta
  bezpośrednio z zablokowanego bufora. Tekstury strumieniowe mają stały,
  maksymalny rozmiar, więc zmiana rozdzielczości działa od razu bez realokacji,
  a ustawienia zapisuje wątek w tle zamiast blokować menu i wyjście z pauzy.
- **Sterowanie żyroskopem**: OFF / HYBRID / GYRO ONLY, czułość, odwracanie osi,
  recenter na L3.
- **Wibracje GamePada**: opcjonalne wibracje przy uderzeniach, zderzeniach,
  trafieniach bronią i porażeniu prądem.
- **Polska lokalizacja**: tabela napisów EN/PL, atlas `font_pl.h`,
  przetłumaczone menu, HUD, ekran tytułowy i strony opcji.
- **Nowe strony opcji i pauzy**: LANGUAGE, DISPLAY, GYRO, GAMEPAD, VIBRATION,
  SCREENSHOT.
- **Dotyk GamePada, auto-przyspieszenie, auto-rozdzielczość i zrzuty ekranu**:
  gesty menu na ekranie dotykowym, automatyczny ciąg w wyścigu, dynamiczne
  schodzenie z rozdzielczością poniżej wybranego maksimum oraz zapis klatek BMP
  na kartę SD.
- **Ustawienia i zapisy**: `wiiu_settings.dat` w wersji 5 z migracją v1–v4,
  nowy katalog zapisów i jednorazowe kopiowanie starych zapisów.
- **Ekran tytułowy i intro**: własna grafika WIIUpout; intro MPEG pomijane na
  Wii U, bo `pl_mpeg` było niestabilne na Espresso.
- **Budowanie, pakowanie i narzędzia**: główny `Makefile`, pakowanie WUHB przez
  `wuhbtool`, `tools/make_assets.py`, `tools/make_pl_font.py`, `deploy.sh`.
- **Dokumentacja**: dwujęzyczny README i dwujęzyczna strona GitHub Pages ze
  zrzutami ekranu.

## Autorzy i licencja

- **Port na Wii U:** gramodrana — autor portu (`APP_AUTHOR` w Makefile, podpis
  na ekranie tytułowym).
- **Na podstawie:** [wipeout-rewrite](https://github.com/phoboslab/wipeout-rewrite)
  autorstwa **Dominica Szablewskiego (phoboslab)**, commit `b425ecb`.
- **Oryginalna gra:** wipEout (1995), wydana przez Psygnosis. Nazwy, zespoły,
  tory, muzyka i grafika należą do ich prawowitych właścicieli.
- **Prowadzenie repozytorium i wydań:** multicolor-rgb.

Upstreamowe wipeout-rewrite nie ma **żadnej licencji** i wyraźnie zabrania
użycia komercyjnego. WIIUpout to darmowy, niekomercyjny port fanowski i nie
dodaje nowej licencji do kodu upstream. Dane gry nie są częścią repozytorium;
dane osadzone w wydaniu WUHB pozostają własnością ich właścicieli. wipEout jest
znakiem towarowym swojego właściciela; projekt nie jest powiązany z Sony,
Psygnosis ani Nintendo ani przez nie wspierany.

## Linki

- Strona projektu (PL): https://multicolor-rgb.github.io/WIIUPout/pl/
- Strona projektu (EN): https://multicolor-rgb.github.io/WIIUPout/
- Wydania: https://github.com/multicolor-rgb/WIIUPout/releases
- Upstream: https://github.com/phoboslab/wipeout-rewrite
