// ============================================================
// PID-nivåregulering av vanntank  (ESP32 + VL53L4CD + pumpe)
// ------------------------------------------------------------
// Sensor : VL53L4CD (I2C, SDA = GPIO 8, SCL = GPIO 9)
// Pumpe  : 12 V, styrt via MOSFET (IRLZ44N) på GPIO 18
// Styring: tidsproporsjonal på/av (pumpa tåler ikke vanleg PWM)
// Tuning : manuell, eller automatisk (relé-autotuning)
//
// Bibliotek: "STM32duino VL53L4CD" (Arduino Library Manager)
// Kort     : ESP32 (Arduino-ESP32 kjerne 3.x)
// Serial Monitor: 115200 baud, linjeslutt "Newline"
// Skriv h i Serial Monitor for kommandoliste.
// Logging: v1 slår på CSV-linjer (D,...) som python/logg.py lagrer til fil.
// ============================================================

#include <Wire.h>
#include <vl53l4cd_class.h>
#include <Preferences.h>

// ===================== PINNAR =====================
const int SDA_PIN  = 8;
const int SCL_PIN  = 9;
const int PUMP_PIN = 18;

// ===================== SENSOR =====================
const uint32_t TIMING_BUDGET_MS = 200;
const uint32_t INTER_MEAS_MS    = 500;
VL53L4CD sensor(&Wire, -1);

unsigned long sisteSignal = 0;
bool  harMaaling  = false;
int   avstandFilt = 0;           // filtrert avstand, mm
int   refMm       = 0;           // avstand til tom tank, mm (0 = ikkje sett)
long  ugyldige    = 0;

// ===================== REGULERING =====================
float SP_MM = 50.0f;             // ønska nivå, mm over tom
float KP = 2.0f, KI = 0.0f, KD = 0.0f;
float integral = 0.0f, dFilt = 0.0f, forrigeNivaa = 0.0f;
bool  harForrige = false;
bool  kjorer  = false;
bool  manuell = false;
float manuellPct = 0.0f;
float utgang  = 0.0f;            // 0-100 %

// ===================== PUMPE (tidsproporsjonal) =====================
uint32_t WINDOW_MS = 2000;
uint32_t MIN_ON_MS = 200;
uint32_t windowStart = 0;
uint32_t onTimeMs = 0;
float    owedMs = 0;

bool plotter = false;
bool csvLogg = false;            // skriv CSV-linje for kvar gyldig måling

// ===================== TABELL (forsterking per nivå) =====================
struct Punkt { float sp, ku, tu, kp, ki, kd, bias; };
const int MAKS_PUNKT = 6;
Punkt tab[MAKS_PUNKT];
int   nPunkt   = 0;
bool  autoGain = true;           // bruk tabellen automatisk
int   stil     = 2;              // 1 rolig, 2 rask, 3 raskast
float biasNaa  = 0.0f;           // pumpeutgang som held nivået ved settpunktet, %
Preferences prefs;

// ===================== AUTOTUNING =====================
enum TuneState { T_AV, T_FYLL, T_RELE1, T_RELE2 };
TuneState tuneState = T_AV;

float HYST_MM     = 3.0f;        // hysterese for releet, mm (litt over sensorstøyen)
float RELE_HI_PCT = 70.0f;       // høgaste pumpeeffekt under tuning, %
const float    RELE_D_MAKS   = 30.0f;               // maks halv utslag rundt bias, %
const float    TUNE_OVER_MM  = 40.0f;               // avbryt om nivå > settpunkt + dette
const uint32_t TUNE_MAX_MS   = 25UL * 60UL * 1000UL;
const uint32_t FYLL_MAX_MS   = 6UL  * 60UL * 1000UL;
const uint32_t STILLE_MAX_MS = 8UL  * 60UL * 1000UL;

float    uHi = 0, uLo = 0;
bool     releHi = false;
uint32_t tuneStart = 0, lastHiSwitch = 0, lastLoSwitch = 0;
float    cycMax = 0, cycMin = 0;
const int MAKSSYK = 8;
float cT[MAKSSYK], cA[MAKSSYK], cB[MAKSSYK];
int   nSyk = 0, skipSyk = 0, totSyk = 0;

