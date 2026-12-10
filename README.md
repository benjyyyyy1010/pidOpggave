# PID-regulering av nivå i vanntank

Semesterprosjekt i reguleringsteknikk, Fagskolen Rogaland 2026–2027

**Gruppe:** Erling Severin Vågen, Benjamin Eidet og Ole Eidet

Vi har laget en fysisk modell der en ESP32 holder vannivået i en tank på et settpunkt med en PID-regulator. Målet var å kunne vise hva P-, I- og D-leddet gjør hver for seg, så vi har laget programmet slik at vi kan skru leddene av og på og endre verdiene mens det kjører. Vi har ikke brukt simulering, alt er gjort på den fysiske riggen.

## Video

*Videoen kommer her.*

<!-- Slik legger vi inn videoen: Issues → New issue → dra videoen inn i Write-boksen og vent til den er lastet opp.
     Kopier linken som dukker opp (https://github.com/user-attachments/assets/...) og lim den inn på linjen over,
     med en tom linje over og under, i stedet for "Videoen kommer her". Da kan den spilles rett i README. -->

## Innhold

- [Video](#video)
- [Kort om prosjektet](#kort-om-prosjektet)
- [Teori](#teori)
- [Utstyr og kobling](#utstyr-og-kobling)
- [Programmet](#programmet)
- [Metodikk](#metodikk)
- [Resultater](#resultater)
- [Refleksjon](#refleksjon)
- [Arbeidsfordeling](#arbeidsfordeling)
- [Filer i repoet](#filer-i-repoet)
- [Feilsøking](#feilsøking)
- [Kilder](#kilder)

---

## Kort om prosjektet

En avstandssensor (VL53L4CD) sitter over tanken og måler avstanden ned til vannet. ESP32 regner det om til nivå, sammenligner med settpunktet og bestemmer hvor mye pumpa skal gå (0–100 %). Pumpa henter vann fra et reservoar og fyller tanken, og vannet renner hele tiden ut igjen gjennom et strupet utløp. Det betyr at pumpa må jobbe hele tiden for å holde nivået.

```mermaid
flowchart LR
    SP([Settpunkt]) --> SUM((Σ))
    SUM -- "avvik e" --> PID["PID<br/>(ESP32)"]
    PID -- "0–100 %" --> MOS["MOSFET"] --> PUMPE[Pumpe 12 V]
    PUMPE --> TANK["Tank med<br/>strupt utløp"]
    TANK -- nivå --> SENS["Avstandssensor"]
    SENS -- "målt nivå" --> SUM
```

I prosjektbeskrivelsen skrev vi at vi skulle bruke Arduino eller Raspberry Pi og vanlig PWM på pumpa. Vi endte opp med en ESP32, og PWM fungerte ikke med pumpa vår (mer om det under [Utstyr og kobling](#utstyr-og-kobling)).

### Kom i gang

1. Installer Arduino IDE med ESP32-støtte og biblioteket **STM32duino VL53L4CD**.
2. Åpne `nivaaregulering/nivaaregulering.ino` og last opp til ESP32.
3. Åpne Serial Monitor (115200 baud, *Newline*). Når tanken er tom, skriv `n` for å sette nullpunktet.
4. Skriv `s50` for settpunkt 50 mm. Så enten `a` for automatisk tuning, eller f.eks. `kp2`, `ki0.05` og `g` for å kjøre med egne verdier.

> **Obs:** Strømadapteren er 230 V og må stå tørt. Programmet har ingen automatisk nødstopp, så noen må følge med når det kjører. `g` stopper pumpa.

---

## Teori

### Reguleringssløyfen

| Symbol | Hva det er | Hos oss |
|---|---|---|
| $r$ | settpunkt | nivået vi vil ha (mm) |
| $y$ | målt verdi | nivået sensoren måler (mm) |
| $e = r - y$ | avvik | hvor langt unna vi er |
| $u$ | pådrag | hvor mye pumpa går (0–100 %) |

Regulatoren ser på avviket og regner ut et pådrag. Pumpa endrer nivået, sensoren måler det nye nivået, og sånn går det rundt. Det er det som kalles en lukket sløyfe.

### P-leddet

$$u_P = K_p \cdot e$$

P-leddet ser bare på avviket akkurat nå. Er vi langt unna settpunktet, går pumpa mye, er vi nærme, går den lite. Høyere $K_p$ gjør at det går fortere, men blir den for høy begynner nivået å svinge.

Problemet med bare P hos oss er at pumpa *må* gå litt hele tiden for å holde nivået, siden vannet renner ut. Men P-leddet gir bare pådrag når det er et avvik. Derfor blir nivået liggende litt under settpunktet. Det kalles stasjonært avvik:

$$e_{ss} = \frac{u_{ss}}{K_p}$$

der $u_{ss}$ er pådraget som trengs for å holde nivået. Med høyere $K_p$ blir avviket mindre, men det blir aldri helt borte. Dette er noe av det første vi viser i demonstrasjonen.

### I-leddet

$$u_I = K_i \int_0^t e(\tau)\,d\tau$$

I-leddet summerer opp avviket over tid. Så lenge det er et avvik fortsetter det å øke pådraget, og det stopper først når avviket er null. Det er derfor I-leddet fjerner det stasjonære avviket.

Ulempen er at det er tregt og kan gi oversving. Hvis pumpa står på 100 % lenge (for eksempel når vi starter med tom tank), fortsetter integralet å vokse selv om pumpa ikke kan gå fortere. Da må nivået gå over settpunktet før integralet blir «tømt» igjen. Det heter integrallagring eller windup.

### D-leddet

$$u_D = K_d \cdot \frac{de}{dt}$$

D-leddet ser på hvor fort nivået endrer seg. Hvis nivået stiger fort mot settpunktet, tar D-leddet ned pådraget litt før vi er framme, sånn at det ikke skyter over. Problemet er at det også reagerer på støy i målingen, siden små hopp i målingen gir stor derivert. Tanken vår er ganske treg, så vi regnet med at D ikke ville gjøre så mye.

### Alt sammen

$$u(t) = K_p\,e(t) + K_i\int_0^t e(\tau)\,d\tau + K_d\,\frac{de(t)}{dt}$$

En enkel måte å huske det på:

| Ledd | Ser på | «Spørsmålet» |
|---|---|---|
| P | nå | Hvor langt unna er vi? |
| I | fortiden | Hvor lenge har vi vært unna? |
| D | framover | Hvor fort nærmer vi oss? |

Hva som skjer når man øker hver parameter (tommelfingerregel):

| Øker | Stigetid | Oversving | Innsvingingstid | Stasjonært avvik |
|---|---|---|---|---|
| $K_p$ | kortere | mer | ca. lik | mindre |
| $K_i$ | kortere | mer | lengre | borte |
| $K_d$ | ca. lik | mindre | kortere | ingen endring |

### Praktiske problemer og hva vi gjorde med dem

| Problem | Hva vi gjorde |
|---|---|
| Stasjonært avvik med bare P | La til I-ledd |
| Integrallagring / oversving | Integralet stopper når pumpa allerede står på 0 % eller 100 %, og det kan ikke bli større enn 0–100 % |
| Støy i D-leddet | D regnes på målingen i stedet for avviket, og filtreres |
| Hvordan finne gode verdier | Prøving og feiling, og automatisk tuning |
| Tanken oppfører seg ulikt på forskjellige nivåer | Programmet kan lagre tuning for flere nivåer |
| Pumpa tålte ikke PWM | Av/på-styring i vinduer på 2 sekunder |

### Tuning

Vi har brukt to måter å tune på:

**Manuelt:** Starte med bare P og øke til det går raskt uten for mye svinging. Så legge til I for å få bort avviket, og til slutt D hvis det er mye oversving.

**Automatisk (relé-metoden):** Vanlig Ziegler–Nichols går ut på å øke $K_p$ til systemet svinger, men det ville vi ikke gjøre med en vanntank. I stedet slår programmet pumpa av og på rundt settpunktet, sånn at nivået svinger litt opp og ned. Ut fra hvor mye og hvor fort det svinger, regner programmet ut $K_u$ og $T_u$:

$$K_u = \frac{4d}{\pi\sqrt{a^2-\varepsilon^2}}$$

der $d$ er halve pådragsutslaget, $a$ er amplituden og $\varepsilon$ er hysteresen. Så brukes en av disse reglene:

| Kommando | Regel | $K_p$ | $T_i$ | $T_d$ |
|---|---|---|---|---|
| `r1` rolig | Tyreus–Luyben PI | $0{,}31\,K_u$ | $2{,}2\,T_u$ | – |
| `r2` rask | Ziegler–Nichols PI | $0{,}45\,K_u$ | $T_u/1{,}2$ | – |
| `r3` raskest | Ziegler–Nichols PID | $0{,}60\,K_u$ | $T_u/2$ | $T_u/8$ |

($K_i = K_p/T_i$ og $K_d = K_p \cdot T_d$.)

---

## Utstyr og kobling

| Del | Info | Brukes til |
|---|---|---|
| ESP32 | 3,3 V | Regulator |
| VL53L4CD | avstandssensor, I²C | Måler avstand til vannet |
| Pumpe | Kjell VMA421, 12 V, 4,2 W, maks 240 l/t | Fyller tanken |
| MOSFET | IRLZ44N | Slår pumpa av og på |
| Motstand 150 Ω | på gaten | Begrenser strøm inn i gaten |
| Motstand 10 kΩ | gate til GND | Holder pumpa av når ESP32 starter |
| Diode | 1N5819 / 1N4007 | Beskytter mot spenningspigg fra motoren |
| Kondensator | 470 µF / 16 V | Jevner ut forsyningen |
| Strømadapter | 12 V / 1 A | Strøm til pumpa |
| Tank og reservoar | med strupt utløp | Prosessen vi regulerer |

**Tankdata** (fylles inn):

| | Verdi |
|---|---|
| Volum / grunnflate | |
| Avstand fra sensor til bunnen | |
| Høyeste nivå vi bruker | |
| Utløp | |

### Kobling

| Fra | Til |
|---|---|
| ESP32 GPIO 18 | 150 Ω → MOSFET gate |
| MOSFET gate | 10 kΩ → GND |
| MOSFET source | GND |
| MOSFET drain | pumpe − og diodens anode |
| Pumpe + | +12 V |
| Diodens katode (stripen) | +12 V |
| 470 µF | mellom +12 V og GND |
| Adapter − | GND (felles med ESP32) |
| Sensor VIN / GND | ESP32 3V3 / GND |
| Sensor SDA / SCL | ESP32 GPIO 8 / GPIO 9 |

MOSFET-en sitter på minussiden av pumpa. ESP32 gir bare et signal til gaten, så den trenger nesten ikke levere noe strøm.

![Oppkoblingen](bilder/oppkobling_oversikt.jpg)

![Nærbilde av koblingsbrettet](bilder/oppkobling_naerbilde.jpg)

### Ting vi fant ut underveis

- **Pumpa tålte ikke PWM.** Da vi testet, gikk pumpa bare når vi ga den 255 av 255. På 254 stoppet den helt. Vi tror pumpa har innebygd elektronikk som ikke liker at spenningen hakkes opp, men det står ikke i databladet. Løsningen ble å styre den av og på i vinduer på 2 sekunder. Hvis pådraget er 40 %, står pumpa på i 0,8 s og av i 1,2 s.
- **MOSFET.** ESP32 gir bare 3,3 V ut, så vi trengte en MOSFET som slår helt på ved lav spenning. Derfor IRLZ44N.
- **Spenning.** Vi målte 10–11 V over pumpa når den gikk for fullt. Det er litt lavere enn 12 V, men det har ikke så mye å si for reguleringen.
- **Pumpa kan bare fylle.** Nivået går bare ned ved at vannet renner ut, så regulatoren kan ikke få nivået ned fortere enn utløpet tillater.

---

## Programmet

**Oppsett i Arduino IDE:**

1. ESP32-støtte (Arduino-ESP32 3.x) og biblioteket **STM32duino VL53L4CD**.
2. Åpne `nivaaregulering/nivaaregulering.ino`, velg kort og port.
3. Hvis kortet har to USB-C-porter: sett *USB CDC On Boot* til *Enabled*.
4. Sett *Erase All Flash Before Sketch Upload* til *Disabled*, ellers forsvinner lagret tuning.
5. Serial Monitor: 115200 baud, *Newline*.

### Hvordan det fungerer

| Del | Hva den gjør |
|---|---|
| Sensor | Måler hvert 500 ms. Vi tar medianen av de tre siste målingene for å fjerne enkeltfeil. Nivå = avstand til tom tank − målt avstand. |
| Sensorvern | Hvis sensoren henger seg, starter programmet den på nytt og slår av pumpa så lenge. |
| PID | Regnes ut én gang per pumpevindu (hvert 2. sekund). |
| D-leddet | Regnes på målingen og ikke avviket, så det ikke blir et «spark» når vi endrer settpunkt. Filtreres med `dFilt = 0,7·dFilt + 0,3·ny`. |
| Anti-windup | Integralet slutter å vokse når pumpa allerede står på max eller min. |
| Pumpestyring | Av/på i 2 s vinduer. Veldig korte pulser (under 200 ms) spares til neste vindu. |

### Automatisk tuning

1. **Fyll:** pumpa går på 70 % til nivået når settpunktet.
2. **Relé 1:** pumpa slås av og på rundt settpunktet (±3 mm). Programmet finner hvor mye pådrag som trengs for å holde nivået (bias).
3. **Relé 2:** pumpa svinger rundt bias. Programmet måler perioden $T_u$ og amplituden og regner ut $K_u$.
4. Verdiene lagres i minnet for det nivået (opptil 6 nivåer). Mellom nivåene regnes verdiene ut ved interpolering.

Tuningen stopper av seg selv hvis nivået blir 40 mm over settpunktet, hvis det tar for lang tid, eller hvis vi skriver `g` eller `a`.

### Kommandoer

| Kommando | Hva den gjør |
|---|---|
| `n` | Setter nullpunkt (tom tank) |
| `t<mm>` | Setter nullpunkt manuelt, f.eks. `t250` |
| `s<mm>` | Settpunkt, f.eks. `s50` |
| `g` | Start/stopp regulering |
| `o<pct>` / `o` | Manuelt pådrag, f.eks. `o40` / tilbake til PID |
| `kp<v>` `ki<v>` `kd<v>` | Sette P, I og D manuelt, f.eks. `kp2.5` |
| `u` | Bruk automatiske verdier av/på |
| `a` | Start/stopp automatisk tuning |
| `r1` `r2` `r3` | Rolig / rask / raskest tuning |
| `l` / `c` | Vis / slett tuningtabellen |
| `e` / `IMPORT …` | Ta backup / hente tilbake tabellen |
| `y<mm>` `f<pct>` | Hysterese og pådrag under tuning |
| `w<ms>` `m<ms>` | Pumpevindu og korteste på-tid |
| `p` | Format for Serial Plotter |
| `v` / `v1` / `v0` | CSV-logging (brukes av `logg.py`) |
| `?` / `h` | Vis verdier / hjelp |

Nullpunkt, settpunkt og tuning blir lagret og er der fortsatt etter strømbrudd. Reguleringen starter alltid som **av**.

Hvert 2. sekund skrives en statuslinje, f.eks.:
`[PID] niva  45.0 mm | settpunkt  50.0 | feil   5.0 | ut  52.3 % | I  40.1 | avstand 255 mm`

### Python-skript

```
pip install pyserial matplotlib
```

| Skript | Hva det gjør |
|---|---|
| `python/logg.py <navn> [port]` | Logger data fra ESP32 til `data/<navn>.csv`. Det vi skriver i terminalen sendes som kommandoer. Serial Monitor må være lukket. |
| `python/plott.py data/a.csv data/b.csv …` | Lager grafer i `grafer/` og regner ut stigetid, oversving osv. |

Kolonnene i CSV-filen: `tid_s, settpunkt_mm, niva_mm, utgang_pct, kp, ki, kd, modus` (modus 0 = av, 1 = PID, 2 = manuell, 3 = tuning).

Hvordan vi regner ut nøkkeltallene:

| Nøkkeltall | Hvordan |
|---|---|
| Stigetid | tid fra 10 % til 90 % av steget |
| Oversving | hvor mye nivået går over settpunktet, i % av steget |
| Innsvingingstid | når nivået holder seg innenfor ±3 mm |
| Stasjonært avvik | settpunkt minus snittet de siste 30 s |

---

## Metodikk

### Oppstart

1. Pumpa i reservoaret, sensoren rett over tanken og peker rett ned. Tanken er tom.
2. Last opp programmet og åpne Serial Monitor.
3. Skriv `n` for å sette nullpunktet.
4. Test uten regulering: `s50`, `g`, og så `o30`, `o50` og `o70`. Da ser vi hvor fort pumpa fyller med forskjellig pådrag. `o` går tilbake til PID, `g` stopper.

### Hvordan vi gjør forsøkene

For å kunne sammenligne forsøkene starter vi likt hver gang: først holder vi et lavt nivå (f.eks. 40 mm), så endrer vi settpunktet til et høyere nivå (f.eks. 80 mm) og ser på responsen. Ett forsøk ser sånn ut:

```
python python/logg.py p_kp2
> kp2
> ki0
> kd0
> s40
> g        (vent til nivået står stille på 40)
> s80      (her starter steget vi måler)
           (vent 2–3 min)
Ctrl+C     (lagrer data/p_kp2.csv)
```

Mellom hvert forsøk skrur vi av reguleringen og lar nivået synke tilbake.

### Forsøk

| Forsøk | Hva vi gjør | Hva vi forventer |
|---|---|---|
| E1 – P | Bare P, tre ulike $K_p$ | Stasjonært avvik. Større $K_p$ gir mindre avvik, men mer svinging. |
| E2 – PI | Samme $K_p$, tre ulike $K_i$ | Avviket forsvinner. Høy $K_i$ gir oversving. |
| E3 – PID | Samme $K_p$ og $K_i$, tre ulike $K_d$ | Mindre oversving. For høy $K_d$ gir urolig pumpe. |
| E4 – Autotuning | `s50`, `a`, så `r1`, `r2`, `r3` | Verdier for $K_u$, $T_u$ og bias, og forskjell i responstid. |
| E5 – Forstyrrelse | Åpne utløpet mer eller helle i vann | PI og PID kommer tilbake til settpunktet, P blir liggende med avvik. |

Alle forsøkene logges med `logg.py`, og vi lager grafer med `plott.py`. Vi skriver også ned det vi ser og hører underveis.

---

## Resultater

> **Ikke ferdig, fylles inn etter målingene.** Tallene kommer fra `plott.py`. Grafer legges inn med `![tekst](grafer/filnavn.png)`.

### Systemet

| | Verdi |
|---|---|
| Fyllhastighet ved 30 / 50 / 70 % | |
| Laveste pådrag der nivået stiger | |
| Støy i målingen (mm) | |

### Autotuning (E4)

| Settpunkt [mm] | $K_u$ | $T_u$ [s] | Bias [%] | $K_p$ | $K_i$ | $K_d$ | Stil |
|---|---|---|---|---|---|---|---|
| | | | | | | | |

### P (E1)

| Forsøk | $K_p$ | Stigetid [s] | Oversving [%] | Innsvingingstid [s] | Stasjonært avvik [mm] | Beregnet $u_{ss}/K_p$ [mm] |
|---|---|---|---|---|---|---|
| | | | | | | |

Graf:

Hva vi så:

### PI (E2)

| Forsøk | $K_p$ | $K_i$ | Stigetid [s] | Oversving [%] | Innsvingingstid [s] | Stasjonært avvik [mm] |
|---|---|---|---|---|---|---|
| | | | | | | |

Graf:

Hva vi så:

### PID (E3)

| Forsøk | $K_p$ | $K_i$ | $K_d$ | Stigetid [s] | Oversving [%] | Innsvingingstid [s] | Stasjonært avvik [mm] |
|---|---|---|---|---|---|---|---|
| | | | | | | | |

Graf:

Hva vi så:

### P, PI og PID sammenlignet

Lages med `python python/plott.py data/p.csv data/pi.csv data/pid.csv`.

Graf:

### Tuningstiler og forstyrrelse (E4 og E5)

| Stil | Responstid [s] | Oversving [%] | Kommentar |
|---|---|---|---|
| `r1` rolig | | | |
| `r2` rask | | | |
| `r3` raskest | | | |

Hva vi så ved forstyrrelse:

---

## Refleksjon

### Hva var vanskelig?

- **Pumpa og PWM.** Hele planen vår var å styre pumpa med PWM, men den gikk bare på full effekt. Det tok en stund før vi skjønte at det var pumpa og ikke koden eller koblingen som var problemet. Vi endte med av/på-styring, men det gjør at regulatoren bare kan endre pådraget hvert 2. sekund.
- **Koblingen.** Første gang vi koblet opp gikk pumpa hele tiden, selv uten signal fra ESP32. Vi målte oss fram steg for steg og sammenlignet med skjemaet til vi fant feilen.
- **Støy fra sensoren.** Det er ikke helt enkelt å måle avstand ned til en vannflate, og målingene hoppet litt. Vi måtte filtrere for at det skulle fungere, spesielt for D-leddet.
- **Integrallagring.** *[Skriv hva dere så.]*

### Hva fungerte?

- *[Fyll inn]*

### Hva lærte vi?

- *[Hver av oss skriver 2–3 punkter]*

### Hva kunne vi gjort bedre?

| Svakhet | Hva vi kunne gjort |
|---|---|
| Pumpa går av/på og pådraget oppdateres bare hvert 2. sekund | Bruke en pumpe som tåler PWM |
| Ingen automatisk nødstopp (vi tok den bort for å kunne vise demoen uten avbrudd) | Flottørbryter i serie med pumpa |
| Tuningen gjelder best nær nivået den er gjort på | Tune på flere nivåer |
| Sensoren kan få dårlig refleksjon fra klart vann | Flottør med hvit topp, eller trykksensor i bunnen |
| Vi har ikke målt hvor mye som renner ut | Måle utløpet og bruke det i reguleringen (foroverkobling) |
| Vi har bare ett oppsett og få forsøk | Gjenta forsøkene flere ganger |

---

## Arbeidsfordeling

| Område | Hvem |
|---|---|
| Bygging av tank, rør og utløp | Benjamin |
| Elektronikk (MOSFET, sensor, strøm) | Erling |
| Programmering og logging | Ole |
| Testing, tuning og rapport | Alle |

---

## Filer i repoet

```
pidOpggave/
├── README.md
├── nivaaregulering/
│   └── nivaaregulering.ino     programmet til ESP32
├── python/
│   ├── logg.py                 logger data til CSV
│   └── plott.py                lager grafer og nøkkeltall
├── data/                       CSV-filer fra forsøkene
├── grafer/                     grafer
├── bilder/                     bilder av oppkoblingen
└── docs/
    └── videomanus.md           plan for videoen
```

---

## Feilsøking

| Problem | Løsning |
|---|---|
| «Fant ikke sensoren» | Sjekk SDA/SCL, 3V3 og GND |
| Ingenting i Serial Monitor | Sett *USB CDC On Boot* til *Enabled*, sjekk 115200 baud |
| «Sett referanse først» | Skriv `n` med tom tank |
| Pumpa går ikke | Nivået er kanskje over settpunktet, sjekk statuslinjen |
| Pumpa går uten signal | Sjekk rekkefølgen på MOSFET-beina (gate, drain, source fra venstre med teksten mot deg) |
| Nivået er feil | Skriv `n` på nytt med tom tank |
| Nivået svinger | Senk $K_p$ eller $K_i$, eller kjør `a` på nytt |
| `logg.py` får ikke data | Lukk Serial Monitor og skriv `v1` |
| Tuningen avbrytes | Les meldingen. Kanskje utløpet er tett eller pumpa for svak (prøv `f100`) |

---

## Kilder

- Ziegler, J. G. og Nichols, N. B. (1942). *Optimum settings for automatic controllers.* Transactions of the ASME, 64.
- Åström, K. J. og Hägglund, T. (1984). *Automatic tuning of simple regulators with specifications on phase and amplitude margins.* Automatica, 20(5).
- Tyreus, B. D. og Luyben, W. L. (1992). *Tuning PI controllers for integrator/dead time processes.* Industrial & Engineering Chemistry Research, 31(11).
- STMicroelectronics: datablad og bibliotek for VL53L4CD.
- Kjell & Company: Væskepumpe 240 l/t (VMA421).
