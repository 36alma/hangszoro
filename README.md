# Hangszóró (ESP32-S3 és ESP32-C3 mixer kliens)

## 1. Mit csinál

Az ESP32-S3 vagy ESP32-C3 csatlakozik a mixer WebSocket streamjéhez (`ws://<szerver>:8766/api/mixer/stream`), az érkező MP3 hangot dekódolja, és I2S-en keresztül egy PCM5102A DAC-ra játssza.

A hang mellett, külön, alacsony prioritású taszkban:

- 2 másodpercenként mérést készít (puffer, csomagok, WiFi, processzor, memória), és elküldi a szervernek (`POST /api/device/telemetry`). Hálózat nélkül kb. 1 órányit tárol (C3-on 2 percnyit), és utólag küldi el.
- A válaszban új beállítást vagy frissítési ajánlatot kaphat. Csak a saját kulcsával aláírtat fogadja el.
- Ha nincs tokenje, a szerver elutasítja, vagy 1 perce nem érhető el, UDP-n (8767-es port) segítséget kér, és az admin felületről visszakaphatja a beállítását.

Állapot: az `1.0.0`-s firmware valódi hangszórón még **nincs kipróbálva**.

## 2. Hardver és bekötés

PCM5102A modul bekötése (az alapértelmezett GPIO-k a `config.json`-ból módosíthatók):

| PCM5102A | ESP32 / tápellátás |
|---|---|
| BCK | GPIO 15, C3-on GPIO 4 (`i2s.bck`) |
| LRCK (WS) | GPIO 17, C3-on GPIO 6 (`i2s.lrck`) |
| DIN | GPIO 16, C3-on GPIO 5 (`i2s.din`) |
| SCK | GND |
| FMT | GND (I2S formátum) |
| XSMT | 3,3 V (nincs némítás) |
| VIN | 3,3 V (vagy a modul leírása szerint) |
| GND | GND |

### OLED debug kijelző (csak a `dev` build)

Egy 1.3"-os, 128×64-es SH1106 I2C OLED gép nélkül mutatja az állapotot. A `prod` buildbe nem kerül bele.

| OLED | ESP32-S3 |
|---|---|
| GND | GND |
| VCC | 3,3 V |
| SCL | GPIO 18 (`oled.scl`) |
| SDA | GPIO 8 (`oled.sda`) |

A BOOT gomb lépteti az oldalakat (1 → 2 → 3 → 1):

1. **Áttekintés:** eszköznév és WiFi-jelerősség, IP és stream-állapot (`WS:OK`, `WS:..` kapcsolódik, `WS:E3` 3 hiba után újrapróbál, `WS:--` nincs WiFi), bitráta, mintavétel és puffer, bal/jobb szintcsík, `SIGNAL`/`SILENCE`/`NO DATA`, elveszett csomagok és uptime.
2. **Hang:** mintavétel kHz-ben és spektrum 100 Hz-től 16 kHz-ig.
3. **Részletek:** hibaszámlálók, az utolsó csomag kora, szabad memória, uptime, build dátuma.

Ha nincs kijelző bekötve, a napló egyszer kiírja: `[oled] no display at 0x3C ...`, és minden más ugyanúgy megy.

A tűk a `config.json`-ban átállíthatók (0..48). Ne használj olyan GPIO-t, amelyet a panel a flash-hez, a PSRAM-hoz vagy az USB-hez használ: ellenőrizd a panel (RYMCU ESP32-S3-DevKitC-1) kiosztását.

ESP32-C3-on az I2S-hez csak a 0..10, a 20 és a 21 használható, a többi a flash-é és az USB-é. Ha a beállításban más tű van (például egy S3-hoz írt `config.json`-ból), a firmware mindhárom helyett a C3 alapértékét használja, és `error` eseményt küld a szervernek.

## 3. Szerveroldali előfeltételek