// Måling av responstid ved endra settpunkt
bool     maalerSteg = false;
uint32_t stegStart  = 0;
float    stegFra = 0, stegTil = 0;

// ===================== SENSORHJELP =====================
// Løyser opp sensoren hvis han har hengt seg og held SDA låg
void frigjorBuss() {
  pinMode(SDA_PIN, INPUT_PULLUP);
  pinMode(SCL_PIN, OUTPUT);
  for (int i = 0; i < 9; i++) {
    digitalWrite(SCL_PIN, LOW);  delayMicroseconds(5);
    digitalWrite(SCL_PIN, HIGH); delayMicroseconds(5);
  }
  pinMode(SDA_PIN, OUTPUT);
  digitalWrite(SDA_PIN, LOW);  delayMicroseconds(5);
  digitalWrite(SCL_PIN, HIGH); delayMicroseconds(5);
  digitalWrite(SDA_PIN, HIGH); delayMicroseconds(5);
}

bool startSensor() {
  Wire.end();
  frigjorBuss();
  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(100000);
  sensor.begin();
  sensor.VL53L4CD_StopRanging();
  if (sensor.InitSensor() != 0) return false;
  sensor.VL53L4CD_SetRangeTiming(TIMING_BUDGET_MS, INTER_MEAS_MS);
  sensor.VL53L4CD_StartRanging();
  sisteSignal = millis();
  return true;
}

// Median av dei siste 3 gyldige målingane (fjernar enkeltavvik, lite forseinking)
int median3(int v) {
  static int h[3];
  static int n = 0, i = 0;
  h[i] = v; i = (i + 1) % 3; if (n < 3) n++;
  int s[3];
  for (int k = 0; k < n; k++) s[k] = h[k];
  for (int a = 0; a < n - 1; a++)
    for (int b = a + 1; b < n; b++)
      if (s[b] < s[a]) { int t = s[a]; s[a] = s[b]; s[b] = t; }
  return s[n / 2];
}

float nivaaMm() { return (float)(refMm - avstandFilt); }

// ===================== PID =====================
float beregnPID(float nivaa, float dt) {
  float feil = SP_MM - nivaa;
  float P = KP * feil;

  // Derivat på målinga (ikkje feilen): ingen spark ved endra settpunkt
  float d = 0.0f;
  if (harForrige) {
    float raw = -(nivaa - forrigeNivaa) / dt;
    dFilt = 0.7f * dFilt + 0.3f * raw;
    d = KD * dFilt;
  }
  forrigeNivaa = nivaa;
  harForrige = true;

  // Anti-windup: ikkje integrer når utgangen er metta i same retning
  float utenI = P + integral + d;
  bool metta = (utenI >= 100.0f && feil > 0) || (utenI <= 0.0f && feil < 0);
  if (!metta) integral += KI * feil * dt;
  integral = constrain(integral, 0.0f, 100.0f);

  return constrain(P + integral + d, 0.0f, 100.0f);
}

// ===================== TUNINGSREGLAR =====================
const char* stilNavn(int s) {
  if (s == 1) return "rolig (PI)";
  if (s == 3) return "raskast (PID)";
  return "rask (PI)";
}

// Ku = kritisk forsterking (%/mm), tu = svingetid (s)
void gainsFraKuTu(float ku, float tu, int st, float &kp, float &ki, float &kd) {
  float ti;
  if (st == 1)      { kp = 0.31f * ku; ti = 2.2f * tu;  kd = 0; }              // Tyreus-Luyben PI
  else if (st == 3) { kp = 0.60f * ku; ti = tu / 2.0f;  kd = kp * tu / 8.0f; } // Ziegler-Nichols PID
  else              { kp = 0.45f * ku; ti = tu / 1.2f;  kd = 0; }              // Ziegler-Nichols PI
  ki = kp / ti;
}

// ===================== TABELL OG LAGRING =====================
void lagreTab() {
  prefs.begin("niva", false);
  prefs.putInt("n", nPunkt);
  prefs.putBytes("tab", tab, sizeof(tab));
  prefs.putInt("ref", refMm);
  prefs.putInt("stil", stil);
  prefs.putFloat("sp", SP_MM);
  prefs.end();
}

