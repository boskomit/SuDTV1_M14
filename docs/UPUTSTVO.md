# M14 — Uputstvo za instalaciju, pokretanje i odbranu

M14 je IPTV risiver za Android TV: biranje kanala, EPG, tastatura/zvuk, **premotavanje unazad u koracima od 30 s**, **izbor kvaliteta (High/Low)**,
indikator zakašnjenja i „Go Live“. Postoje dva servera (RTSP/MPEG-TS streaming i REST metapodaci) i Android aplikacija.
Sve je pisano po odobrenoj specifikaciji (`specification/`), a stvarno stanje i dokazi su u `evidence/`.

## 1. Šta je šta (da možeš da objasniš)

```
 Viewer (tastatura)
      │
 Android TV emulator ──────────────────────────────────────────────┐
   LiveActivity (Kotlin, TvView)  ── TIF ──►  IptvTvInputService/Session (Kotlin)
        │ prikazuje stanje                         │ JNI (jlong handle)
        ▼                                          ▼
   TV Provider (kanali, EPG)             C++ jezgro (Receiver): kontroler stanja, metapodaci+keš (SQLite),
                                         sat/anchor, PAT/PMT parser, GStreamer adapter (rtspsrc→depay→tee→…)
                                                   │            │
                                  REST JSON (libcurl)│            │RTSP 1.0 (TCP) + RTP/MP2T (UDP)
                                                   ▼            ▼
   Head-end (Linux):  Python/FastAPI (:8080)   C++ streaming server (:8556, GStreamer RTSP) + anchor/clock (:8081 loopback)
```
- **Tri puta, tri protokola:** metapodaci = REST/JSON, kontrola = RTSP 1.0, medij = MPEG-TS preko RTP/UDP. Ništa od toga nije zamenjeno HLS-om.
- **Rewind je server-side seek:** svaki potvrđeni rewind/kvalitet/Go Live pravi *novi RTSP resurs i sesiju*
  (`/v1/play/{servis}/{kvalitet}/{requestId}/live` ili `.../at/{targetUs}`); server nalazi prethodni IDR u indeksu i šalje odatle.
- **Pozicija koju prikazujemo je izmerena, ne pretpostavljena:** C++ jezgro samo čita PES PTS iz *primljenog* TS-a i vezuje ga za „anchor“ koji server objavi
  (prvi stvarno poslati IDR). Zato se procena poklapa sa tajmkodom ugrađenim u sliku (0 ms u testu).
- **Uspeh = stvarno prikazan kadar**, nikad prihvaćena komanda. Zastarele povratne informacije se ignorišu preko „generacija“.
- **Simulirani „live“:** deo `config/broadcast.json` (2 servisa, ciklična lista emisija); istorija = sve od starta servera.

## 2. Instalacija

Potrebno je računalo s Ubuntuom ili Fedorom 45, oko 2 GB za host dio i oko 15 GB za Android SDK, NDK, emulator i GStreamer Android SDK. Na Fedori je potreban FFmpeg iz RPM Fusion Free. Vidi [pripremu hosta](RUNBOOK.md) i [provjeru KVM-a](ANDROID.md).

```bash
git clone https://github.com/boskomit/SuDTV1_M14.git && cd SuDTV1_M14
scripts/install.sh --ubuntu all          # Ubuntu 24.04
# scripts/install.sh --fedora all        # Fedora 45
```
Opcije: `--yes` (bez pitanja), `--skip-system-packages`, `--full-media` (puno trajanje umjesto kratkog demo seta), `--dry-run` (samo ispisuje korake).
**Ne stavljaj projekat u putanju sa razmacima** ako gradiš ručno; `build_android.sh` to zaobilazi kopiranjem u `~/.m14-build`.

## 3. Pokretanje demonstracije

```bash
scripts/run_demo.sh --ubuntu            # Ubuntu 24.04
# scripts/run_demo.sh --fedora          # Fedora 45
```
Šta se dešava: pokreće se `scripts/run_head_end.sh media` (jedna konfiguracija sa instancom/epohom, provera asseta, RTSP :8556, REST :8080),
emulator `Television_1080p`, instalira se APK, dodaje se UDP redirekcija (`adb emu redir add udp:5000:5000` i `5001`), startuje aplikacija.
**Sačekaj ~40 s od starta head-enda pre prvog rewinda** (istorija mora da postoji). Računar mora ostati budan (skripta koristi `systemd-inhibit`).

