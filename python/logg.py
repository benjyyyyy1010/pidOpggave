"""
logg.py - logger data fra ESP32 og lagrer dem som CSV-fil

Bruk:
    python logg.py <navn> [port]

Eksempler:
    python logg.py p_forsok1 COM5
    python logg.py pid_forsok1 /dev/ttyACM0
    python logg.py pi_forsok1            (da får du velge port fra en liste)

Dataene lagres i data/<navn>.csv
Alt du skriver i terminalen blir sendt til ESP32, altså de samme
kommandoene som i Serial Monitor (t.d. kp2, ki0.05, s80, g).
Avslutt med Ctrl+C.

OBS: Lukk Serial Monitor i Arduino IDE først. Bare ett program om gangen
kan bruke porten.

Installasjon (én gang):
    pip install pyserial
"""

import os
import sys
import time
import threading

import serial
import serial.tools.list_ports

BAUD = 115200
OVERSKRIFT = "tid_s,settpunkt_mm,niva_mm,utgang_pct,kp,ki,kd,modus"


def velg_port():
    """Viser tilgjengelige porter og lar brukeren velge."""
    porter = list(serial.tools.list_ports.comports())
    if len(porter) == 0:
        print("Fant ingen serielle porter. Er ESP32 koblet til med USB?")
        sys.exit(1)
    if len(porter) == 1:
        print("Bruker port:", porter[0].device)
        return porter[0].device

    print("Tilgjengelige porter:")
    for nr in range(len(porter)):
        print(" ", nr, "-", porter[nr].device, "(" + porter[nr].description + ")")
    valg = input("Velg nummer: ")
    return porter[int(valg)].device


def send_kommandoer(port):
    """Kjører i en egen tråd: sender alt du skriver til ESP32."""
    while True:
        try:
            tekst = input()
        except EOFError:
            return
        port.write((tekst + "\n").encode("utf-8"))


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(1)

    navn = sys.argv[1]
    if len(sys.argv) >= 3:
        portnavn = sys.argv[2]
    else:
        portnavn = velg_port()

    os.makedirs("data", exist_ok=True)
    filnavn = os.path.join("data", navn + ".csv")
    if os.path.exists(filnavn):
        svar = input(filnavn + " finnes fra før. Overskrive? (j/n): ")
        if svar.lower() != "j":
            print("Avbrutt.")
            sys.exit(0)

    port = serial.Serial(portnavn, BAUD, timeout=0.2)
    print("Venter litt på at ESP32 skal starte ...")
    time.sleep(2)
    port.reset_input_buffer()

    # Tråd som sender det du skriver til ESP32
    traad = threading.Thread(target=send_kommandoer, args=(port,), daemon=True)
    traad.start()

    # Slå på CSV-utskrift i programmet (v1 = på, kan sendes flere ganger)
    port.write(b"v1\n")

    fil = open(filnavn, "w", encoding="utf-8")
    fil.write(OVERSKRIFT + "\n")

    antall = 0
    start_ms = None
    print("Logger til", filnavn, "- skriv kommandoer her, avslutt med Ctrl+C")
    print("(husk at referansen må være satt, ellers kommer det ingen data)")

    try:
        while True:
            rad = port.readline().decode("utf-8", errors="replace").strip()
            if rad == "":
                continue

            if rad.startswith("D,"):
                deler = rad.split(",")
                if len(deler) != 9:
                    continue          # ødelagt linje, hopper over
                if start_ms is None:
                    start_ms = int(deler[1])
                tid_s = (int(deler[1]) - start_ms) / 1000.0
                fil.write("%.2f,%s,%s,%s,%s,%s,%s,%s\n" % (
                    tid_s, deler[2], deler[3], deler[4],
                    deler[5], deler[6], deler[7], deler[8]))
                fil.flush()
                antall = antall + 1
            elif rad.startswith("H,"):
                pass                  # overskriftslinje fra ESP32, trengs ikke
            else:
                print(rad)            # statuslinjer og meldinger vises i terminalen

    except KeyboardInterrupt:
        print("\nAvslutter ...")
    except serial.SerialException:
        print("\nMistet kontakten med ESP32 (USB trukket ut?)")
    finally:
        try:
            port.write(b"v0\n")
            port.close()
        except serial.SerialException:
            pass
        fil.close()
        print("Lagret", antall, "datapunkter i", filnavn)


main()