void lastTab() {
  prefs.begin("niva", false);
  int n = prefs.getInt("n", 0);
  if (n > 0 && n <= MAKS_PUNKT && prefs.getBytesLength("tab") == sizeof(tab)) {
    prefs.getBytes("tab", tab, sizeof(tab));
    nPunkt = n;
  }
  refMm = prefs.getInt("ref", 0);
  stil  = prefs.getInt("stil", 2);
  SP_MM = prefs.getFloat("sp", SP_MM);
  prefs.end();
}

void leggInnPunkt(const Punkt &p) {
  int idx = -1;
  float best = 1e9f;
  for (int i = 0; i < nPunkt; i++) {
    float d = fabsf(tab[i].sp - p.sp);
    if (d < best) { best = d; idx = i; }
  }
  if (idx >= 0 && best < 5.0f) tab[idx] = p;          // same nivå: erstatt
  else if (nPunkt < MAKS_PUNKT) tab[nPunkt++] = p;
  else tab[idx] = p;                                  // full tabell: erstatt nærmaste
  for (int i = 1; i < nPunkt; i++) {                  // sorter etter settpunkt
    Punkt k = tab[i]; int j = i - 1;
    while (j >= 0 && tab[j].sp > k.sp) { tab[j + 1] = tab[j]; j--; }
    tab[j + 1] = k;
  }
}

// Set KP/KI/KD og bias for gitt settpunkt (lineær interpolasjon mellom punkta)
void settGainsForSP(float sp) {
  if (!autoGain || nPunkt == 0) return;
  Punkt a = tab[0], b = tab[0];
  if (nPunkt > 1) {
    if (sp <= tab[0].sp)               { a = b = tab[0]; }
    else if (sp >= tab[nPunkt-1].sp)   { a = b = tab[nPunkt-1]; }
    else {
      for (int i = 0; i < nPunkt - 1; i++) {
        if (sp >= tab[i].sp && sp <= tab[i+1].sp) { a = tab[i]; b = tab[i+1]; break; }
      }
    }
  }
  float t = (b.sp > a.sp) ? (sp - a.sp) / (b.sp - a.sp) : 0.0f;
  KP = a.kp + t * (b.kp - a.kp);
  KI = a.ki + t * (b.ki - a.ki);
  KD = a.kd + t * (b.kd - a.kd);
  biasNaa = a.bias + t * (b.bias - a.bias);
  Serial.printf("Forsterking for %.0f mm: KP %.3f KI %.4f KD %.3f | bias %.1f %%\n", sp, KP, KI, KD, biasNaa);
}

void skrivTab() {
  if (nPunkt == 0) { Serial.println("Tabellen er tom. Skriv a for aa kjore autotuning."); return; }
  Serial.printf("Stil: %s | auto-forsterking: %s\n", stilNavn(stil), autoGain ? "PA" : "AV");
  Serial.println("settpunkt |    Ku |  Tu(s) |    KP |     KI |    KD | bias%");
  for (int i = 0; i < nPunkt; i++) {
    Serial.printf("%6.0f mm | %5.2f | %6.1f | %5.3f | %6.4f | %5.3f | %5.1f\n",
                  tab[i].sp, tab[i].ku, tab[i].tu, tab[i].kp, tab[i].ki, tab[i].kd, tab[i].bias);
  }
}

// ===================== EKSPORT / IMPORT (backup til PC) =====================
// Hent neste token (separert med mellomrom) frå s
bool nesteTok(const String &s, int &i, String &tok) {
  while (i < (int)s.length() && s[i] == ' ') i++;
  if (i >= (int)s.length()) return false;
  int st = i;
  while (i < (int)s.length() && s[i] != ' ') i++;
  tok = s.substring(st, i);
  return true;
}

void eksporter() {
  Serial.printf("IMPORT %d %.1f %d %d", refMm, SP_MM, stil, nPunkt);
  for (int i = 0; i < nPunkt; i++)
    Serial.printf(" %.1f %.4f %.2f %.2f", tab[i].sp, tab[i].ku, tab[i].tu, tab[i].bias);
  Serial.println();
}

