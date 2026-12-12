# District Planner — mod do planowania i budowania w Workers & Resources: Soviet Republic

<p align="center">
  <img src="docs/img/logo.png" alt="District Planner" width="160">
</p>

<p align="center"><b>Darmowy mod. Jeśli Ci się podoba, możesz wesprzeć jego rozwój:</b></p>

<p align="center">
  <a href="https://github.com/sponsors/Jaroslawczyk"><img alt="GitHub Sponsors" src="https://img.shields.io/badge/GitHub%20Sponsors-Sponsor-EA4AAA?style=for-the-badge&logo=githubsponsors&logoColor=white"></a>
  <a href="https://ko-fi.com/jaroslaw_moder"><img alt="Ko-fi" src="https://img.shields.io/badge/Ko--fi-Support-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white"></a>
  <a href="https://www.buymeacoffee.com/jaroslaw_moder"><img alt="Buy Me a Coffee" src="https://img.shields.io/badge/Buy%20Me%20a%20Coffee-Donate-FFDD00?style=for-the-badge&logo=buymeacoffee&logoColor=black"></a>
  <a href="https://www.patreon.com/c/Jaroslaw_moder"><img alt="Patreon" src="https://img.shields.io/badge/Patreon-Support-F96854?style=for-the-badge&logo=patreon&logoColor=white"></a>
  <a href="https://www.donationalerts.com/r/jaroslaw_moder"><img alt="DonationAlerts" src="https://img.shields.io/badge/DonationAlerts-Donate-F57D07?style=for-the-badge"></a>
  <a href="https://youtube.com/@jaroslaw-moder"><img alt="YouTube" src="https://img.shields.io/badge/YouTube-Subscribe-FF0000?style=for-the-badge&logo=youtube&logoColor=white"></a>
</p>

**Languages:** English · [Русский](README.ru.md) · [Polski](README.pl.md) · [Français](README.fr.md) · [Español](README.es.md) · [简体中文](README.zh.md)

District Planner to nieoficjalny mod do *Workers & Resources: Soviet Republic*. Zaznaczasz fragment terenu na
mapie i wybierasz, co ma tam stanąć. Mod rysuje nad światem gry kompletny plan: zabudowę mieszkaniową, usługi,
ulice, dojazdy, chodniki, przystanki autobusowe, węzły instalacji i linie energetyczne. Następnie **buduje cały
plan w prawdziwej grze jednym przyciskiem**. Buduje w trybie budowy wybranym w grze, a gra pobiera opłaty
jak zwykle.

Oprócz dzielnic mieszkaniowych mod planuje parki, strefy przemysłowe z łańcuchami produkcji oraz trasy drogowe
i kolejowe z mostami, tunelami i węzłami. Oblicza też transport publiczny, pokazuje statystyki stref i
rozbiera strefy.

Interfejs jest domyślnie **po angielsku**. W *Ustawieniach* można wybrać dziesięć kolejnych języków: Русский,
Polski, Deutsch, Français, 简体中文, Español, العربية, Slovenčina, Čeština, Српски.

> **Obsługiwane wersje gry:** obie opcje uruchamiania, 64‑bit. DirectX 11.1 (`SOVIET64.exe`): 1.1.1.13 oraz buildy Steam 26898154 / 26953348. DirectX 11.0 (`SOVIET.exe`): build Steam 26953348.
> Na każdej innej wersji mod nadal rysuje plany, ale przyciski budowy są wyłączone. Wewnętrzne funkcje gry
> przesuwają się między wersjami, a wywołanie złego adresu zawiesiłoby grę. W takim przypadku w logu pojawia się
> `direct build calls: this game build is not supported`.

---

## Spis treści