1. Az admin felületen, az **Eszközök** fülön vedd fel az eszközt az ESP32 IP-címével, és másold ki a token értékét (csak egyszer látszik).
2. A hangszóró IP-címe **egyezzen** a felvett IP-vel, különben a szerver HTTP 403-mal elutasít.
3. A szerver 8766-os TCP-portja legyen elérhető az eszköz hálózatából, a segítségkéréshez a 8767-es UDP-port is.
4. A hálózati beállításhoz és frissítéshez a szerveren legyen közös kulcs (`enroll_key`, legalább 16 karakter), és a hangszóró kapja meg a `kulcs` paranccsal (4. pont).

## 4. Beállítás

A hangszóró a beállítását két független másolatban tárolja (NVS és LittleFS), ellenőrző összeggel. Ha az egyik elvész vagy megsérül, a következő induláskor a másikból pótolja. A beállítás három úton írható át:

| Honnan | Mit | Mikor végleges |
|---|---|---|
| hálózatról, az admin felületről | hosztnév, WiFi és tartalék WiFi, IP, szervercím, token | ha 3 percen belül eléri vele a szervert; különben visszaáll a régi |
| USB-s paranccsal | WiFi és tartalék WiFi, IP, szervercím, közös kulcs | azonnal |
| a `data/config.json` feltöltésével (`uploadfs`) | az alábbi táblázat mezői | a következő induláskor, ha a fájl tartalma megváltozott |

### USB-s parancsok

Soros monitorból (115200 baud), a `prod` buildben is. Amit gépelsz, az nem látszik. Jelszót, tokent és kulcsot egyik parancs sem ír ki.

| Parancs | Mit csinál |
|---|---|
| `allapot` | kiírja az azonosítót, a beállítást és a kapcsolat állapotát |
| `kulcs <enroll_key>` | a szerver közös kulcsa; a hangszóró csak a belőle képzett saját kulcsát tárolja |
| `wifi <név> <jelszó>` | WiFi; a szóközös név idézőjelben: `wifi "Iskola 2" jelszo` |
| `wifi2 <név> <jelszó>`, `wifi2 torol` | tartalék WiFi, illetve a törlése |
| `ip <cím> <maszk> <átjáró> <dns>`, `ip dhcp` | fix cím, illetve a hálózattól kért cím |
| `szerver <cím> [port]` | a szerver címe |
| `torol nvs`, `torol fajl` | az egyik beállításmásolat törlése (csak próbához) |
| `ujraindit` | újraindítás |

Kulcs nélkül a hang és a mérés működik, de hálózatról sem beállítást, sem frissítést nem fogad el.

### `data/config.json`

```
copy data\config.example.json data\config.json     (Windows)
cp data/config.example.json data/config.json       (Linux/macOS)
```

Töltsd ki a `data/config.json`-t. **Titkot tartalmaz (WiFi jelszó, token), ezért a git figyelmen kívül hagyja; ne oszd meg.**

A firmware csak a mezők típusát ellenőrzi. A hiányzó, üres vagy hibás típusú mezőnél az addigi érték marad, hibás JSON esetén az egész fájl hatástalan (`DeviceConfig::importFile`).

**Működő hangszóróra ne futtass `uploadfs`-t:** letörli az egyik beállításmásolatot, és a gépeden lévő fájl régi értékei (a token is) felülírhatják a hálózatról kapottakat.

Az alapértékek az `include/config_defaults.h`-ban vannak:

| Mező | Jelentés | Alapérték | Elvárt érték |
|---|---|---|---|
| `device.name` | Eszköz neve (az OLED-en látszik) | `Hangszoro` | 1..64 karakter, nincs vezérlőkarakter |
| `device.hostname` | Hosztnév a hálózaton (DHCP/router) | `hangszoro` | 1..32 betű, szám vagy `-`, nem kezdődhet/végződhet `-`-val |
| `wifi.ssid` | WiFi neve (csak 2,4 GHz) | (üres) | 1..32 bájt |
| `wifi.password` | WiFi jelszó | (üres) | legfeljebb 63 bájt |
| `net.ip` | Statikus IP (egyezzen az admin felületen felvettel) | (üres) | érvényes IPv4, vagy üres: DHCP |
| `net.mask` | Alhálózati maszk | (üres) | érvényes maszk |
| `net.gateway` | Átjáró | (üres) | érvényes IPv4, azonos alhálózat mint `net.ip` |
| `net.dns` | DNS | (üres) | érvényes IPv4 |
| `endpoint.host` | Szerver IP vagy hosztnév | `192.168.1.10` | 1..253 karakter, nincs szóköz vagy vezérlőkarakter |
| `endpoint.port` | Szerver port | `8766` | 1..65535 |
| `endpoint.path` | Stream útvonal | `/api/mixer/stream` | `/`-lel kezdődik, nincs szóköz |
| `endpoint.token` | Bearer token | (üres) | nincs szóköz vagy vezérlőkarakter |
| `i2s.bck` | BCK GPIO | `15` (C3: `4`) | 0..48 (C3: 0..10, 20, 21) |
| `i2s.lrck` | LRCK GPIO | `17` (C3: `6`) | mint a `bck` |
| `i2s.din` | DIN GPIO | `16` (C3: `5`) | mint a `bck`, a három tű páronként különböző |
| `i2s.lsbJustified` | Balra igazított adat a Philips I2S helyett | `true` | `true` vagy `false` |
| `oled.sda` | OLED SDA GPIO (csak `dev` build) | `8` | 0..48 |
| `oled.scl` | OLED SCL GPIO (csak `dev` build) | `18` | 0..48, különbözik az `oled.sda`-tól, és egyik sem I2S tű |

A szerver címe IP-cím vagy hosztnév lehet. Az IP-cím a jobb: segítségkéréskor a hangszóró csak azt tudja közvetlenül megszólítani, hosztnévnél csak üzenetszórást küld.

A puffer mérete nem állítható: 32 KB (kb. 2 s hang), a lejátszás 6 KB (kb. 0,4 s) után indul. A `buffer` szekciót csak a `setup.py` várja el, a firmware nem olvassa.

## 5. Fordítás és feltöltés

Öt build van:

| Env | Soros napló | Mire való |
|---|---|---|
| `dev` | bekapcsolva (115200 baud) | fejlesztés, hibakeresés, OLED kijelző |
| `prod` | kikapcsolva: a naplóhívások kiesnek a fordításból, csak az USB-s parancsokra válaszol | kihelyezett eszköz |
| `hibas` | mint a `prod` | szándékosan rossz verzió a visszaállás próbájához (7. pont), kábellel ne töltsd fel |
| `c3` | mint a `prod` | éles build ESP32-C3-ra, lásd lent |
| `dactest` | bekapcsolva | DAC teszt, lásd lent |

```
pio run -e dev -t upload      # firmware fordítása és feltöltése
pio device monitor -e dev     # soros napló, 115200 baud
pio run -e dev -t uploadfs    # csak új hangszóróra: data/config.json feltöltése (LittleFS)
```

Éles eszközre ugyanez `-e prod`-dal. A `-e` nélküli `pio run` a `dev` buildet fordítja (`default_envs`).

- **Régebbi firmware-ről** elég az `upload`: a hangszóró az első induláskor átveszi a rajta lévő `config.json`-t. Utána add meg a kulcsot (`kulcs`).
- **Új panelre** az `upload` után add ki a `wifi` és a `kulcs` parancsot (DHCP nélkül az `ip`-t is). Ezután segítséget kér, és az admin felületen jóváhagyva megkapja a többit. A másik út a kitöltött `config.json` és az `uploadfs`.

### ESP32-C3 (`c3`)

```
pio run -e c3 -t upload
```