void importer(const String &s) {
  int i = 0; String t;
  nesteTok(s, i, t);                                   // hopp over "IMPORT"
  if (!nesteTok(s, i, t)) { Serial.println("Ugyldig IMPORT-linje"); return; }
  int ref = t.toInt();
  if (!nesteTok(s, i, t)) { Serial.println("Ugyldig IMPORT-linje"); return; }
  float sp = t.toFloat();
  if (!nesteTok(s, i, t)) { Serial.println("Ugyldig IMPORT-linje"); return; }
  int st = constrain(t.toInt(), 1, 3);
  if (!nesteTok(s, i, t)) { Serial.println("Ugyldig IMPORT-linje"); return; }
  int n = t.toInt();
  if (n < 1 || n > MAKS_PUNKT) { Serial.println("Ugyldig antal punkt"); return; }

  Punkt ny[MAKS_PUNKT];
  for (int k = 0; k < n; k++) {
    float v[4];
    for (int j = 0; j < 4; j++) {
      if (!nesteTok(s, i, t)) { Serial.println("Ugyldig IMPORT-linje"); return; }
      v[j] = t.toFloat();
    }
    ny[k].sp = v[0]; ny[k].ku = v[1]; ny[k].tu = v[2]; ny[k].bias = v[3];
    gainsFraKuTu(ny[k].ku, ny[k].tu, st, ny[k].kp, ny[k].ki, ny[k].kd);
  }
  for (int k = 0; k < n; k++) tab[k] = ny[k];
  nPunkt = n; refMm = ref; SP_MM = sp; stil = st;
  lagreTab();
  settGainsForSP(SP_MM);
  Serial.println("Importert:");
  skrivTab();
}

// ===================== AUTOTUNING =====================
void avbrytTune(const char* grunn) {
  tuneState = T_AV;
  kjorer = false;
  utgang = 0; onTimeMs = 0; owedMs = 0;
  digitalWrite(PUMP_PIN, LOW);
  Serial.print("Autotuning avbrutt: "); Serial.println(grunn);
}

void startTune() {
  if (refMm <= 0)  { Serial.println("Sett referanse forst (n eller t<mm>)"); return; }
  if (!harMaaling) { Serial.println("Ingen gyldig maaling enno"); return; }
  kjorer = true; manuell = false; maalerSteg = false;
  tuneState = T_FYLL;
  tuneStart = millis();
  nSyk = 0; totSyk = 0; skipSyk = 1;
  windowStart = millis() - WINDOW_MS;
  Serial.printf("Autotuning ved settpunkt %.0f mm startar. Fyller med %.0f %% ...\n", SP_MM, RELE_HI_PCT);
}

void registrerSyklus(uint32_t now) {
  float T    = (now - lastHiSwitch) / 1000.0f;
  float hiT  = (lastLoSwitch - lastHiSwitch) / 1000.0f;
  float loT  = T - hiT;
  float amp  = (cycMax - cycMin) / 2.0f;
  float bias = (T > 0) ? (uHi * hiT + uLo * loT) / T : 0;

  if (skipSyk > 0) { skipSyk--; Serial.println("  (syklus forkasta: innsvingingsfase)"); return; }
  if (nSyk == MAKSSYK) {
    for (int i = 1; i < MAKSSYK; i++) { cT[i-1] = cT[i]; cA[i-1] = cA[i]; cB[i-1] = cB[i]; }
    nSyk--;
  }
  cT[nSyk] = T; cA[nSyk] = amp; cB[nSyk] = bias; nSyk++; totSyk++;
  Serial.printf("  syklus %d: periode %.1f s, amplitude %.1f mm, snittutgang %.1f %%\n", totSyk, T, amp, bias);
}

bool stabil() {
  if (nSyk < 3) return false;
  float tmin = 1e9f, tmax = 0, amin = 1e9f, amax = 0;
  for (int i = nSyk - 3; i < nSyk; i++) {
    tmin = fminf(tmin, cT[i]); tmax = fmaxf(tmax, cT[i]);
    amin = fminf(amin, cA[i]); amax = fmaxf(amax, cA[i]);
  }
  return amin > 0.1f && (tmax / tmin < 1.25f) && (amax / amin < 1.30f);
}