Samo serveri (bez Androida): `scripts/run_head_end.sh media`, pa npr. `curl localhost:8080/v1/services`, `curl localhost:8080/v1/clock`.

## 3a. Sopstveni videi (uvoz iz foldera)

Umesto sintetičkih programa možeš da emituješ sopstvene klipove (npr. highlights utakmice).

```bash
# 1. stavi video fajlove (.mp4/.mkv/.mov/...) u folder, npr. "../test streams" (samo glavni folder, bez podfoldera)
# 2. uvoz: pravi 720p (High) i 360p (Low) u MPEG-TS, H.264/AAC, ključni kadar svake sekunde, indeks, sha256
scripts/use_my_videos.sh "../test streams"
# 3. zaustavi prethodni demo s Ctrl+C, pa pokreni demo nad svojim videima
M14_MEDIA=media-user scripts/run_demo.sh
```

- Raspored po kanalima: fajlovi (po abecedi) se naizmenično dele na dva kanala. Za svoj raspored napravi
  `lineup.json` u folderu: `{"services":[{"name":"Sport","files":["a.mp4"]},{"name":"Priroda","files":["b.mp4","c.mp4"]}]}`.
- Oba kvaliteta nastaju iz istog izvora, pa su im trajanja ista (NFR-15). Trajanje programa je ceo broj sekundi izvornog fajla.
- Uvoz traje oko 1/4 trajanja materijala (kodiranje u oba kvaliteta). Izlaz je u `media-user/` (van gita, otprilike 1,4× veličine izvora).
- Video se standardno priprema bez tajmkoda i barkoda. Za mjerenja koristi opciju
  `--test-markers` u `media-tools/prepare_media.py`.
- Izvorni fajl bez zvuka dobija tišinu da PID raspored ostane po ugovoru.

## 4. Upravljanje (FR-04.05)

| Taster | Radnja |
|---|---|
| Up / Down | sledeći / prethodni kanal (kružno) |
| cifre + Enter | direktan unos broja kanala (pogrešan broj se ćutke ignoriše) |
| Backspace | otvori izbor premotavanja (prvi put 30 s, svaki sledeći +30 s) |
| u izboru: Left / Right | +30 s / −30 s; **Enter** potvrđuje, **Esc** otkazuje (sam izbor ne pomera reprodukciju) |
| Q | izbor kvaliteta (High/Low); isti kvalitet = ništa |
| Space | Go Live (samo u normalnom prikazu) |
| G / L / I | trenutne emisije na svim kanalima / lista kanala / info o kanalu, kašnjenju i kvalitetu |
| Left / Right (normalno) | jačina −/+ ; **M** mute |
| Esc | zatvara dijalog/info |

Tipka I prikazuje `LIVE` ili `-HH:MM:SS` (kašnjenje) i trenutni kvalitet. Jačina zvuka se kratko prikazuje nakon promjene.

## 5. Predlog scenarija za odbranu (≈ 8 min)

1. Pokaži arhitekturu (dijagram gore / `handoff/ARCHITECTURE_AS_BUILT.md`) i tri protokola.
2. `scripts/run_demo.sh` → aplikacija sama startuje prvi servis (FR-02.08), info traka 3 s.
3. Up/Down, `2`+Enter, lista (L), vodič (G) s trenutnim emisijama po kanalima.
4. Backspace, Left, Enter → rewind 60 s; pritisni I za prikaz kašnjenja; ponovo Backspace/Enter (relativno na *trenutnu* poziciju).
5. Q → Low u rewind-u (ostaje istorijska pozicija); Space → Go Live (zadržan kvalitet).
6. Greška: u drugom terminalu `kill $(pgrep -x m14_streamd)` → poruka o gubitku medija za ≤5 s, Space/Up ostaju dostupni; pokreni head-end ponovo i pokaži oporavak.
7. Dokazi: `evidence/results.csv`, `evidence/TC-I04-host/` (tajmkod), `evidence/latency-android/`, `evidence/TC-A09-android/`, `evidence/TC-A10-android/`.

## 6. Testovi (kako ponoviti dokaze)

