"""
plott.py - lager grafer og regner ut nøkkeltall fra loggfiler (CSV fra logg.py)

Bruk:
    python plott.py data/p.csv data/pi.csv data/pid.csv

For hver fil:
  - lages en graf med nivå, settpunkt og pumpeutgang  ->  grafer/<navn>.png
  - finnes siste steg i settpunktet, og disse tallene regnes ut:
        stigetid (10-90 %), oversving, innsvingingstid og stasjonært avvik
Til slutt lages
  - en sammenlikningsgraf med alle filene  ->  grafer/sammenlikning.png
  - en tabell i markdown som kan limes rett inn i README.md

Installasjon (én gang):
    pip install matplotlib
"""

import csv
import os
import sys

import matplotlib.pyplot as plt

# ---------- Innstillinger (kan justeres) ----------
MIN_STEG_MM = 5.0      # minste endring i settpunkt som regnes som et steg
TOLERANSE_MM = 3.0     # innsvingingstid: nivået skal holde seg innenfor +/- dette
SLUTT_VINDU_S = 30.0   # sluttverdien er snittet av de siste sekundene i loggen
FOER_VINDU_S = 5.0     # startnivået er snittet av sekundene rett før steget
GLATT_N = 5            # nøkkeltallene regnes på glidende snitt over så mange målinger


def les_csv(filnavn):
    """Leser en CSV-fil fra logg.py og returnerer en ordbok med lister."""
    data = {"tid": [], "sp": [], "niva": [], "ut": [],
            "kp": [], "ki": [], "kd": [], "modus": []}
    fil = open(filnavn, encoding="utf-8")
    leser = csv.DictReader(fil)
    for rad in leser:
        data["tid"].append(float(rad["tid_s"]))
        data["sp"].append(float(rad["settpunkt_mm"]))
        data["niva"].append(float(rad["niva_mm"]))
        data["ut"].append(float(rad["utgang_pct"]))
        data["kp"].append(float(rad["kp"]))
        data["ki"].append(float(rad["ki"]))
        data["kd"].append(float(rad["kd"]))
        data["modus"].append(int(rad["modus"]))
    fil.close()
    return data


def glatt(liste, n):
    """Glidende snitt over de n siste verdiene (demper målestøy før vi regner nøkkeltall)."""
    resultat = []
    for i in range(len(liste)):
        fra = max(0, i - n + 1)
        sum_ = 0.0
        for j in range(fra, i + 1):
            sum_ = sum_ + liste[j]
        resultat.append(sum_ / (i + 1 - fra))
    return resultat


def finn_steg(sp):
    """Finner indeksen til det SISTE steget i settpunktet. None hvis det ikke er noe steg."""
    siste = None
    for i in range(1, len(sp)):
        if abs(sp[i] - sp[i - 1]) >= MIN_STEG_MM:
            siste = i
    return siste


def regulatortype(kp, ki, kd):
    """Gir navnet P, PI, PD eller PID ut fra hvilke ledd som er i bruk."""
    if ki > 0 and kd > 0:
        return "PID"
    if ki > 0:
        return "PI"
    if kd > 0:
        return "PD"
    return "P"


def analyser(data):
    """Regner ut nøkkeltall for stegresponsen. Returnerer None hvis det ikke finnes noe steg."""
    tid = data["tid"]
    sp = data["sp"]
    niva = glatt(data["niva"], GLATT_N)

    i_steg = finn_steg(sp)
    if i_steg is None:
        return None
    t_steg = tid[i_steg]
    maal = sp[i_steg]

    # Startnivå = snitt av nivået rett før steget
    sum_start = 0.0
    antall = 0
    for i in range(i_steg):
        if tid[i] >= t_steg - FOER_VINDU_S:
            sum_start = sum_start + niva[i]
            antall = antall + 1
    if antall > 0:
        start = sum_start / antall
    else:
        start = niva[i_steg]

    steg = maal - start
    if abs(steg) < MIN_STEG_MM:
        return None

    # Sluttverdi = snitt av de siste sekundene i loggen
    sum_slutt = 0.0
    antall = 0
    for i in range(len(tid)):
        if tid[i] >= tid[-1] - SLUTT_VINDU_S and tid[i] > t_steg:
            sum_slutt = sum_slutt + niva[i]
            antall = antall + 1
    if antall == 0:
        return None
    sluttverdi = sum_slutt / antall

    # Stigetid og oversving (brøk f = hvor stor andel av steget som er tatt)
    t10 = None
    t90 = None
    maks_f = 0.0
    for i in range(i_steg, len(tid)):
        f = (niva[i] - start) / steg
        t_rel = tid[i] - t_steg
        if t10 is None and f >= 0.1:
            t10 = t_rel
        if t90 is None and f >= 0.9:
            t90 = t_rel
        if f > maks_f:
            maks_f = f
    stigetid = None
    if t10 is not None and t90 is not None:
        stigetid = t90 - t10
    oversving = max(0.0, (maks_f - 1.0) * 100.0)

    # Innsvingingstid: siste gang nivået var utenfor sluttverdi +/- toleranse
    siste_ute = None
    for i in range(i_steg, len(tid)):
        if abs(niva[i] - sluttverdi) > TOLERANSE_MM:
            siste_ute = i
    if siste_ute is None:
        innsving = 0.0
    elif siste_ute >= len(tid) - 3:
        innsving = None          # ikke kommet til ro før loggen sluttet
    else:
        innsving = tid[siste_ute] - t_steg

    varsler = []
    if tid[-1] - t_steg < 2 * SLUTT_VINDU_S:
        varsler.append("loggen er kort etter steget - sluttverdien er usikker")
    if innsving is None:
        varsler.append("nivået kom ikke til ro innenfor +/- %.0f mm" % TOLERANSE_MM)

    return {"i_steg": i_steg, "t_steg": t_steg, "start": start, "maal": maal,
            "sluttverdi": sluttverdi, "avvik": maal - sluttverdi,
            "stigetid": stigetid, "oversving": oversving,
            "innsving": innsving, "varsler": varsler}