float ferdigTune() {
  int k = min(nSyk, 3);
  float T = 0, A = 0, B = 0;
  for (int i = nSyk - k; i < nSyk; i++) { T += cT[i]; A += cA[i]; B += cB[i]; }
  T /= k; A /= k; B /= k;

  float d   = (uHi - uLo) / 2.0f;
  float eff = sqrtf(fmaxf(A * A - HYST_MM * HYST_MM, 0.25f));   // korreksjon for hysterese
  float ku  = 4.0f * d / (PI * eff);

  Punkt p; p.sp = SP_MM; p.ku = ku; p.tu = T; p.bias = B;
  gainsFraKuTu(ku, T, stil, p.kp, p.ki, p.kd);
  leggInnPunkt(p);
  lagreTab();

  tuneState = T_AV;
  autoGain = true;
  settGainsForSP(SP_MM);
  integral = B; dFilt = 0; harForrige = false; owedMs = 0;   // glatt overgang til PID

  Serial.println("=== AUTOTUNING FERDIG ===");
  Serial.printf("Settpunkt %.0f mm | Tu %.1f s | amplitude %.1f mm | bias %.1f %% | Ku %.2f %%/mm\n", SP_MM, T, A, B, ku);
  Serial.printf("Stil %s -> KP %.3f KI %.4f KD %.3f\n", stilNavn(stil), p.kp, p.ki, p.kd);
  if (A < 1.5f * HYST_MM) Serial.println("Advarsel: amplituden er liten mot stoyen. Prov hogare f<pct> eller y<mm>.");
  if (totSyk >= 8 && !stabil()) Serial.println("Advarsel: svingingane var ikkje heilt stabile. Kontroller responsen.");
  Serial.println("Regulering med PID er starta.");
  return B;
}

float tuneStep() {
  uint32_t now = millis();
  float n = nivaaMm();

  if (now - tuneStart > TUNE_MAX_MS) { avbrytTune("for lang tid"); return 0; }
  if (n > SP_MM + TUNE_OVER_MM)      { avbrytTune("nivaa meir enn 40 mm over settpunktet"); return 0; }

  if (tuneState == T_FYLL) {
    if (n < SP_MM - HYST_MM) {
      if (now - tuneStart > FYLL_MAX_MS) {
        avbrytTune("naadde ikkje settpunktet (pumpa for svak, eller utlopet for stort - prov f100)");
        return 0;
      }
      return RELE_HI_PCT;
    }
    tuneState = T_RELE1;
    uHi = RELE_HI_PCT; uLo = 0;
    releHi = (n <= SP_MM + HYST_MM);
    lastHiSwitch = now; lastLoSwitch = now;
    cycMax = n; cycMin = n;
    nSyk = 0; totSyk = 0; skipSyk = 1;
    Serial.println("Naadde settpunktet. Starter rele-test (0 / hog).");
  }

  uint32_t sist = (lastHiSwitch > lastLoSwitch) ? lastHiSwitch : lastLoSwitch;
  if (now - sist > STILLE_MAX_MS) {
    avbrytTune("ingen svingingar. Tomast ikkje tanken (utlop?), eller er pumpa for svak?");
    return 0;
  }

  bool vil = releHi;
  if (n > SP_MM + HYST_MM)      vil = false;
  else if (n < SP_MM - HYST_MM) vil = true;

  if (vil != releHi) {
    releHi = vil;
    if (releHi) {
      registrerSyklus(now);
      lastHiSwitch = now; cycMax = n; cycMin = n;

      if (tuneState == T_RELE1 && nSyk >= 2) {
        float b = 0;
        for (int i = 0; i < nSyk; i++) b += cB[i];
        b /= nSyk;
        float d = fminf(fminf(b, 100.0f - b), RELE_D_MAKS);
        d = fmaxf(d, 4.0f);
        uHi = fminf(100.0f, b + d);
        uLo = fmaxf(0.0f, b - d);
        tuneState = T_RELE2;
        nSyk = 0; totSyk = 0; skipSyk = 1;
        Serial.printf("Bias ca. %.1f %%. Releet gaar no mellom %.1f %% og %.1f %%.\n", b, uLo, uHi);
      } else if (tuneState == T_RELE2 && nSyk >= 4 && (stabil() || totSyk >= 8)) {
        return ferdigTune();
      }
    } else {
      lastLoSwitch = now;
    }
  }
  return releHi ? uHi : uLo;
}