Ugyanaz a kód fut rajta, mint az S3-on. Ami eltér:

- **Panel:** a build a saját USB-portos, legalább 4 MB flash-es panelekhez való (pl. Super Mini). Ha a panelen külön USB–soros chip van (pl. DevKitM-1), a `platformio.ini`-ben `board = esp32-c3-devkitm-1` kell, különben az USB-s parancsokra nem válaszol.
- **Csak kábellel frissíthető:** a szerver egyelőre kizárólag S3-as firmware-t fogad. Hálózati frissítést ne indíts rá: a letöltött S3-as fájlt elutasítja, és a régi verzió fut tovább.
- **Egy mag, nincs PSRAM:** a második mag terheltsége kimarad a mérésekből, és hálózat nélkül csak kb. 2 percnyi mérést tárol.
- **Az első fordítás sok helyet kér:** a PlatformIO ekkor tölti le a RISC-V fordítót (706 MB, kibontva 2,5 GB), és mindkettőből két példányt tart meg. Kb. 6,5 GB szabad hely kell azon a meghajtón, ahol a `.platformio` mappa van.

### DAC teszt (`dactest`)

Külön env, ami csak egy 441 Hz-es szinuszt játszik mindkét csatornán, a negyedére vett teljes skálán. Nincs benne WiFi, WebSocket, MP3 dekóder és OLED, ezért megmutatja, hogy a zúgás a streamből vagy a hardverből jön. A tűket ugyanabból a `data/config.json` i2s szekciójából veszi, mint a valódi firmware, ezért ha a `config.json` már fenn van a panelen (`uploadfs`), nem kell újra feltölteni: a firmware és a fájlrendszer külön partíció.

```
pio run -e dactest -t upload
pio device monitor -e dactest
```

A soros napló első sora kiírja a használt tűket (`BCK=.. LRCK=.. DIN=..`), utána 5 másodpercenként a kiírt minták számát: 44100 Hz-en kb. `220500 samples / 5000 ms` a helyes. Tiszta, állandó hangot kell hallanod. Ha ez is zúg, a hiba a bekötésben, a tápban vagy a DAC modulban van. Ha tiszta, akkor a stream vagy a dekóder okozza, és a normál `dev` build naplóját kell nézni. A normál firmware visszatöltéséhez töltsd fel újra a `dev` vagy a `prod` buildet.

A naplózás a `src/Log.h` makróin megy (`LOGF`, `LOGLN`, `LOG_BEGIN`). Új naplósort ezekkel írj, ne közvetlenül a `Serial`-lal, különben a prod buildben is megjelenik. A prod build a ROM bootloader induló üzeneteit nem tudja elnémítani (ezeket a chip írja ki).

A `setup.py` varázsló **Build** menüjében a **Build mód (dev/prod)** pontban választhatsz; az alapértelmezett a `dev`. A **Fordítás és feltöltés** és a **Soros monitor** a kiválasztott módot használja. A **Fordítás és feltöltés** `uploadfs`-t is futtat, ezért csak új hangszóróhoz használd.

Rögzített (pinelt) verziók a `platformio.ini`-ben: `pioarduino/platform-espressif32` `55.03.312` (Arduino-ESP32 3.3.12), `ESP8266Audio@2.4.1`, `ArduinoJson@7.4.3`, `WebSockets@2.7.3`, és csak a `dev` buildben `U8g2@2.36.18`.

## 6. Windows: nem ASCII karaktert tartalmazó útvonal

Ha a felhasználói profil vagy a projekt útvonala nem ASCII karaktert tartalmaz (pl. `Takács Dávid`), az alapértelmezett fordítás a linkelésnél hibával áll le, mert az `ld` nem tudja megnyitni a `firmware.map` fájlt.

Megoldás (bármelyik):

