# PID-nivåregulering av vanntank

**Fra teori til demonstrasjon** – semesterprosjekt i Reguleringsteknikk, Fagskolen Rogaland, 2026–2027

**Gruppe:** Erling Severin Vågen, Benjamin Eidet og Ole Eidet

Prosjektet er en **fysisk demonstrasjon** (alternativ 1 i oppgaven): en ESP32 holder vannstanden i en tank på et ønsket nivå ved hjelp av en PID-regulator. Programmet lar oss slå P-, I- og D-leddet av og på hver for seg, slik at effekten av hvert ledd kan vises og dokumenteres. Det er ikke brukt simulering.

## Innhold

- [Sammendrag](#sammendrag)
- [Teori](#teori)
- [Maskinvare](#maskinvare)
- [Programvare](#programvare)
- [Metodikk – slik fungerer demonstrasjonen](#metodikk)
- [Resultater](#resultater)
- [Refleksjon](#refleksjon)
- [Filstruktur](#filstruktur)
- [Feilsøking](#feilsøking)
- [Referanser](#referanser)

---

## Sammendrag

En avstandssensor (VL53L4CD) måler hvor langt det er ned til vannflaten. ESP32 regner om til nivå, sammenligner med settpunktet og beregner hvor mye pumpa skal gå (0–100 %). Pumpa fyller tanken. Nivået synker igjen gjennom et strupt utløp.

```mermaid
flowchart LR
    SP([Settpunkt]) --> SUM((Σ))
    SUM -- "feil e" --> PID["PID-regulator<br/>(ESP32)"]
    PID -- "0–100 %" --> TP["Tidsproporsjonal<br/>på/av, 2 s vindu"]
    TP --> MOS["MOSFET<br/>IRLZ44N"] --> PUMPE[Pumpe 12 V]
    PUMPE --> TANK["Tank med<br/>strupt utløp"]
    TANK -- nivå --> SENS["VL53L4CD<br/>avstandssensor"]
    SENS -- "målt nivå (−)" --> SUM
```

Det som gjør prosjektet egnet i undervisning:

| Funksjon | Hva den brukes til |
|---|---|
| `kp`, `ki`, `kd` kan settes hver for seg i Serial Monitor | Vise P, PI, PD og PID etter hverandre på samme tank |
| Automatisk tuning (reléforsøk, Ziegler–Nichols-type) | Finne startverdier uten å gjette |
| Måling av responstid ved endret settpunkt | Sammenligne tuningstiler med et tall |
| CSV-logging og Python-skript | Grafer og nøkkeltall (stigetid, oversving, innsvingingstid, stasjonært avvik) |

### Kom i gang (kortversjon)

1. Installer Arduino IDE, ESP32-støtte og biblioteket **STM32duino VL53L4CD** (se [Programvare](#programvare)).
2. Åpne `nivaaregulering/nivaaregulering.ino`, velg riktig kort og last opp.
3. Åpne Serial Monitor (115200 baud, linjeslutt *Newline*). Med **tom tank**: skriv `n`.
4. Skriv `s50` (settpunkt 50 mm), deretter `a` for automatisk tuning – eller `kp2`, `ki0.05`, `g` for manuell kjøring.

> **Sikkerhet:** Nettadapteren er 230 V og skal stå tørt, unna vann. Programmet har ingen automatisk nødstopp i vanlig drift (se [Refleksjon](#refleksjon)), så følg med under kjøring og hold utløpet åpent. `g` stopper pumpa.

---

## Teori

### Den lukkede reguleringssløyfen

| Symbol | Betydning | I vårt system |
|---|---|---|
| $r$ | settpunkt (ønsket verdi) | ønsket nivå i mm over tom tank |
| $y$ | prosessverdi (målt) | målt nivå i mm |
| $e = r - y$ | reguleringsavvik | hvor langt nivået er fra ønsket |
| $u$ | styresignal | pumpeeffekt 0–100 % |

Regulatoren leser $e$ og bestemmer $u$. Pumpa endrer nivået, sensoren måler det, og sløyfen er sluttet.

### P – proporsjonal: reagerer på nåværende avvik

$$u_P = K_p \cdot e$$

Jo større avvik, jo kraftigere pådrag. Større $K_p$ gir raskere respons og mindre avvik, men også mer oscillasjon. Hvis $K_p$ blir for stor, begynner sløyfen å svinge uavbrutt.

**Stasjonært avvik.** For å holde nivået konstant må pumpa levere akkurat det som renner ut: $u_{ss} > 0$. En ren P-regulator gir $u = K_p \cdot e$, så den kan bare levere dette pådraget hvis det finnes et avvik:

$$e_{ss} = \frac{u_{ss}}{K_p}$$

Større $K_p$ gir mindre avvik, men avviket forsvinner aldri. Dette er den første effekten vi viser i demonstrasjonen, og vi kan sjekke formelen mot målingene (verdien $u_{ss}$ finner vi som *bias* ved tuningen).

### I – integral: adresserer akkumulerte, vedvarende avvik

$$u_I = K_i \int_0^t e(\tau)\,d\tau = \frac{K_p}{T_i}\int_0^t e(\tau)\,d\tau$$

Integralet summerer avviket over tid. Så lenge det finnes et avvik, vokser integralet og endrer pådraget. Det stopper først når $e = 0$. Derfor fjerner I-leddet det stasjonære avviket: integralet «husker» pådraget som trengs for å holde nivået.

Bivirkninger: I-leddet reagerer sent, kan gi **oversving**, og kan gi **integrallagring (windup)**. Hvis pumpa står på 100 % i lang tid, vokser integralet langt over det som trengs, og må «tømmes» ved at nivået går over settpunktet.

### D – derivat: ser på endringstakten og forutser

$$u_D = K_d \cdot \frac{de}{dt} = K_p T_d \cdot \frac{de}{dt}$$

D-leddet reagerer på *hvor fort* nivået nærmer seg settpunktet og bremser før det er der. Det demper oversving og svingninger. D-leddet forsterker også **støy**: en liten, rask variasjon i målingen gir en stor derivert. I praksis må D filtreres, og det brukes sjelden hvis målingen er støyete eller prosessen er treg. En tank med strupt utløp er ganske treg, så vi forventer en moderat effekt av D.

### Summen: styresignalet

$$u(t) = K_p\,e(t) + K_i\int_0^t e(\tau)\,d\tau + K_d\,\frac{de(t)}{dt}$$

| Ledd | Ser på | Spørsmålet leddet stiller |
|---|---|---|
| P | nåtid | «Hvor langt unna er vi nå?» |
| I | fortid | «Hvor lenge og hvor mye har vi vært unna?» |
| D | framtid | «Hvor fort er vi på vei mot (eller bort fra) målet?» |

### Effekt av å øke hver parameter (tommelfingerregel)

| Parameter | Stigetid | Oversving | Innsvingingstid | Stasjonært avvik |
|---|---|---|---|---|
| $K_p$ ↑ | kortere | større | liten endring | mindre |
| $K_i$ ↑ | kortere | større | lengre | fjernes |
| $K_d$ ↑ | liten endring | mindre | kortere | ingen endring |

### Praktiske utfordringer

| Utfordring | Årsak | Hva vi gjør |
|---|---|---|
| Stasjonært avvik | P alene kan ikke holde pådraget uten avvik | Legge til I-ledd |
| Integrallagring og oversving | Integralet vokser mens pumpa er mettet | Integralet stoppes når utgangen er mettet i samme retning, og begrenses til 0–100 % |
| Støy i D | Derivasjon forsterker støy | Derivatet regnes på målingen (ikke feilen), lavpassfiltreres og tas bare én gang per pumpevindu |
| Ukjent tuning | Hver tank og pumpe er forskjellig | Manuell tuning trinn for trinn, og automatisk tuning |
| Ikke-lineær prosess | Utstrømmingen øker med nivået, så tankens oppførsel varierer med nivået | Tuningtabell med verdier for flere nivåer, interpolert mellom nivåene |
| Pumpa tåler ikke PWM | Se [Maskinvare](#maskinvare) | Tidsproporsjonal på/av-styring |

### Tuning

**Manuell metode (brukt i demonstrasjonen).** Start med bare P. Øk $K_p$ til responsen er rask uten å svinge for mye. Legg til I for å fjerne avviket. Legg til D om oversvinget er for stort. Hvert trinn dokumenteres.

**Ziegler–Nichols.** Metoden bygger på to størrelser: den kritiske forsterkningen $K_u$ (der sløyfen så vidt svinger jevnt) og svingeperioden $T_u$. Å drive en tank til ustabilitet er uønsket, så vi bruker i stedet **reléforsøket** til Åström og Hägglund: regulatoren byttes ut med en av/på-bryter med hysterese rundt nivået vi vil regulere. Systemet begynner da å svinge kontrollert, og vi leser av amplituden $a$ og perioden $T_u$:

$$K_u = \frac{4d}{\pi\sqrt{a^2-\varepsilon^2}}$$

der $d$ er halvt pådragsutslag (%), $a$ er amplituden (mm) og $\varepsilon$ er hysteresen (mm). Fra $K_u$ og $T_u$ regnes parameterne ut:

| Stil i programmet | Regel | $K_p$ | $T_i$ | $T_d$ |
|---|---|---|---|---|
| `r1` rolig | Tyreus–Luyben PI | $0{,}31\,K_u$ | $2{,}2\,T_u$ | – |
| `r2` rask (standard) | Ziegler–Nichols PI | $0{,}45\,K_u$ | $T_u/1{,}2$ | – |
| `r3` raskast | Ziegler–Nichols PID | $0{,}60\,K_u$ | $T_u/2$ | $T_u/8$ |

med $K_i = K_p/T_i$ og $K_d = K_p T_d$. Rask respons gir som regel mer oversving. Det er en avveining vi viser i resultatene.

---

## Maskinvare

| Del | Spesifikasjon | Rolle |
|---|---|---|
| ESP32-utviklingskort | 3,3 V logikk | Regulator og kommunikasjon |
| Avstandssensor | VL53L4CD, I²C | Måler avstand til vannflaten |
| Pumpe | Kjell VMA421, 5–12 V, 4,2 W, maks 240 l/t, IP68 | Fyller tanken |
| MOSFET | IRLZ44N (logikknivå, TO-220) | Bryter pumpestrømmen |
| Gatemotstand | 150 Ω | Begrenser strømmen inn i gaten |
| Pulldown | 10 kΩ gate → GND | Holder pumpa av mens ESP32 starter |
| Flyback-diode | 1N5819 eller 1N4007 | Tar imot spenningspiggen fra motoren når MOSFET-en slår av |
| Elektrolyttkondensator | 470 µF / 16 V | Jevner ut forsyningen |
| Nettadapter | 12 V / 1 A (12 W), kabelen delt og ført til koblingsbrett | Forsyning til pumpa |
| Tank | strupt utløp og reservoar, se tankdata under | Prosessen som reguleres |

**Tankdata** (fylles inn):

| Størrelse | Verdi |
|---|---|
| Tankvolum / grunnflate | |
| Sensorens høyde over tom tank (referanseavstand) | |
| Høyeste nivå som brukes | |
| Utløp (type og åpning) | |

### Kobling

| Fra | Til |
|---|---|
| ESP32 GPIO 18 | 150 Ω → MOSFET **gate** |
| MOSFET gate | 10 kΩ → GND |
| MOSFET **source** | GND |
| MOSFET **drain** | pumpe − og diodens anode |
| Pumpe + | +12 V |
| Diodens katode (stripe) | +12 V |
| 470 µF | over +12 V og GND (plussbenet mot +12 V) |
| Adapter − | GND (felles med ESP32 GND) |
| Sensor VIN / GND | ESP32 3V3 / GND |
| Sensor SDA / SCL | ESP32 GPIO 8 / GPIO 9 |

MOSFET-en brytes på «lavsiden»: den kobler pumpas minuspol til GND. ESP32 leverer bare en styrespenning til gaten og belastes nesten ikke.

![Oversikt over oppkoblingen på koblingsbrett](bilder/oppkobling_oversikt.jpg)

![Nærbilde av ESP32, MOSFET, motstander, diode og kondensator](bilder/oppkobling_naerbilde.jpg)

### Designvalg og observasjoner

- **Pumpa tåler ikke vanlig PWM.** Under testing gikk pumpa først ved full utgang (255 av 255) og stoppet ved 254. Det tyder på at pumpa har innebygd elektronikk som ikke tåler at spenningen hakkes (dette er en slutning fra testen, databladet oppgir det ikke). Løsningen er **tidsproporsjonal styring**: i hvert vindu på 2 s står pumpa på med full spenning i en andel av tiden som tilsvarer pådraget. 40 % betyr 0,8 s på og 1,2 s av. Snittflyten blir proporsjonal med pådraget.
- **Logikknivå-MOSFET.** ESP32 gir 3,3 V. Derfor IRLZ44N, som er åpen allerede ved lav gatespenning.
- **Spenning over pumpa.** Ved full drift målte vi 10–11 V over pumpa (adapter under last og kontaktmotstand i koblingsbrettet). Det er innenfor pumpas område og påvirker reguleringen lite, siden regulatoren virker på nivået og ikke på spenningen.
- **Pumpa fyller bare.** Nivået kan bare synke ved at vann renner ut gjennom utløpet. Regulatoren kan derfor aldri senke nivået raskere enn utløpet tillater.

---

## Programvare

**Installasjon**

1. Arduino IDE med ESP32-støtte (Arduino-ESP32, kjerne 3.x).
2. Bibliotek: **STM32duino VL53L4CD** (Verktøy → Administrer biblioteker).
3. Åpne `nivaaregulering/nivaaregulering.ino`, velg riktig ESP32-kort og port.
4. Har kortet innebygd USB (to USB-C-porter): sett *USB CDC On Boot* til *Enabled* for å se utskrift.
5. Sett *Erase All Flash Before Sketch Upload* til *Disabled*, ellers slettes lagret tuning ved hver opplasting.
6. Serial Monitor: **115200 baud**, linjeslutt **Newline**.

### Hvordan programmet fungerer

`loop()` gjør fire ting om og om igjen: håndterer kommandoer fra Serial Monitor, leser sensoren, styrer pumpa og passer på at sensoren lever.

| Del | Hva den gjør |
|---|---|
| **Sensor** | Én måling hvert 500 ms (200 ms måletid). Bare målinger med `range_status == 0` brukes. Medianen av de tre siste gyldige målingene fjerner enkeltavvik. Nivå = referanse − avstand. |
| **Sensorvern** | Henger I²C-bussen seg opp, sendes ni klokkepulser og en stoppbetingelse. Kommer det ingen data på 2 s, startes sensoren på nytt, og pumpa slås av mens det pågår. |
| **PID** | Beregnes én gang per pumpevindu ($\Delta t$ = 2 s). Parallellform med $K_p$ [%/mm], $K_i$ [%/(mm·s)], $K_d$ [%·s/mm]. |
| **D-leddet** | Regnes på målingen, ikke avviket (ingen spark ved endret settpunkt), og lavpassfiltreres: `dFilt = 0,7·dFilt + 0,3·ny`. |
| **Anti-windup** | Integreringen stopper når utgangen er mettet i samme retning som avviket. Integralet begrenses til 0–100 %. |
| **Pumpestyring** | Tidsproporsjonal på/av i 2 s vindu. Pulser kortere enn 200 ms samles opp til neste vindu, slik at små pådrag ikke går tapt. |

### Automatisk tuning

```mermaid
stateDiagram-v2
    [*] --> AV
    AV --> FYLL: a
    FYLL --> RELE1: nivå nådd settpunktet
    RELE1 --> RELE2: finner bias (pådraget som holder nivået)
    RELE2 --> AV: stabile svingninger gir Ku og Tu, PID starter
    FYLL --> AV: avbrutt
    RELE1 --> AV: avbrutt
    RELE2 --> AV: avbrutt
```

1. **FYLL:** pumpa går på 70 % til nivået når settpunktet.
2. **RELE1:** av/på rundt settpunktet (hysterese ±3 mm). Programmet måler snittpådraget som holder nivået (**bias**).
3. **RELE2:** reléet svinger symmetrisk rundt bias. Programmet måler perioden $T_u$ og amplituden, og regner ut $K_u$.
4. $K_p$, $K_i$, $K_d$ og bias lagres i en tabell (maks. 6 nivåer) i flashminnet. Mellom tuningnivåene interpoleres verdiene lineært. Integralet starter på bias slik at overgangen til PID blir myk.

Tuningen avbrytes automatisk ved: nivå over settpunktet + 40 mm, 6 min uten å nå settpunktet, 8 min uten svingninger, 25 min totalt, eller `g`/`a` fra brukeren.

### Kommandoer

| Kommando | Funksjon |
|---|---|
| `n` | Referanse = nåværende avstand (**tom tank**) |
| `t<mm>` | Referanse manuelt, f.eks. `t250` |
| `s<mm>` | Settpunkt (nivå i mm over tom tank), f.eks. `s50` |
| `g` | Start/stopp regulering |
| `o<pct>` / `o` | Manuell utgang 0–100 %, f.eks. `o40` / tilbake til PID |
| `kp<v>` `ki<v>` `kd<v>` | Manuell PID, f.eks. `kp2.5` (slår av automatiske verdier; `ki` nullstiller integralet) |
| `u` | Automatiske verdier fra tabellen av/på |
| `a` | Start/avbryt automatisk tuning ved nåværende settpunkt |
| `r1` `r2` `r3` | Tuningstil: rolig / rask / raskest (regner om tabellen) |
| `l` / `c` | Vis / slett tuningtabellen |
| `e` / `IMPORT …` | Skriv ut / gjenopprett en sikkerhetskopi av tabellen |
| `y<mm>` `f<pct>` | Hysterese og pådrag under tuning (standard 3 mm og 70 %) |
| `w<ms>` `m<ms>` | Pumpevindu (2000) og minste på-tid (200) |
| `p` | Serial Plotter-format av/på |
| `v` / `v1` / `v0` | CSV-logg av/på (brukes av `logg.py`) |
| `?` / `h` | Vis alle verdier / hjelp |

Referanse, settpunkt og tuningtabell lagres i flashminnet og ligger der etter strømbrudd. Reguleringen starter alltid **av**.

Hver statuslinje (hvert 2. sekund) viser modus, nivå, settpunkt, avvik, pådrag og integralverdi:
`[PID] niva  45.0 mm | settpunkt  50.0 | feil   5.0 | ut  52.3 % | I  40.1 | avstand 255 mm`

### Python-verktøy

```
pip install pyserial matplotlib
```

| Skript | Hva det gjør |
|---|---|
| `python/logg.py <navn> [port]` | Leser data fra ESP32 og lagrer `data/<navn>.csv`. Det du skriver i terminalen sendes som kommandoer. Lukk Serial Monitor først. |
| `python/plott.py data/a.csv data/b.csv …` | Tegner grafer i `grafer/`, regner ut nøkkeltall for det siste steget i settpunktet og skriver en markdown-tabell. |

CSV-kolonner: `tid_s, settpunkt_mm, niva_mm, utgang_pct, kp, ki, kd, modus` (modus: 0 av, 1 PID, 2 manuell, 3 autotuning).

Nøkkeltallene regnes på et glidende snitt over 5 målinger:

| Nøkkeltall | Definisjon |
|---|---|
| Stigetid | tid fra 10 % til 90 % av steget |
| Oversving | høyeste nivå utover settpunktet, i prosent av stegstørrelsen |
| Innsvingingstid | siste gang nivået var mer enn ±3 mm fra sluttverdien |
| Stasjonært avvik | settpunkt − sluttverdi (snitt av siste 30 s) |

---

## Metodikk

### Oppstart og kalibrering

1. Pumpa i reservoaret, sensoren montert rett over tanken og peker rett ned. Tanken er tom.
2. Last opp programmet og åpne Serial Monitor.
3. Skriv `n`. Programmet lagrer nå avstanden til tom tank som referanse (nivå 0).
4. **Åpen sløyfe-test:** skriv `s50`, `g`, deretter `o30`, `o50` og `o70`. Nivået skal stige, og vi ser omtrent hvor fort pumpa fyller ved ulike pådrag. Skriv `o` for å gå tilbake til PID, og `g` for å stoppe.

### Forsøksoppsett

For at forsøkene skal kunne sammenlignes bruker vi **samme start og samme steg hver gang**: først holde et lavt nivå (f.eks. 40 mm), deretter et steg til et høyere nivå (f.eks. 80 mm). Tilpass nivåene til tanken. Ett forsøk logges slik:

```
python python/logg.py p_kp2        (starter loggingen)
> kp2        (nå er du inne i programmet, hver linje sendes til ESP32)
> ki0
> kd0
> s40
> g          (vent til nivået har stabilisert seg ved 40 mm)
> s80        (steget – her starter responsen vi måler)
           (vent 2–3 minutter)
Ctrl+C       (stopper og lagrer data/p_kp2.csv)
```

Slå av regulering (`g`) mellom forsøkene og la nivået synke til startnivået, slik at hvert forsøk starter likt.

### Forsøksplan

| Forsøk | Innstilling | Hva vi forventer å se |
|---|---|---|
| **E1 – P** | `ki0`, `kd0`, tre verdier for `kp` (f.eks. 0,5×, 1× og 2× den tunede $K_p$) | Stasjonært avvik $e_{ss}=u_{ss}/K_p$. Høyere $K_p$ gir mindre avvik og raskere respons, men mer oscillasjon. |
| **E2 – PI** | Behold $K_p$ fra E1, `ki` i tre trinn | Avviket forsvinner. Høy $K_i$ gir oversving og oscillasjon. |
| **E3 – PID** | Behold $K_p$ og $K_i$, legg til `kd` i tre trinn | Mindre oversving og raskere innsvinging. For stor $K_d$ gir urolig pumpe og tregere respons på grunn av støy. |
| **E4 – Autotuning** | `s50`, `a`, deretter `r1`, `r2`, `r3` | Verdier for $K_u$, $T_u$, bias. Responstiden skrives ut ved nytt settpunkt (steg på 10 mm eller mer). |
| **E5 – Forstyrrelse** | Åpne utløpet mer, eller hell i en liten mengde vann, mens P, PI og PID holder nivået | PI og PID kommer tilbake til settpunktet. P alene stabiliserer seg på et nytt nivå med avvik. |

**Dokumentasjon:** Alle forsøk logges med `logg.py`, og `plott.py` lager graf og nøkkeltall. Vi noterer også hva vi ser og hører (pumpa som går hakkete, nivået som svinger osv.).

---

## Resultater

> **Fylles ut etter målingene.** Tabellene under har «forventet» fra teorien ferdig utfylt. Kolonnene med målte verdier skal fylles med egne data fra `plott.py`. Fjern denne merknaden når tabellene er ferdige. Grafene limes inn med `![beskrivelse](grafer/filnavn.png)`.

### Karakterisering av systemet

| Størrelse | Verdi |
|---|---|
| Fyllhastighet ved 30 % / 50 % / 70 % pådrag | |
| Laveste pådrag der nivået begynner å stige | |
| Støy i nivåmålingen (typisk variasjon i mm ved konstant nivå) | |

### Automatisk tuning (E4)

| Settpunkt [mm] | $K_u$ [%/mm] | $T_u$ [s] | Bias [%] | $K_p$ | $K_i$ | $K_d$ | Stil |
|---|---|---|---|---|---|---|---|
| | | | | | | | |

### P-regulering (E1)

Forventet: stasjonært avvik $e_{ss}=u_{ss}/K_p$, mindre avvik og mer oscillasjon for høyere $K_p$.

| Forsøk | $K_p$ | Stigetid [s] | Oversving [%] | Innsvingingstid [s] | Stasjonært avvik [mm] | Forventet avvik $u_{ss}/K_p$ [mm] |
|---|---|---|---|---|---|---|
| | | | | | | |

Graf: *(legg inn)*

Observasjoner:

### PI-regulering (E2)

Forventet: stasjonært avvik går mot 0. Høyere $K_i$ gir mer oversving.

| Forsøk | $K_p$ | $K_i$ | Stigetid [s] | Oversving [%] | Innsvingingstid [s] | Stasjonært avvik [mm] |
|---|---|---|---|---|---|---|
| | | | | | | |

Graf: *(legg inn)*

Observasjoner:

### PID-regulering (E3)

Forventet: D-leddet demper oversvinget. For høy $K_d$ gir en urolig pumpe.

| Forsøk | $K_p$ | $K_i$ | $K_d$ | Stigetid [s] | Oversving [%] | Innsvingingstid [s] | Stasjonært avvik [mm] |
|---|---|---|---|---|---|---|---|
| | | | | | | | |

Graf: *(legg inn)*

Observasjoner:

### Sammenligning P, PI og PID

Sammenligningsgrafen lages av `python python/plott.py data/p.csv data/pi.csv data/pid.csv` og ligger i `grafer/sammenlikning.png`.

Graf: *(legg inn)*

### Tuningstiler og forstyrrelse (E4 og E5)

| Stil | Responstid (90 %) [s] | Oversving [%] | Merknad |
|---|---|---|---|
| `r1` rolig | | | |
| `r2` rask | | | |
| `r3` raskest | | | |

Observasjoner fra forstyrrelsesforsøket:

---

## Refleksjon

> **Utkast – skriv om med egne ord og egne erfaringer.** Punktene under bygger på det som faktisk skjedde underveis i prosjektet, men refleksjonen skal være deres egen.

### Hva var faglig utfordrende?

- **Pumpa tåler ikke PWM.** Vi planla vanlig PWM, men pumpa gikk bare ved full utgang. Vi måtte bytte til tidsproporsjonal styring, og det gjør at PID-en bare kan oppdatere pådraget hvert 2. sekund. Det begrenser hvor rask regulatoren kan bli, særlig D-leddet.
- **Feilsøking av koblingen.** Første oppkobling oppførte seg feil, og pumpa gikk uten styresignal. Vi løste det ved å måle spenninger steg for steg og sammenligne koblingen med skjemaet.
- **Støy og sensor.** Avstandsmåling mot en vannflate gir variasjon. Vi brukte filtrering (median og lavpass) og forklarer valgene i teoridelen.
- **Å forstå integrallagring.** *[Legg til hva dere observerte.]*

### Hva fungerte?

- *[Hva fungerte godt? Hvilke forsøk ga tydeligst forskjell mellom P, I og D?]*

### Hva lærte vi?

- *[Hver gruppemedlem skriver 2–3 egne punkter her.]*

### Selvkritikk og forbedringspunkter

| Svakhet | Mulig forbedring |
|---|---|
| Pådraget oppdateres bare hvert 2. sekund, og pumpa går av/på i stedet for å gå jevnt | En børstemotorpumpe som tåler PWM, eller en regulert DC-forsyning, ville gitt jevn flyt og raskere sløyfe |
| Ingen automatisk nødstopp i vanlig drift (vi fjernet den bevisst for å kunne demonstrere uten avbrudd) | Flottørbryter ved maksnivå koblet i serie med pumpa, uavhengig av programmet |
| Tuningen gjelder nær nivåene den er gjort ved | Tune ved flere nivåer (tabellen støtter 6) |
| Sensoren kan gi dårligere refleksjon fra rent vann | Flottør med hvit overflate, eller trykksensor i bunnen |
| Utløpet er strupt, men flyten gjennom det er ikke målt | Måle utstrømming og bruke den som foroverkobling (feedforward) |
| Resultatene bygger på ett oppsett | Gjenta forsøkene og oppgi spredning |

---

## Filstruktur

```
pidOpggave/
├── README.md
├── nivaaregulering/
│   └── nivaaregulering.ino     ESP32-programmet (PID, autotuning, logging)
├── python/
│   ├── logg.py                 lagrer data fra ESP32 til CSV
│   └── plott.py                grafer og nøkkeltall fra CSV
├── data/                       loggfiler (CSV) fra forsøkene
├── grafer/                     grafer fra plott.py
├── bilder/                     bilder av oppkoblingen
└── docs/
    └── videomanus.md           manus og opptaksplan for videoen
```

---

## Feilsøking

| Symptom | Mulig årsak og tiltak |
|---|---|
| «Fant ikke sensoren» | SDA/SCL bytta, manglende 3V3 eller GND, eller en løs ledning |
| Ingenting skrives i Serial Monitor | Innebygd USB: sett *USB CDC On Boot* til *Enabled*. Sjekk baudrate 115200 |
| «Sett referanse først» | Skriv `n` (tom tank) eller `t<mm>` før `g` |
| Pumpa går ikke | Pådraget kan være 0 fordi nivået er over settpunktet. Sjekk `niva` i statuslinjen |
| Pumpa går uten styresignal | MOSFET-pinnene er byttet (rekkefølge fra venstre med tekstsiden mot deg: gate, drain, source), eller pumpe − går direkte til GND |
| Nivået ser galt ut | Feil referanse. Skriv `n` med tom tank |
| Nivået svinger | $K_p$ eller $K_i$ for høy. Reduser, eller kjør `a` på nytt |
| `logg.py` får ingen data | Lukk Serial Monitor. Referansen må være satt. Skriv `v1` manuelt |
| Tuning avbrytes | Se meldingen. Mulige årsaker: tanken tømmes ikke (utløp), pumpa er for svak (prøv `f100`) eller tanken er for liten for svingningene |

---

## Referanser

- Ziegler, J. G. og Nichols, N. B. (1942). *Optimum settings for automatic controllers.* Transactions of the ASME, 64.
- Åström, K. J. og Hägglund, T. (1984). *Automatic tuning of simple regulators with specifications on phase and amplitude margins.* Automatica, 20(5).
- Tyreus, B. D. og Luyben, W. L. (1992). *Tuning PI controllers for integrator/dead time processes.* Industrial & Engineering Chemistry Research, 31(11).
- STMicroelectronics: VL53L4CD (Time-of-Flight-sensor) og biblioteket *STM32duino VL53L4CD*.
- Kjell & Company: Væskepumpe 240 l/t (VMA421).