// ===================== STATUS =====================
void skrivStatus() {
  const char* modus;
  if      (tuneState == T_FYLL)  modus = "TUNE-FYLL";
  else if (tuneState == T_RELE1) modus = "TUNE-RELE1";
  else if (tuneState == T_RELE2) modus = "TUNE-RELE2";
  else modus = !kjorer ? "AV" : (manuell ? "MANUELL" : "PID");

  if (refMm > 0 && harMaaling) {
    float n = nivaaMm();
    Serial.printf("[%s] niva %5.1f mm | settpunkt %5.1f | feil %5.1f | ut %5.1f %% | I %5.1f | avstand %d mm\n",
                  modus, n, SP_MM, SP_MM - n, utgang, integral, avstandFilt);
  } else {
    Serial.printf("[%s] avstand %d mm | referanse ikkje sett (skriv n)\n", modus, avstandFilt);
  }
}

void skrivParametre() {
  Serial.printf("referanse %d mm | settpunkt %.1f mm | KP %.3f KI %.4f KD %.3f\n", refMm, SP_MM, KP, KI, KD);
  Serial.printf("stil %s | auto-forsterking %s | hysterese %.1f mm | tuning-effekt %.0f %%\n",
                stilNavn(stil), autoGain ? "PA" : "AV", HYST_MM, RELE_HI_PCT);
  Serial.printf("vindauge %lu ms | minste pa-tid %lu ms | ugyldige %ld\n",
                (unsigned long)WINDOW_MS, (unsigned long)MIN_ON_MS, ugyldige);
}

void hjelp() {
  Serial.println("--- Kommandoar ---");
  Serial.println("n          sett referanse = noverande avstand (tom tank)");
  Serial.println("t<mm>      sett referanse manuelt, t.d. t250");
  Serial.println("s<mm>      settpunkt (nivaa i mm over tom), t.d. s50");
  Serial.println("g          start/stopp regulering");
  Serial.println("o<pct>     manuell utgang 0-100 %, 'o' aleine = tilbake til PID");
  Serial.println("a          start/avbryt autotuning ved noverande settpunkt");
  Serial.println("r<1-3>     stil: 1 rolig, 2 rask, 3 raskast (rekalkulerer tabellen)");
  Serial.println("u          auto-forsterking fra tabellen av/paa");
  Serial.println("l          vis tabellen   c  slett tabellen");
  Serial.println("e          skriv ut IMPORT-linje (backup av tabellen)");
  Serial.println("IMPORT ... gjenopprett fra ei eksportert linje");
  Serial.println("y<mm>      hysterese under tuning (standard 3)");
  Serial.println("f<pct>     hogaste pumpeeffekt under tuning (standard 70)");
  Serial.println("kp<v> ki<v> kd<v>   manuell PID (slaar av auto-forsterking)");
  Serial.println("w<ms>      pumpevindauge (standard 2000)");
  Serial.println("m<ms>      minste pa-tid (standard 200)");
  Serial.println("p          Serial Plotter-format av/paa");
  Serial.println("v / v1 / v0  CSV-logg (for python/logg.py) av/paa, paa, av");
  Serial.println("?          vis alle verdiar");
}

// ===================== PUMPE =====================
void startVindu() {
  float dt = WINDOW_MS / 1000.0f;
  if (tuneState != T_AV) utgang = tuneStep();
  else if (!kjorer)      utgang = 0;
  else if (manuell)      utgang = manuellPct;
  else                   utgang = beregnPID(nivaaMm(), dt);

  // Responstid (90 %) etter endra settpunkt
  if (maalerSteg && kjorer && !manuell && tuneState == T_AV) {
    float steg = fabsf(stegTil - stegFra);
    if (fabsf(nivaaMm() - stegTil) <= 0.1f * steg) {
      Serial.printf(">>> Responstid (90 %%): %.1f s\n", (millis() - stegStart) / 1000.0f);
      maalerSteg = false;
    } else if (millis() - stegStart > 600000UL) {
      maalerSteg = false;
    }
  }

  owedMs += utgang / 100.0f * WINDOW_MS;
  if (utgang <= 0.0f) owedMs = 0;
  if (owedMs >= MIN_ON_MS) {
    onTimeMs = min((uint32_t)owedMs, WINDOW_MS);
    owedMs -= onTimeMs;
  } else {
    onTimeMs = 0;
  }
  skrivStatus();
}

