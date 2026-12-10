# Videomanus og opptaksplan

Oppgaven ber om en **kort video der gruppen sammen** viser oppsettet, demonstrerer forskjellen mellom P, I og D, og forklarer hva som skjer når hver parameter justeres. Planen under gir ca. **6–7 minutter**. Tekstene er forslag, så si dem med egne ord. Fordel scenene mellom gruppemedlemmene (A, B, C …).

## Oversikt

| # | Tid | Scene | Hvem | Hva vises |
|---|---|---|---|---|
| 1 | 0:00–0:30 | Intro | A | Gruppen, tittel, hva vi har bygget |
| 2 | 0:30–1:30 | Oppsettet | B | Tank, pumpe, ESP32, MOSFET, sensor, blokkdiagram |
| 3 | 1:30–2:30 | Teori på ett minutt | A | Formelen og de tre leddene |
| 4 | 2:30–3:30 | Demo: P | B | Stasjonært avvik, effekt av Kp |
| 5 | 3:30–4:30 | Demo: I | A | Avviket forsvinner, oversving ved høy Ki |
| 6 | 4:30–5:15 | Demo: D | B | Demping, støy |
| 7 | 5:15–6:00 | Automatisk tuning | A | Reléforsøk, Ku og Tu, tre stiler |
| 8 | 6:00–7:00 | Oppsummering og refleksjon | alle | Resultater, hva vi lærte, hva vi vil forbedre |

Tanken kan bruke minutter på å reagere. Kutt eller spol i redigeringen (vis tydelig at det er spolt, f.eks. «x8» i hjørnet), og velg stegstørrelser som gir respons på 1–2 minutter.

## Scene for scene

### 1. Intro (A)

**Vis:** Tittelskjerm eller gruppen foran oppsettet.

**Si (forslag):** «Vi er `[navn]` og dette er vårt semesterprosjekt i reguleringsteknikk. Vi har bygget en nivåregulering for en vanntank med ESP32. Mål: vise hva P-, I- og D-leddet i en PID-regulator faktisk gjør. Først ser dere oppsettet, så teorien, og så viser vi hvert ledd live.»

### 2. Oppsettet (B)

**Vis:** Kamera på tanken, så på koblingsbrettet. Blend inn blokkdiagrammet fra README.

**Si:** «Sensoren måler avstanden ned til vannflaten. ESP32 regner det om til nivå og sammenligner med settpunktet. Regulatoren beregner hvor mye pumpa skal gå, og pumpa fyller tanken. Vannet renner ut gjennom et strupet utløp, så nivået faller av seg selv.»

**Pek på:** sensor, ESP32, MOSFET (bryteren som styrer pumpa), pumpe, utløp.

**Si:** «Pumpa tålte ikke vanlig PWM. Den gikk bare på full effekt. Derfor styrer vi den i vinduer på to sekunder, der pumpa går på full spenning i en andel av tiden. 40 % betyr at den går 0,8 sekunder av to.»

### 3. Teori på ett minutt (A)

**Vis:** Formelen $u = K_p e + K_i\int e\,dt + K_d\,de/dt$ og tabellen nåtid/fortid/framtid.

**Si:**
- «Feilen $e$ er settpunkt minus målt nivå.»
- «**P** ser på nåtid: jo lenger fra målet, jo mer pådrag.»
- «**I** ser på fortid: den summerer opp feilen, og slutter ikke å justere før feilen er null.»
- «**D** ser på framtid: den ser hvor fort nivået nærmer seg målet og bremser i tide.»
- «Summen av de tre er pådraget til pumpa.»

**Tips:** En bilanalogi fungerer: P er hvor hardt du trykker på gasspedalen ut fra avstanden til fartsgrensen, I er at du merker at du hele tiden ligger litt under og gir litt mer, D er at du letter på gassen når du ser at du nærmer deg raskt.

### 4. Demo: P (B)

**Kommandoer** (her via `python python/logg.py p_kp2`, eller direkte i Serial Monitor):

```
ki0
kd0
kp2          (bruk en verdi dere har testet på forhånd)
s40
g            (vent til nivået står stille)
s80          (steget)
```

**Vis og si:** «Nivået stiger, men stopper under settpunktet. Det er stasjonært avvik. Pumpa må gå for å holde nivået oppe mot utløpet, og P-leddet gir bare pådrag når det finnes et avvik. Avviket er pådraget som trengs delt på $K_p$.» Sammenlign med tallet fra målingen (se README, `u_ss/Kp`).

**Dobling av Kp:** `kp4`, nytt steg. «Avviket blir mindre og responsen raskere. Men går vi for høyt, begynner nivået å svinge.»

### 5. Demo: I (A)

**Kommandoer:**

```
ki0.05       (bruk verdien dere har testet)
s40
g
s80
```

**Vis og si:** «Nå kommer nivået helt opp til settpunktet. Integralet summerer avviket og fortsetter å øke pådraget til avviket er borte. Pris: litt oversving og langsommere innsvinging.»