```bash
ctest --test-dir build/native --output-on-failure        # 7 C++ testova (timeline, PSI parser, kontroler, metapodaci, PSI worker, platforma)
ctest --test-dir build/streaming                         # indeks asseta
(cd servers/metadata && .venv/bin/python -m pytest -q tests)   # REST ugovor
# host end-to-end sa pravim serverima (drugi terminal: M14_META_PORT/… isto kao u scripts/run_head_end.sh):
python3 media-tools/prepare_media.py --scale 0.25 --test-markers --out run/verification-media
M14_RTSP_BASE=rtsp://127.0.0.1:8556 scripts/run_head_end.sh run/verification-media   # sačekaj 45 s
build/native/host_player 127.0.0.1                       # zap, rewind, kvalitet, Go Live, null surface
build/native/host_timecode run/broadcast.run.json 127.0.0.1   # pozicija vs nezavisni tajmkod (TC-I04)
build/native/host_avsync 127.0.0.1                       # A/V sinhronizacija (TC-A10, NFR-14)
python3 scripts/rtsp_probe.py 127.0.0.1 8556 8081 /tmp/rtsp.txt  # RTSP statusi i SDP
python3 scripts/psi_verify.py 127.0.0.1 8556 8081 /tmp/psi   # naš parser vs ffprobe na primljenom TS-u
# Android (emulator + APK pokrenuti, head-end sa 10.0.2.2 bazom):
python3 scripts/measure_latency.py out.json 20           # latencija, 5 serija × 20
python3 scripts/stress_ops.py out.json 100               # 100 mešovitih/preklapajućih operacija
python3 scripts/continuity.py out.json 30 30             # 30 min kontinuiteta
python3 scripts/fault_tests.py out.json                  # fault injection (host, alternativni portovi)
scripts/verify_clean_build.sh                            # build iz čistog klona
```
Rezultati i ograničenja: `evidence/STATUS.md` i `evidence/results.csv` (ne tvrdimo ništa što nije izmereno).

## 7. Česti problemi

| Simptom | Uzrok / rešenje |
|---|---|
| Crn ekran u `adb screencap` | TvView koristi *secure* surface; slika se vidi samo u prozoru emulatora (HUD se hvata) |
| Aplikacija nema slike, log pokazuje RTSP timeout | UDP redirekcija: `adb emu redir add udp:5000:5000` i `...5001` posle svakog starta emulatora |
| Server neće da startuje RTSP | port 8554 zauzima emulator; mi koristimo **8556** |
| Posle uspavljivanja računara sve „pukne“ | suspend prekida vremensku liniju i emulator; koristi `run_demo.sh` (blokira suspend) i restartuj emulator |
| `Rewind` ne radi odmah posle starta | nema istorije; sačekaj 40 s |
| Katalog prazan/„Service list unavailable“ | head-end nije podignut ili `Settings.DEFAULT_METADATA` (`10.0.2.2:8080`) nije dostupan; Enter u aplikaciji = retry |
| ndk-build javlja greške oko putanje | razmaci u putanji; koristi `scripts/build_android.sh` |

## 8. Pitanja koja mogu da padnu na odbrani (kratki odgovori)

- *Zašto RTSP + server-side seek, a ne HLS?* Zahtev specifikacije (OQ-42/TR): upravljani IPTV, MPEG-TS preko RTP-a; server razrešava poziciju na zajedničkoj vremenskoj liniji.
- *Kako znate da je prikazana tačna pozicija?* U sliku je ugrađen binarni tajmkod (broj kadra + indeks emisije); test čita piksele u trenutku prikazivanja i poredi sa procenom: 0 ms (`evidence/TC-I04-host`).
- *Šta je „anchor“?* Read-only zapis servera: traženi/efektivni/stvarni početak i PTS prvog poslatog video PES-a; prijemnik ga proverava protiv PTS-a koji je sam pročitao iz TS-a.
- *Ko je vlasnik parsiranja PAT/PMT?* Naš C++ kod (`receiver/native/core/src/psi.cpp`), sa CRC32, višesekcijskim PAT-om, kontinuitetom; poredi se sa `ffprobe` na primljenom toku.
- *Kako se izbegava zastareli rezultat?* Svaka operacija ima generaciju; kasni događaji stare generacije se ignorišu; `requestId` nosi ID instance (restart servera menja instancu).
- *Šta nije urađeno / ograničenja?* Vidi `evidence/STATUS.md` (pcap, provera zvuka, deo UI testova, API 36 slika emulatora, softverski dekoderi).