void kjorPumpe() {
  uint32_t now = millis();
  if (now - windowStart >= WINDOW_MS) {
    windowStart = now;
    startVindu();
  }
  bool paa = kjorer && ((now - windowStart) < onTimeMs);
  digitalWrite(PUMP_PIN, paa ? HIGH : LOW);
}

// ===================== SENSORLESING =====================
// Kode for modus i CSV-loggen: 0 AV, 1 PID, 2 MANUELL, 3 AUTOTUNING
int modusKode() {
  if (tuneState != T_AV) return 3;
  if (!kjorer) return 0;
  return manuell ? 2 : 1;
}

void lesSensor() {
  uint8_t klar = 0;
  sensor.VL53L4CD_CheckForDataReady(&klar);
  if (!klar) return;
  sensor.VL53L4CD_ClearInterrupt();
  VL53L4CD_Result_t r;
  sensor.VL53L4CD_GetResult(&r);
  sisteSignal = millis();

  if (r.range_status != 0) { ugyldige++; return; }   // 0 = gyldig måling
  avstandFilt = median3(r.distance_mm);
  harMaaling  = true;

  if (refMm > 0 && (tuneState == T_RELE1 || tuneState == T_RELE2)) {
    float n = nivaaMm();
    cycMax = fmaxf(cycMax, n);
    cycMin = fminf(cycMin, n);
  }
  if (plotter && refMm > 0) {
    Serial.printf("nivaa:%.0f,settpunkt:%.0f,ut:%.0f\n", nivaaMm(), SP_MM, utgang);
  }
  if (csvLogg && refMm > 0) {
    Serial.printf("D,%lu,%.1f,%.1f,%.1f,%.3f,%.4f,%.3f,%d\n",
                  (unsigned long)millis(), SP_MM, nivaaMm(), utgang, KP, KI, KD, modusKode());
  }
}

void restartSensorVedBehov() {
  if (millis() - sisteSignal > 2000) {
    digitalWrite(PUMP_PIN, LOW);                     // aldri la pumpa gå medan sensoren restartar
    Serial.println("Sensoren svarer ikke - starter den pa nytt");
    if (!startSensor()) delay(500);
  }
}