- Állítsd be a `PLATFORMIO_BUILD_DIR` környezeti változót egy ASCII mappára abban a shellben, ahol a `pio`-t futtatod, például PowerShellben: `$env:PLATFORMIO_BUILD_DIR='C:/pio_build'; pio run -e dev -t upload`.
- Vagy költöztesd a projektet ASCII útvonalra.

Gépspecifikus útvonalat ne írj a `platformio.ini`-be.

Két további Windows-os tudnivaló:

- PowerShellből fordíts: Git Bashből az ESP-IDF `MSys/Mingw is not supported` hibával leáll.
- Állítsd be a `PLATFORMIO_OFFLINE=1` környezeti változót is (`$env:PLATFORMIO_OFFLINE='1'`). Nélküle a platform fordítás közben a futó PlatformIO-t próbálja frissíteni, és `Failed to install Python dependencies into penv` hibával megállhat.

## 7. Frissítés hálózatról

Az első feltöltéshez kábel kell, utána a hangszóró az admin felületről is frissíthető, ha van kulcsa.

1. Add ki az új verziót (9. pont): azonos verziót a szerver nem ajánl fel.
2. Töltsd le a GitHub **Releases** oldaláról a `hangszoro-<verzió>-esp32s3.bin` fájlt, és töltsd fel az admin felületen. Legfeljebb 3 342 336 bájt lehet, ekkora egy programpartíció.
3. Indítsd el a frissítést egyetlen hangszórón, és csak akkor a többin, ha ott bevált.

A hangszóró a másik programpartícióra tölti le az új verziót, ellenőrzi a méretét és az SHA-256 összegét, majd újraindul. Ha letöltés közben megszólal a hang, megszakítja, és a régi verzió fut tovább.

Az új verzió 3 percet kap, hogy elérje a szervert. Ha ez nem sikerül, vagy közben újraindul, visszaáll az előző. Ezt a `hibas` builddel lehet kipróbálni: elindul, de szándékosan nem jelentkezik a szervernél. A frissítés a beállításhoz nem nyúl.

## 8. Soros napló és hibaelhárítás

Normál indulás (`dev` build; a `prod` build nem ír naplót), nagyjából ebben a sorrendben: `[boot] hangszoro`, `[oled] ...`, `[net] connecting to '<WiFi neve>'`, `[net] connected, ip ...`, `[ws] connecting to <szerver>:8766/...`, `[ws] connected`, `[ws] {"codec":"mp3",...}`, `[mix] status: - -> IDLE`.