1. [Instalacja](#instalacja)
2. [Korzystanie z moda](#korzystanie-z-moda)
3. [Jak to działa — i dlaczego tak](#jak-to-działa--i-dlaczego-tak)
4. [Architektura](#architektura)
5. [Skąd pochodzą dane](#skąd-pochodzą-dane)
6. [Tłumaczenia](#tłumaczenia)
7. [Budowanie ze źródeł](#budowanie-ze-źródeł)
8. [Debugowanie i flagi testowe](#debugowanie-i-flagi-testowe)
9. [Ograniczenia](#ograniczenia)
10. [Licencje i zastrzeżenie](#licencje-i-zastrzeżenie)

---

## Instalacja

**Nic nie trzeba budować ani instalować** — mod to jeden plik.

1. Pobierz `DistrictPlanner-vX.Y.Z.zip` ze strony [Releases](https://github.com/Jaroslawczyk/SovietRepubPlanner/releases/latest).
2. Rozpakuj `dinput8.dll` do folderu gry, obok `SOVIET64.exe`. Działa każdy z przycisków uruchamiania (DirectX 11.0 lub 11.1).
   (Steam: prawy przycisk na grze → *Zarządzaj* → *Przeglądaj pliki lokalne*).
3. Uruchom grę jak zwykle i wczytaj zapis. Po prawej pojawi się 8 przycisków moda, **F8** otwiera planer.
4. Aby odinstalować mod, usuń `dinput8.dll` z folderu gry.

Wystarczy Windows 10/11 (64-bit): bez Visual C++ Redistributable, bez .NET, bez loadera modów. Jeśli inny mod używa już
`dinput8.dll` (robią tak niektóre loadery), naraz można zainstalować tylko jeden z nich.
Samodzielne budowanie jest potrzebne tylko do rozwoju — zob. [Budowanie ze źródeł](#budowanie-ze-źródeł).

Wystarczy dowolna karta graficzna, na której działa gra. Interfejs dopasowuje się do rozdzielczości ekranu; rozmiar można zmienić w ustawieniach moda.

**Linux / Steam Deck** (nietestowane): dodaj `WINEDLLOVERRIDES="dinput8=n,b" %command%` do opcji uruchamiania gry w Steam, inaczej Proton nie załaduje `dinput8.dll` moda.

Mod zapisuje obok pliku exe następujące pliki:

| Plik | Przeznaczenie |
|---|---|
| `DistrictPlanner.log` | Log: co załadowano, przechwycono, zaplanowano i zbudowano, oraz błędy |
| `DistrictPlanner.ini` | Położenie i rozmiary okien ImGui |
| `DistrictPlanner.settings.txt` | Twoje wybory (język, rodzaje dróg, normy …) |
| `DistrictPlanner.metrics.txt` | Czasy i liczniki wywołań do diagnostyki |

**Zapisz grę przed budową.** Budowy ani niwelacji terenu nie można cofnąć jednym przyciskiem.

---

## Korzystanie z moda

Po wczytaniu zapisu po prawej stronie ekranu pojawia się kolumna ośmiu przycisków. Każdy otwiera okno.
Przycisk dzielnicy (także **F8**) można przeciągać.

| Przycisk | Okno | Co robi |
|---|---|---|
| Domy | **District Planner** | Dzielnica mieszkaniowa wewnątrz dowolnego obrysu |
| Drzewa | **Parki** | Parki, napisy z roślin, pędzle do sadzenia |
| Fabryka | **Przemysł** | Łańcuch produkcji i strefa przemysłowa dla niego |
| Droga | **Infrastruktura** | Trasy drogowe / kolejowe z mostami, tunelami, węzłami |
| Autobus | **Transport publiczny** | Jakie pojazdy i ile ich potrzeba na trasie |
| Wykres | **Strefa** | Czego potrzeba do ukończenia strefy oraz co zużywają i produkują jej budynki |
| Buldożer | **Usuwanie** | Rozbiórka wszystkiego w zaznaczonej strefie |
| Koło zębate | **Ustawienia** | Język, automatyczne przystanki, ponowne wczytanie danych gry |

### District Planner (karty)

- **Obszar** — jak zaznaczyć teren:
  - *Prostokąt*: dwa kliknięcia w przeciwległe rogi.
  - *Wielokąt*: kliknij każdy róg, a następnie zamknij obrys, klikając pierwszy punkt lub naciskając **Enter**.
  - *Pędzel*: przytrzymaj lewy przycisk i maluj. Promień jest regulowany. **Enter** lub *Gotowe* kończy.
  - Prawy klik anuluje. *Resetuj* czyści obszar. *Do planu* przenosi kamerę na plan.

  Ta karta zawiera także: obrót układu lub dopasowanie do dróg gry, podświetlanie stromych zboczy, dopuszczalną
  różnicę wysokości pod budynkiem, docelową liczbę mieszkańców, gęstość, typ układu i drogę obwodową wzdłuż
  obrysu.
- **Domy** — jakich budynków mieszkalnych użyć: jako ikon (w kolejności menu budowy gry) albo jako tabeli z
  wyszukiwaniem, filtrami i udziałami. Jeśli niczego nie wybierzesz, mod dobierze budynki sam.
- **Usługi** — sklepy, przedszkola, szkoły, ochrona zdrowia itd. Każdą można włączyć, wybrać budynek i ustawić
  jej normę (jeden obiekt na N mieszkańców). Usługi są rozmieszczane według zapotrzebowania i odległości
  pieszej.
- **Drogi** — rodzaje ulic, dojazdów i chodników oraz przystanki autobusowe. Przystanki są ustawiane automatycznie
  według zasięgu pieszego albo ręcznie. Przystanki można przeciągać po mapie, a plan jest przebudowywany.
- **Instalacje** — węzły wody, kanalizacji, ogrzewania i energii z ich rzeczywistymi promieniami obsługi i
  obciążeniami.
- **Parki / Gotowe / Szkic** — parki wewnątrz dzielnicy, gotowe zestawy dzielnic (wieś, osada, kwartał
  chruszczowek, mikrorejon, kwartał starego miasta) oraz widok szybkiego szkicu.

Podsumowanie na dole pokazuje domy, mieszkańców, długości, roboty ziemne, odległości do przystanków i usług oraz
to, co się nie zmieściło.

- **Wyrównaj teren pod budynkami** — natychmiast i za darmo; omija ekonomię gry.
- **Zbuduj wszystko naraz** — kolejność: ulice, budynki, dojazdy, chodniki, kontrola wejść, linie
  instalacji. Każdy element sprawdza sama gra. Jeśli gra odrzuci element, mod próbuje innych wariantów, a
  potem naprawia luki. Wynik zapisywany jest na dole panelu i w logu (`instant build summary`).

### Pozostałe okna

- **Parki** — dziewięć stylów parków (formalny, krajobrazowy, sportowy, bulwar, skwer pamięci …) z gęstością i
  ziarnem losowości. *Gotowe parki* to stałe zestawy. *Napisy* układają tekst z drzew lub krzewów. *Sadzenie* to
  zestaw pędzli: pas, obwód (kwadrat, koło, wielokąt) lub powierzchnia, z wybranymi gatunkami roślin i udziałami,
  oraz figury (symbole lub własny obrazek) ułożone z roślin.
- **Przemysł** — wybierz produkt i roczną produkcję. Mod buduje cały łańcuch dostawców (najpierw w głąb),
  magazyny, przenośniki i logistykę oraz układa je w strefie przemysłowej, którą zaznaczasz. *Gotowe kompleksy*
  to stałe zestawy, np. zakład spożywczy lub huta stali.
- **Infrastruktura** — *trasa* drogowa lub kolejowa rysowana punktami: rodzaj drogi, mosty nad wodą, tunele
  przez wzgórza, drogi jednokierunkowe i równoległe, łuki dopasowane do reguł gry. *Węzły* dają koniczynę,
  romb, trąbkę oraz węzły kolejowe (wiadukt, odgałęzienie, trójkąt torowy).
  Kolej ma własne zasady: łuki przechodzące jeden w drugi, tak jak rysuje je narzędzie gry; drugi tor w odległości
  6 m lub większej; stacje w punktach pośrednich; proste dojazdy do mostów; nie przecina drogi na
  jej zakręcie.
  Trasa powstaje z prostych i łagodnych łuków z uwzględnieniem wysokości: w górach wspina się serpentynami, a teren
  wyrównuje się w równe podłoże z naturalnymi skarpami (opcjonalnie jedno pod obie jezdnie, od 12 m).
  Tryb *na przełaj* wybiera najkrótszą drogę: głębokie wykopy i wysokie nasypy, z suwakami nachylenia i głębokości.
- **Infrastruktura → Ruch** — skrzyżowania i ulice ruchu samej gry, kliknięciami na mapie:
  - Tryb skrzyżowania: bez znaków, drogi z pierwszeństwem lub sygnalizacja. Dozwolone skręty z każdego wjazdu widać
    jako łuki i strzałki na asfalcie. Skręt można zakazać wszystkim albo tylko osobówkom, autobusom, ciężarówkom,
    maszynom rolniczym, tramwajom lub pociągom. Pojazdy już w drodze od razu szukają nowej trasy.
  - Ograniczenia prędkości 30–90, zakazy według rodzaju i masy pojazdu, ulice jednokierunkowe, usuwanie znaków,
    zmiana ulicy na dowolny rodzaj drogi (także bulwar), latarnie i słupy na drugą stronę.
  - **Pociągi na drogach:** drogę z torami tramwajowymi można połączyć z koleją bramami tramwajowymi. Pociąg jedzie
    po niej w całości, przestrzega ograniczeń i znaków, staje na czerwonym, trzyma odstęp od pojazdów i innych
    pociągów przed sobą, a samochody i autobusy czekają zamiast wjeżdżać w pociąg.
  - **Semafory dla pociągów i tramwajów** na drodze z torami dzielą tor na odcinki: pociąg lub tramwaj czeka przed
    semaforem, dopóki odcinek do następnego semafora jest zajęty.
  - Samochody, autobusy i ciężarówki nie wyprzedzają na ostatnich 100 m przed skrzyżowaniem i na drogach z torami.
  - Sygnalizacja gry działa tylko z prądem z podstacji blisko skrzyżowania. Zakładka o tym pisze, gdy
    skrzyżowanie ma sygnalizację, ale nie ma prądu.
- **Transport publiczny** — zaznacz trasę (A, przystanki, B) i wpisz liczbę pasażerów na dobę. Mod proponuje rodzaj
  transportu i liczbę pojazdów, korzystając z listy pojazdów gry, cen, lat i krajów.
- **Strefa** — zasoby i pieniądze potrzebne do ukończenia wszystkiego w strefie, pracownicy przy wybranym
  obciążeniu oraz zużycie i produkcja budynków.
- **Usuwanie** — zaznacz strefę i potwierdź. Budynki i place budowy są usuwane bezpośrednio. Drogi, linie i
  drzewa są usuwane za pomocą wbudowanego pędzla gry *Rozbiórka*.

---

## Jak to działa — i dlaczego tak

### Dlaczego DLL, a nie mod skryptowy

Wbudowany język skryptowy gry (skrypty Pyrois w `media_soviet/scripts`) nie potrafi stawiać budynków ani
rysować dróg. Pliki ini gry opisują budynki, ale nie zawierają logiki planowania. Jedynym sposobem, by *budować*
z poziomu moda, jest więc uruchomienie kodu wewnątrz procesu gry i wywoływanie jej własnych funkcji budowy.
Tak działa ten mod.

### Wejście do gry: proxy `dinput8.dll`

Gra ładuje `dinput8.dll` z własnego folderu przed systemowym — to standardowa kolejność przeszukiwania DLL w
Windows. Mod eksportuje te same funkcje co prawdziwa biblioteka DirectInput (`src/dinput8.def`) i przekazuje
każde wywołanie do `C:\Windows\System32\dinput8.dll`. Dlatego instalacja to zwykłe skopiowanie pliku, a
odinstalowanie to jego usunięcie. Żadne pliki gry nie są zmieniane.

### Podgląd i kontrola silnika: hooki IAT na `C3DDLL64.dll`

Silnik gry `C3DDLL64.dll` eksportuje około 2200 nazwanych metod C++ (`C3D_CAMERA`, `C3D_TERRAIN`, `C3D_INPUT`,
`C3D_BUILDING`, `C3D_FOREST` …). `SOVIET64.exe` importuje je po nazwie. Mod przepisuje wpisy w **tablicy adresów
importu** pliku exe, więc gra najpierw wywołuje mod, a mod dopiero oryginał (`src/engine.cpp`). Jest to stabilne
między aktualizacjami gry, ponieważ nazwy importów się nie zmieniają, w przeciwieństwie do adresów kodu. Dzięki
tym hookom mod odczytuje kamerę, wysokości terenu, mysz i klawiaturę, istniejące budynki oraz lasy.

### Rysowanie panelu: `IDXGISwapChain::Present`

Nakładka jest rysowana przez Dear ImGui na DirectX 11. Mod przechwytuje `Present` łańcucha wymiany gry. Hook jest
instalowany **późno**, po tym jak gra utworzy własne urządzenie: wcześniejsze przechwycenie powodowało awarię
przy starcie. Wejście obsługuje hook `WH_GETMESSAGE`, a nie subclassing okna, a bajty myszy i klawiatury są
odczytywane bezpośrednio z obiektu `C3D_INPUT`. Gra używa DirectInput w trybie wyłącznym, więc zwykłe komunikaty
okna nigdy do niej nie docierają.

### Budowanie: wywoływanie własnych narzędzi gry

Logika budowy (stawianie budynków, dróg, chodników, linii instalacji) znajduje się wewnątrz `SOVIET64.exe`, który
nie ma symboli. Została znaleziona metodą inżynierii wstecznej: odwołania krzyżowe do ciągów znaków, tablica
funkcji `.pdata`, deasemblacja oraz logowanie wywołań samej gry, gdy gracz używa narzędzia. Mod wywołuje te same
funkcje co narzędzia gry:

- **Budynki** — funkcja aktualizacji narzędzia budowy z opcją „postaw, jeśli poprawne”, tą samą drogą, którą gra
  idzie przy wklejaniu skopiowanego obszaru. Obrót i odbicie lustrzane są przekazywane bezpośrednio.
- **Linie** (drogi, chodniki, tory, rury, przewody, mosty, tunele) — funkcje menedżera sieci
  *start / update / commit*, z przyciąganiem do istniejących obiektów.
- **Sonda poprawności** — przed zatwierdzeniem mod odczytuje flagę *valid* podglądu (`mgr+0x315`). Dzięki temu
  może wypróbować wiele wariantów (inny kąt, inny punkt, kabel podziemny zamiast linii napowietrznej) **niczego
  nie budując**, zamiast zgadywać reguły gry.
- **Drzewa** są sadzone wewnątrz własnej funkcji silnika `C3D_FOREST::Refresh`, w wątku renderowania, ponieważ
  sadzenie z innego wątku wywalało renderer.

Każde takie wywołanie działa **w wątku aktualizacji gry**. Mod trafia tam przez hook
`CommonInterfaceGetButtonPress("TOOL_CANCEL")`, który gra odpytuje w każdej klatce. Wywołanie z jakiegokolwiek
innego wątku uszkadza stan gry.

Ponieważ gra sama akceptuje lub odrzuca każdy element i pobiera za niego opłatę, mod nigdy nie edytuje pieniędzy,
zasobów ani plików zapisu. Wszystko, co zostanie zbudowane, jest zwykłą budową w grze. Tylko *Wyrównaj teren*
zapisuje teren bezpośrednio, i panel o tym informuje.

### Różne wersje gry

Adresy funkcji exe i przesunięcia pól w obiekcie stanu gry zmieniają się z każdą aktualizacją. Mod trzyma
tablicę dla każdej wersji (`kBuilds` w `src/engine.cpp`), rozpoznawanej po `SizeOfImage` pliku exe. Na nieznanej
wersji przyciski budowy są wyłączane, zamiast ryzykować awarię. Metoda portowania jest opisana w
[docs/internals.md](docs/internals.md).

---

## Architektura

```
SOVIET64.exe ──loads──▶ dinput8.dll (this mod)
                          │
   main.cpp ──────────────┤  eksporty proxy → System32\dinput8.dll
                          │  późny hook IDXGISwapChain::Present → klatka ImGui
                          │  hook WH_GETMESSAGE, czcionki, ładowanie ikon/tekstur (WIC, DDS)
                          │
   engine.cpp ────────────┤  hooki IAT na importach C3DDLL64 (kamera, teren, wejście, budynki, las)
                          │  tablica adresów dla każdej wersji (kBuilds), dostęp do stanu gry (G)
                          │  kolejka zadań natychmiastowej budowy wykonywana w wątku gry
                          │  raporty sieci (co jest naprawdę połączone), skan strefy, rozbiórka
                          │
   catalog.cpp ───────────┤  typy budynków z media_soviet/buildings_types/*.ini + .bbox i folderów DLC,
                          │  przyłącza, obciążenia (wzory ciepła/energii z exe), nazwy z soviet<Lang>.btf
                          │
   planner.cpp ───────────┤  czysta geometria: obrys → ulice, kwartały, rzędy domów, usługi, przystanki,
                          │  chodniki, węzły i linie instalacji; sieć piesza (Dijkstra)
                          │
   ui.cpp ────────────────┤  okna, karty, wybieranie na mapie, podgląd planu nad terenem, ustawienia
     ├─ parks.inl, plants.inl, plantbrush.inl, plantfigures.inl   parki i sadzenie
     ├─ industry.inl                                              łańcuchy produkcji, strefy przemysłowe
     ├─ transport.inl                                             kalkulator transportu, trasy, flagi testowe
     ├─ interchange.inl                                           węzły drogowe i kolejowe
     ├─ zone.inl, demolish.inl, presets.inl                       statystyki stref, usuwanie, gotowe zestawy
                          │
   i18n.cpp + lang_data.inl  tłumaczenie T(), kształtowanie pisma arabskiego i kolejność od prawej do lewej
   diag.cpp / diag.h         wywołania chronione, ślad awarii, metryki, asserty ImGui w logu
```

### Wątki

| Wątek | Co w nim działa |
|---|---|
| Wątek renderowania (hook `Present`) | Interfejs ImGui, rysowanie nakładki, sadzenie drzew wewnątrz `C3D_FOREST::Refresh` |
| Wątek aktualizacji gry (hook odpytywania `TOOL_CANCEL`) | Każde wywołanie kodu budowy z exe: budynki, linie, rozbiórka, przyciąganie, sondy |
| Wątek roboczy planu | Przebudowa planu (`RegenStart` / `RegenPoll` w `ui.cpp`), aby gra nigdy się nie zawieszała |

Interfejs nigdy nie wywołuje kodu budowy bezpośrednio. Wstawia **zadania natychmiastowe** do kolejki
(`eng::QueueInstant`), a wątek gry wykonuje po kilka z nich na klatkę. Wynik każdego zadania jest sprawdzany
względem prawdziwych sieci gry: długości wektorów menedżerów i rekordów przyłączy budynków. Podsumowanie
raportuje więc to, co naprawdę istnieje, a nie to, o co poproszono.

### Przebieg planu

1. **Obrys** (prostokąt, wielokąt lub pędzel) → wielokąt we współrzędnych świata.
2. **Raster**: wysokości terenu, nachylenia, istniejące budynki, drogi i woda odczytane z silnika.
3. **Planer** (`planner.cpp`): szkielet ulic (pierścień / siatka / wieś), kwartały, rzędy domów dobrane z
   katalogu, usługi według zapotrzebowania i odległości pieszej, przystanki według zasięgu, sieć chodników, węzły
   instalacji w ich rzeczywistych promieniach.
4. **Podgląd**: plan narysowany nad terenem (nachylenia, wykop/nasyp, duchy budynków, linie).
5. **Budowa**: zadania w kolejce w porządku ulice → budynki → dojazdy → chodniki → instalacje, każde sprawdzane;
   odrzucone elementy dostają warianty; luki są naprawiane; zapisywany jest raport sieci.

### Odporność

- `diag::Guard` / `DIAG_SCOPE` opakowują ryzykowne wywołania w obsługę SEH i wyjątków C++. Błąd jest logowany z
  modułem i przesunięciem oraz śladem tego, co było uruchomione, a mod wyłącza daną funkcję zamiast ubijać grę.
- Asserty ImGui są wymuszone jako linie logu (`src/imgui_assert.h`).
- `build\dinput8.map` zamienia zapisane w logu przesunięcie na nazwę funkcji.

---

## Skąd pochodzą dane

Mod **nie zawiera żadnych plików gry**. Wszystko jest odczytywane w czasie działania z Twojej instalacji:

| Dane | Źródło |
|---|---|
| Budynki: rozmiar, wejścia, przyłącza, pracownicy, pojemność, zużycie, produkcja, styl | `media_soviet/buildings_types/*.ini`, `*.bbox`; DLC: `media_soviet/dlc*/buildings/<id>/building.ini` |
| Ikony budynków | `media_soviet/editor/tool_<id>.png`, DLC `imagegui.png` |
| Nazwy budynków, pojazdów, krajów, surowców | `media_soviet/soviet<Language>.btf` (własne tłumaczenia gry) |
| Pojazdy: pojemność, prędkość, cena, lata, kraj, obraz | `media_soviet/{vehicles,trains,helicopters,airplanes}/<id>/script.ini`, `preview.dds` |
| Obciążenia cieplne / energetyczne, promienie obsługi, kody odmowy | uzyskane inżynierią wsteczną `SOVIET64.exe` (opisane w `docs/`) |
| Teren, istniejące obiekty, stan budowy, ceny | odczytywane na żywo z silnika i stanu gry |

Wszystko, czego dowiedziano się o grze, jest spisane w [docs/](docs/README.md), z oznaczeniem źródła przy
każdym fakcie (files / game / code / unverified): zasady w `mechanics.md`, adresy exe w `internals.md`,
wygenerowane tabele wszystkich budynków i obciążeń oraz mapa drogowa rozwoju.

---

## Tłumaczenia

- Kod zapisuje każdy napis interfejsu po rosyjsku, opakowany w `T("…")`. Rosyjski tekst jest kluczem.
- `tools/lang/strings.json` zawiera wszystkie klucze z angielskim tekstem. `tools/lang/<code>.json` zawiera pozostałe
  języki, a `tools/lang/names_ar.json` — arabskie nazwy obiektów gry, ponieważ gra nie ma arabskiego
  pliku.
- Nazwy budynków i pojazdów pochodzą z własnego pliku `.btf` gry w wybranym języku. Jeśli nazwy tam brakuje,
  używana jest angielska.
- Pismo arabskie jest kształtowane (łączone formy liter, lam-alif) i układane od prawej do lewej przez mod, ponieważ
  ImGui rysuje tekst wyłącznie od lewej do prawej.
- Czcionką jest Segoe UI z dołączonymi Tahoma i Microsoft YaHei. Glify są ładowane na żądanie, dzięki czemu
  chiński i arabski działają bez ogromnego atlasu czcionki.

Aby dodać lub zmienić napis:

```bat
python tools\lang_extract.py      :: zbierz klucze z src\ do tools\lang\strings.json
rem   dodaj angielski tekst i tłumaczenia w tools\lang\*.json
python tools\lang_check.py        :: każdy klucz obecny, ta sama kolejność %d/%s, te same ##id i \n
python tools\gen_lang.py          :: zapisuje src\lang_data.inl
build.bat
```

---

## Budowanie ze źródeł

Wymagania: Windows, Visual Studio lub Build Tools z obciążeniem „C++ x64”, git oraz Python 3 dla narzędzi
tłumaczeń.

```bat
git clone git@github.com:Jaroslawczyk/SovietRepubPlanner.git DistrictPlanner
cd DistrictPlanner
build.bat
```

`build.bat` znajduje Visual Studio przez `vswhere`. Przy pierwszym uruchomieniu klonuje Dear ImGui do
`third_party\imgui` na przypięty, przetestowany commit. Wynik: `build\dinput8.dll` i `build\dinput8.map`.
Skopiuj DLL obok `SOVIET64.exe`.

Testy offline (gra niepotrzebna): `tools\plan_test.bat` i `tools\park_test.bat` kompilują planer z zaślepionym
silnikiem i renderują plan do pliku PNG.

---

## Debugowanie i flagi testowe

Log to `DistrictPlanner.log` obok `SOVIET64.exe`. Pliki flag umieszczone obok exe są odczytywane jednorazowo i
usuwane przez mod:

| Plik | Zawartość | Efekt |
|---|---|---|
| `DistrictPlanner.selftest` | `1` normalny, `3` gęsty, `4` wieś, `5` swobodny obrys z drogą obwodową | Planuje testową dzielnicę na wolnym płaskim terenie przy kamerze |
| `DistrictPlanner.instant` | — | Buduje bieżący plan |
| `DistrictPlanner.netreport` | `x z r` | Zapisuje do `DistrictPlanner.report.txt`, co jest naprawdę połączone wokół punktu |
| `DistrictPlanner.uitest` | `set`, `inf`, `tr …`, `park`, `off` | Otwiera lub zamyka okna (do zrzutów ekranu) |
| `DistrictPlanner.lang` | `en`, `de`, `zh` … | Przełącza język interfejsu |
| `DistrictPlanner.hide` | — | Ukrywa nakładkę na potrzeby czystych zrzutów ekranu |
| `DistrictPlanner.goto` / `.lookat` | `x z` | Przesuwa kamerę |
| `DistrictPlanner.stamptest` | `kind idx [x z angle]` | Stawia gotowy zestaw (1 dzielnica, 2 park, 3 przemysł) |
| `DistrictPlanner.tool` | `<tool name>` | Wybiera narzędzie gry i loguje jego wywołania start/update/commit (do inżynierii wstecznej) |
| `DistrictPlanner.trban` | `x z from to 0\|1 [who]` | Zakazuje lub zezwala na skręt na skrzyżowaniu (kąty w stopniach; who: `0x10000` tramwaje, `0x20000` pociągi) |
| `DistrictPlanner.trcross` | `x z mode` | Tryb skrzyżowania: 0 bez znaków, 1 z pierwszeństwem, 2 sygnalizacja |
| `DistrictPlanner.trsig` | `x z dx dz 0\|1` | Stawia lub usuwa semafor dla pociągów i tramwajów na drodze z torami |
| `DistrictPlanner.trfuel` | `1` / `0` | Napełnia zbiorniki wszystkich pojazdów szynowych / tylko zapisuje w logu |

`tools\launch.ps1 -Restart` uruchamia grę i w około minutę wchodzi do ostatniego zapisu. `tools\shot.ps1` robi zrzut
ekranu okna gry. `tools\*test.ps1` to testy w grze uruchamiane jednym poleceniem.

---

## Ograniczenia

- Windows, DirectX 11, 64-bit; budowanie tylko w wersjach gry 1.1.1.13, 26898154 i 26953348 (planowanie działa wszędzie).
- Okno gry musi być na wierzchu, gdy trwa natychmiastowa budowa. Gra nie aktualizuje świata w
  tle.
- W bardzo gęstych układach pojedynczy fragment ulicy, chodnika lub podstacja może pozostać niepołączony.
  Panel i raport sieci pokazują takie luki na czerwono.
- Tłumaczenia są wspomagane maszynowo, a terminy gry zaczerpnięto z własnych plików językowych gry. Długie
  zawijane podpowiedzi po arabsku mogą się zawijać od niewłaściwej strony.
- Mod nie jest powiązany z twórcą gry. Aktualizacja gry może go zepsuć, dopóki nie zostanie dodana nowa tablica
  adresów.

---

## Wesprzyj projekt

Mod jest darmowy i taki pozostanie. Jeśli oszczędza Ci czas, dobrowolna darowizna pomaga mi utrzymywać go po aktualizacjach gry. Darowizna nie daje dodatkowych funkcji. Zgłoszenia błędów na GitHubie są równie cenne.

- [GitHub Sponsors](https://github.com/sponsors/Jaroslawczyk)
- [Ko-fi](https://ko-fi.com/jaroslaw_moder)
- [Buy Me a Coffee](https://www.buymeacoffee.com/jaroslaw_moder)
- [Patreon](https://www.patreon.com/c/Jaroslaw_moder)
- [DonationAlerts](https://www.donationalerts.com/r/jaroslaw_moder)

---

## Licencje i zastrzeżenie

- **Dear ImGui** — licencja MIT, © Omar Cornut. Jest pobierany podczas budowania i nie wchodzi w skład tego repozytorium.
- Czcionki (Segoe UI, Tahoma, Microsoft YaHei) są ładowane z Twojej instalacji Windows i nie są dystrybuowane.
- Mod nie zawiera plików gry. *Workers & Resources: Soviet Republic* jest © 3Division. Ten projekt nie jest
  powiązany z 3Division ani przez nią popierany.
- Używasz go na własne ryzyko; rób kopie zapasowe zapisów gry.