// ===================== KOMMANDOAR =====================
void haandterKommando() {
  if (!Serial.available()) return;
  String s = Serial.readStringUntil('\n');
  s.trim();
  if (s.length() == 0) return;
  String lc = s; lc.toLowerCase();

  if (lc.startsWith("kp")) {
    KP = lc.substring(2).toFloat(); autoGain = false;
    Serial.printf("KP = %.3f (auto-forsterking AV)\n", KP);
  } else if (lc.startsWith("ki")) {
    KI = lc.substring(2).toFloat(); integral = 0; autoGain = false;
    Serial.printf("KI = %.4f (integral nullstilt, auto-forsterking AV)\n", KI);
  } else if (lc.startsWith("kd")) {
    KD = lc.substring(2).toFloat(); autoGain = false;
    Serial.printf("KD = %.3f (auto-forsterking AV)\n", KD);
  } else if (lc.startsWith("import")) {
    importer(s);
  } else {
    char  c = lc.charAt(0);
    float v = lc.substring(1).toFloat();

    if (c == 'n') {
      if (!harMaaling) Serial.println("Ingen gyldig maaling enno");
      else { refMm = avstandFilt; lagreTab(); Serial.printf("Referanse (tom tank) = %d mm\n", refMm); }
    } else if (c == 't') {
      refMm = (int)v; lagreTab(); Serial.printf("Referanse (tom tank) = %d mm\n", refMm);
    } else if (c == 's') {
      if (kjorer && !manuell && tuneState == T_AV && harMaaling && refMm > 0) {
        stegFra = nivaaMm(); stegTil = v;
        if (fabsf(stegTil - stegFra) >= 10.0f) { maalerSteg = true; stegStart = millis(); }
      }
      SP_MM = v;
      settGainsForSP(SP_MM);
      lagreTab();
      Serial.printf("Settpunkt = %.1f mm\n", SP_MM);
    } else if (c == 'g') {
      if (tuneState != T_AV) {
        avbrytTune("stoppa manuelt");
      } else if (kjorer) {
        kjorer = false; utgang = 0; onTimeMs = 0;
        digitalWrite(PUMP_PIN, LOW);
        Serial.println("Regulering AV");
      } else if (refMm <= 0) {
        Serial.println("Sett referanse forst (n eller t<mm>)");
      } else if (!harMaaling) {
        Serial.println("Ingen gyldig maaling enno");
      } else {
        settGainsForSP(SP_MM);
        integral = (autoGain && nPunkt > 0) ? biasNaa : 0.0f;
        dFilt = 0; harForrige = false; owedMs = 0;
        kjorer = true;
        windowStart = millis() - WINDOW_MS;
        Serial.println("Regulering PA");
      }
    } else if (c == 'o') {
      if (lc.length() == 1) { manuell = false; Serial.println("Modus: PID"); }
      else { manuell = true; manuellPct = constrain(v, 0.0f, 100.0f); Serial.printf("Modus: MANUELL %.0f %%\n", manuellPct); }
    } else if (c == 'a') {
      if (tuneState != T_AV) avbrytTune("stoppa manuelt");
      else startTune();
    } else if (c == 'r') {
      stil = constrain((int)v, 1, 3);
      for (int i = 0; i < nPunkt; i++) gainsFraKuTu(tab[i].ku, tab[i].tu, stil, tab[i].kp, tab[i].ki, tab[i].kd);
      lagreTab();
      Serial.printf("Stil = %s\n", stilNavn(stil));
      settGainsForSP(SP_MM);
    } else if (c == 'u') {
      autoGain = !autoGain;
      Serial.printf("Auto-forsterking %s\n", autoGain ? "PA" : "AV");
      if (autoGain) settGainsForSP(SP_MM);
    } else if (c == 'l') {
      skrivTab();
    } else if (c == 'e') {
      eksporter();
    } else if (c == 'c') {
      nPunkt = 0; lagreTab(); Serial.println("Tabellen er sletta");
    } else if (c == 'y') {
      HYST_MM = fmaxf(1.0f, v); Serial.printf("Hysterese = %.1f mm\n", HYST_MM);
    } else if (c == 'f') {
      RELE_HI_PCT = constrain(v, 10.0f, 100.0f); Serial.printf("Tuning-effekt = %.0f %%\n", RELE_HI_PCT);
    } else if (c == 'w') {
      WINDOW_MS = max(500L, (long)v); Serial.printf("Vindauge = %lu ms\n", (unsigned long)WINDOW_MS);
    } else if (c == 'm') {
      MIN_ON_MS = max(0L, (long)v);   Serial.printf("Minste pa-tid = %lu ms\n", (unsigned long)MIN_ON_MS);
    } else if (c == 'p') {
      plotter = !plotter;
    } else if (c == 'v') {
      // v = slå av/på, v1 = på, v0 = av
      csvLogg = (lc.length() == 1) ? !csvLogg : (v != 0);
      if (csvLogg) Serial.println("H,tid_ms,settpunkt_mm,niva_mm,utgang_pct,kp,ki,kd,modus");
      Serial.printf("CSV-logg %s\n", csvLogg ? "PA" : "AV");
    } else if (c == '?') {
      skrivParametre();
    } else {
      hjelp();
    }
  }
}

// ===================== SETUP / LOOP =====================
void setup() {
  pinMode(PUMP_PIN, OUTPUT);
  digitalWrite(PUMP_PIN, LOW);
  Serial.begin(115200);
  Serial.setTimeout(20);
  delay(1000);
  lastTab();
  while (!startSensor()) {
    Serial.println("Fant ikke sensoren - prover igjen...");
    delay(1000);
  }
  Serial.println("Sensor funnet");
  windowStart = millis();
  if (refMm > 0) Serial.printf("Lasta fra minnet: referanse %d mm, settpunkt %.0f mm. Sjekk at sensoren star likt (ellers skriv n).\n", refMm, SP_MM);
  settGainsForSP(SP_MM);
  skrivTab();
  hjelp();
}

void loop() {
  haandterKommando();
  lesSensor();
  kjorPumpe();
  restartSensorVedBehov();
  delay(20);
}