| Napló / tünet | Jelentés, teendő |
|---|---|
| `[net] no Wi-Fi settings, use the 'wifi' command` | Nincs WiFi beállítva: add meg a `wifi` paranccsal. |
| `[net] no WiFi (status=..)`, `[net] link lost` | A WiFi nem csatlakozik vagy megszakadt. Ellenőrizd a nevét, a jelszót és a térerőt; csak 2,4 GHz-en működik. 20 mp után a tartalék WiFit próbálja, ha van. |
| `[net] invalid static IP settings, using DHCP` | Hibás IP vagy maszk: javítsd az `ip` paranccsal. |
| `[ws] rejected: ...` | A szerver HTTP 403-mal elutasította: hibás, lejárt vagy cserélt token, az eszköz IP-je nem egyezik a felvettel, vagy az eszköz le van tiltva az admin felületen. |
| Ismétlődő `[ws] disconnected (attempt N) ...` | Hálózati vagy szerverhiba. 2 mp-enként újrapróbálja, elutasítás után 30 mp-enként. Ellenőrizd a szerver címét, a portot, az útvonalat. |
| `[ws] no data for 5 s, reconnecting` | A mixer folyamatosan küld adatot (csend alatt is); 5 s hallgatás néma kapcsolatvesztésnek számít, ezért újracsatlakozik. Ha gyakori, nézd a WiFi minőségét és a szervert. |
| `[ws] buffer overflow, flushing` | A puffer megtelt, az eszköz kiüríti és újrakezdi. Ha gyakori, ellenőrizd a hálózatot. |
| `[mp3] underrun, rebuffering` | Lejátszás közben kifogyott a puffer, újratölti. Ha gyakori, akadozik a hálózat vagy a szerver. |
| `[mp3] begin failed`, `[mem] ring buffer alloc failed`, `[boot] task start failed` | Kevés a memória, vagy az I2S nem indult: ellenőrizd a tűket (nem lehetnek foglalt GPIO-k). |
| `[mix] status: .. -> ..` | A mixer állapota: `IDLE` csend, `MUSIC` zene, `MIC` mikrofon, `BELL` csengő. |
| `[device] telemetry status N` | Megváltozott a mérésküldés eredménye. 200: rendben. 401, 403: elutasítva, 60 mp múlva újra. 0 vagy negatív: a szerver nem érhető el. |
| `[device] asking for help` | Segítséget kér: az admin felületen, az **Eszközök** fülön hagyható jóvá. |
| `[device] restart: ...` | Szándékos újraindulás: új beállítás próbája, visszaállás, frissítés vagy USB-s parancs. |
| `allapot`: „a titkosítás önellenőrzése nem sikerült” | Hálózatról semmit nem fogad el, a hang működik. Fordítsd és töltsd fel újra. |
| Elveszett vagy hibás csomagok | Az OLED 3. oldalán (`lost`, `bad`) és a szerver méréseiben látszanak. |
| Nincs hang, de a napló rendben | Ellenőrizd a PCM5102A bekötést (SCK, FMT, XSMT) és a tápot. |

## 9. Tesztek és kiadás

### Tesztek

```
pip install -r requirements-dev.txt
pio test -e native             # a firmware összes modulja, a gépen futtatva
python -m pytest test/python   # setup.py, a kiadás szabályai, a beállítások egyezése
```

Hangszóró nem kell hozzájuk, de g++ igen (Windowson MSYS2: `C:\msys64\ucrt64`). A `test/test_*` mappák a valódi `src/*.cpp` fájlokat fordítják le, az ESP32-es könyvtárakat a `test/fakes` utánozza. Az óra is virtuális, ezért a 3 perces próbaidő tesztje is azonnal lefut. Amit így nem lehet ellenőrizni: a valódi hang, a rádió, az időzítés és a memóriaigény.

### Kiadás

A GitHub Actions (`.github/workflows/ci.yml`) minden pushnál a `v2` és a `main` ágon, és minden pull requestnél lefuttatja a teszteket, és lefordítja mind az öt buildet. Ha minden zöld, és az `include/version.h` új verziót ad meg, a `v2` és a `main` ágon elkészül a kiadás (`v1.2.3` tag) két fájllal:

| Fájl | Build | Mire |
|---|---|---|
| `hangszoro-<verzió>-esp32s3.bin` | `prod` | hálózati frissítés az admin felületről (7. pont) |
| `hangszoro-<verzió>-esp32c3.bin` | `c3` | csak kábellel |

Új kiadás: írd át a verziót az `include/version.h`-ban, és pushold.

Egy verziószám egyetlen firmware-t jelent (`scripts/release.py`):

- Kiadott verzió nem adható ki még egyszer. Ha csak a leírás vagy a tesztek változtak, a futás zöld, de nem készül új kiadás.
- Ha a firmware változott (`src`, `include`, `lib`, `platformio.ini`), de a verziószám már foglalt, a futás hibával megáll, és semmit nem fordít le.
- Kiadottnál régebbi verziószám sem használható.
- A kiadott fájl ugyanaz, amit a futás lefordított és ellenőrzött: a chip, a méret, az ellenőrző összeg és a beleírt verzió is egyezik.

A `.bin` csak a program: új panelre, amelyen még nem volt firmware, a forrásból töltsd fel (`pio run -e prod -t upload`, 5. pont).