def tekst(verdi, enhet, desimaler, hvis_none="-"):
    """Pen tekst til tabellen. None blir til hvis_none."""
    if verdi is None:
        return hvis_none
    return ("%." + str(desimaler) + "f") % verdi


def tegn_en(navn, data, res, filnavn_png):
    """Tegner nivå, settpunkt og utgang for ett forsøk."""
    if res is None:
        t0 = 0.0
    else:
        t0 = res["t_steg"]
    tid = []
    for t in data["tid"]:
        tid.append(t - t0)

    kp = data["kp"][-1]
    ki = data["ki"][-1]
    kd = data["kd"][-1]
    tittel = "%s - %s (Kp=%g, Ki=%g, Kd=%g)" % (navn, regulatortype(kp, ki, kd), kp, ki, kd)

    figur, (ax1, ax2) = plt.subplots(2, 1, sharex=True, figsize=(9, 6),
                                     gridspec_kw={"height_ratios": [3, 1]})
    ax1.plot(tid, data["niva"], label="Nivå (målt)")
    ax1.plot(tid, data["sp"], "--", label="Settpunkt")
    if res is not None:
        ax1.axhline(res["sluttverdi"], color="gray", linestyle=":", label="Sluttverdi")
    ax1.set_ylabel("Nivå over tom tank [mm]")
    ax1.set_title(tittel)
    ax1.grid(True)
    ax1.legend(loc="best")

    ax2.plot(tid, data["ut"], color="tab:green")
    ax2.set_ylabel("Pumpe [%]")
    if res is not None:
        ax2.set_xlabel("Tid etter steg i settpunkt [s]")
    else:
        ax2.set_xlabel("Tid [s]")
    ax2.set_ylim(-5, 105)
    ax2.grid(True)

    figur.tight_layout()
    figur.savefig(filnavn_png, dpi=150)


def main():
    filer = sys.argv[1:]
    if len(filer) == 0:
        print(__doc__)
        sys.exit(1)

    os.makedirs("grafer", exist_ok=True)

    alle = []        # (navn, data, resultat)
    for filnavn in filer:
        navn = os.path.splitext(os.path.basename(filnavn))[0]
        data = les_csv(filnavn)
        if len(data["tid"]) < 10:
            print(filnavn, ": for få datapunkter, hopper over")
            continue
        res = analyser(data)
        if res is None:
            print(filnavn, ": fant ikke noe steg i settpunktet (minst %.0f mm). "
                  "Tegner grafen uten nøkkeltall." % MIN_STEG_MM)
        else:
            for v in res["varsler"]:
                print(filnavn, ": OBS,", v)
        tegn_en(navn, data, res, os.path.join("grafer", navn + ".png"))
        alle.append((navn, data, res))

    if len(alle) == 0:
        sys.exit(1)

    # ---------- Sammenlikningsgraf ----------
    plt.figure(figsize=(9, 5))
    for navn, data, res in alle:
        if res is None:
            t0 = 0.0
        else:
            t0 = res["t_steg"]
        tid = []
        for t in data["tid"]:
            tid.append(t - t0)
        kp = data["kp"][-1]
        ki = data["ki"][-1]
        kd = data["kd"][-1]
        etikett = "%s (Kp=%g, Ki=%g, Kd=%g)" % (regulatortype(kp, ki, kd), kp, ki, kd)
        plt.plot(tid, data["niva"], label=etikett)
    forste_data = alle[0][1]
    forste_res = alle[0][2]
    if forste_res is None:
        t0 = 0.0
    else:
        t0 = forste_res["t_steg"]
    sp_tid = []
    for t in forste_data["tid"]:
        sp_tid.append(t - t0)
    plt.plot(sp_tid, forste_data["sp"], "k--", label="Settpunkt")
    if forste_res is not None:
        plt.xlim(left=-60)           # vis bare det siste minuttet før steget
    plt.xlabel("Tid etter steg i settpunkt [s]")
    plt.ylabel("Nivå over tom tank [mm]")
    plt.title("Sammenlikning av regulatorene")
    plt.grid(True)
    plt.legend(loc="best")
    plt.tight_layout()
    plt.savefig(os.path.join("grafer", "sammenlikning.png"), dpi=150)

    # ---------- Tabell i markdown ----------
    print()
    print("| Forsøk | Type | Kp | Ki | Kd | Stigetid 10-90 % [s] | Oversving [%] "
          "| Innsvingingstid [s] | Stasjonært avvik [mm] |")
    print("|---|---|---|---|---|---|---|---|---|")
    for navn, data, res in alle:
        kp = data["kp"][-1]
        ki = data["ki"][-1]
        kd = data["kd"][-1]
        typ = regulatortype(kp, ki, kd)
        if res is None:
            print("| %s | %s | %g | %g | %g | - | - | - | - |" % (navn, typ, kp, ki, kd))
        else:
            print("| %s | %s | %g | %g | %g | %s | %s | %s | %s |" % (
                navn, typ, kp, ki, kd,
                tekst(res["stigetid"], "s", 1, "nådde ikke 90 %"),
                tekst(res["oversving"], "%", 1),
                tekst(res["innsving"], "s", 0, "ikke til ro"),
                tekst(res["avvik"], "mm", 1)))
    print()
    print("Grafer er lagret i mappen grafer/")

    plt.show()


main()