**Høy Ki:** `ki0.3`, nytt steg. «Her ser vi oversving. Integralet har bygget seg opp, og må tømmes ved at nivået går over settpunktet.»

**Nevn:** integrallagring og at programmet stopper integreringen når pumpa er på 0 eller 100 %.

### 6. Demo: D (B)

**Kommandoer:**

```
kd10         (start lavt)
s40
g
s80
```

**Vis og si:** «D-leddet demper. Det ser hvor fort nivået stiger og tar ned pådraget før vi er framme.» Vis oversvinget sammenlignet med PI.

**Støy:** øk `kd` til en høy verdi. «Pumpa blir urolig. Derivasjon forsterker støy i nivåmålingen. Derfor filtrerer vi og regner derivatet på målingen.»

**Ærlighet:** Er effekten liten, si det. En tank med strupt utløp er treg, og pådraget oppdateres bare hvert 2. sekund. Det er også et resultat.

**Forstyrrelse (valgfritt):** åpne utløpet mer mens regulatoren går. Sammenlign P, PI og PID.

### 7. Automatisk tuning (A)

**Kommandoer:**

```
s50
a            (reléforsøk)
```

**Vis og si:** «Vi lar ikke systemet gå mot ustabilitet. Programmet slår pumpa av og på rundt nivået og måler hvor fort og hvor mye nivået svinger. Fra svingeperioden $T_u$ og amplituden får vi $K_u$, og Ziegler–Nichols-reglene gir $K_p$, $K_i$ og $K_d$.»

**Vis:** utskriften (`Tu`, amplitude, bias, `Ku`, `KP`, `KI`, `KD`). Skriv så `r1`, `r2`, `r3` og vis hvordan verdiene endres. «Rolig stil gir lite oversving, rask stil gir kortere responstid.» Ved nytt settpunkt (`s80`) skriver programmet ut responstiden.

### 8. Oppsummering og refleksjon (alle)

**Vis:** Sammenligningsgrafen (`grafer/sammenlikning.png`) og tabellen med nøkkeltall.

**Si:**
- «P gir rask respons, men et stasjonært avvik. I fjerner avviket, men gir oversving. D demper, men forsterker støy.»
- «Utfordringer: pumpa tålte ikke PWM, og støy i sensoren.»
- «Hva vi ville forbedret: pumpe som tåler PWM, flottørbryter som nødstopp og tuning ved flere nivåer.»
- Hvert gruppemedlem sier én ting de har lært.

## Før opptak

- [ ] Referanse satt med tom tank (`n`) og kontrollert (nivå 0 når tanken er tom)
- [ ] Alle forsøk er øvd på på forhånd, og dere har verdier for Kp, Ki, Kd som gir tydelig forskjell
- [ ] Samme startnivå og stegstørrelse for alle demoer
- [ ] Kamera viser både tanken og skjermen med utskrift eller graf
- [ ] Lyd testet (pumpa støyer)
- [ ] 230 V-adapteren står tørt og unna vannet
- [ ] Utløpet er åpent, og noen følger med på nivået og kan stoppe med `g`
- [ ] Data fra forsøkene logget (`logg.py`) og grafer laget (`plott.py`) til innklipp
- [ ] Navn og rolle for hvert gruppemedlem vises i starten

## Kommandooversikt til opptaket

| Kommando | Funksjon |
|---|---|
| `kp<v>` `ki<v>` `kd<v>` | Sett P, I og D (bruk `ki0` og `kd0` for å slå av) |
| `s<mm>` | Settpunkt |
| `g` | Start/stopp regulering |
| `a` | Automatisk tuning |
| `r1` `r2` `r3` | Rolig / rask / raskest |
| `l` | Vis tuningtabellen |
| `v1` | CSV-logging (brukes av `logg.py`) |

## Spørsmål vi bør kunne svare på

| Spørsmål | Kort svar |
|---|---|
| Hvorfor får en ren P-regulator stasjonært avvik? | Pumpa må levere et pådrag $u_{ss}$ for å holde nivået mot utløpet. P gir bare pådrag når det finnes et avvik: $e_{ss}=u_{ss}/K_p$. |
| Hvorfor fjerner I-leddet avviket? | Integralet endrer pådraget så lenge $e \neq 0$. Det står først stille når avviket er null. |
| Hva er integrallagring, og hva gjør vi? | Integralet vokser mens pumpa er mettet. Vi stopper integreringen ved metning og begrenser integralet til 0–100 %. |
| Hvorfor regner dere D på målingen? | Da får vi ingen spark i pådraget når settpunktet endres. |
| Hvorfor støyer D? | Derivasjon forsterker raske variasjoner, og målestøy er raske variasjoner. Vi lavpassfiltrerer. |
| Hvorfor ikke bare vanlig PWM? | Pumpa gikk bare på full spenning, så vi styrer den med av/på-andel i et 2 s vindu. |
| Hva er reléforsøket, og hvorfor bruker dere det? | Vi finner $K_u$ og $T_u$ ved å la systemet svinge kontrollert rundt settpunktet i stedet for å øke $K_p$ til sløyfen blir ustabil. |
