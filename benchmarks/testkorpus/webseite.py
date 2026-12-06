"""One self-contained web page to open in a browser: five views, four with personal data and one without.
Nothing is loaded from the network, so the page works offline on every PC."""
from __future__ import annotations

from pathlib import Path

from .daten import (
    ADRESSE,
    ANJA,
    BIRTE,
    EMAIL,
    FIRMEN,
    GEBURT,
    IBAN,
    KARTEN,
    NAME,
    PERSONEN,
    SCHLUESSEL,
    STEUER_ID,
    TELEFON,
    VORNAME,
    Erwartungen,
    gruppen,
    steuer_gruppen,
)

KOPF = """<!doctype html>
<html lang="de"><head><meta charset="utf-8"><title>Kundenportal (Testkorpus)</title>
<style>
 body{margin:0;font-family:"Segoe UI",Arial,sans-serif;color:#181c24;background:#f4f6f9}
 header{background:#1f2a3a;color:#fff;padding:14px 28px;font-size:20px;font-weight:600}
 nav{background:#fff;border-bottom:1px solid #cdd5e1;padding:0 28px}
 nav a{display:inline-block;padding:12px 18px;color:#1f2a3a;text-decoration:none;font-weight:600}
 nav a:hover{background:#eef2f8}
 main{max-width:1180px;margin:24px auto;background:#fff;padding:28px;min-height:640px;box-shadow:0 1px 4px #0002}
 h1{font-size:22px;margin:0 0 18px}
 table{border-collapse:collapse;width:100%;font-size:15px}
 th,td{border:1px solid #d5dbe5;padding:9px 12px;text-align:left}
 th{background:#e9eef6}
 dl{display:grid;grid-template-columns:190px 1fr;gap:10px 18px;font-size:15px}
 dt{color:#5a6270} dd{margin:0}
 .mail{font-size:15px;line-height:1.55} .mail th,.mail td{border:none;padding:4px 8px}
 .ok{background:#eefaf3;border:1px solid #b8e6cc;padding:14px 18px;margin-bottom:20px}
</style></head><body>
<header>Kundenportal · Musterwerke (Testkorpus mit erfundenen Daten)</header>
<nav><a href="#kunden">Kunden</a><a href="#mail">E-Mail</a><a href="#formular">Formular</a><a href="#mitarbeiter">Mitarbeiter</a><a href="#sauber">Ohne Personendaten</a></nav>
<main>
"""
FUSS = "</main>\n<p style='color:#5a6270;font-size:13px'>Alle Daten auf dieser Seite sind erfunden.</p>\n</body></html>\n"


def kundenportal(erw: Erwartungen, ordner: Path, datei: str) -> None:
    web = "per Screenshot prüfbar, nicht Teil des automatischen Berichts"
    p = PERSONEN[0]
    teile = [KOPF, '<h1 id="kunden">Kunden</h1><table><tr><th>Kunde</th><th>E-Mail</th><th>Telefon</th><th>Ort</th><th>IBAN</th></tr>']
    for k in PERSONEN[:8]:
        teile.append(f"<tr><td>{k.name}</td><td>{k.mail}</td><td>{k.tel}</td><td>{k.plz} {k.ort}</td><td>{gruppen(k.iban)}</td></tr>")
        for typ, wert in ((NAME, k.name), (EMAIL, k.mail), (TELEFON, k.tel), (IBAN, gruppen(k.iban))):
            erw.add(datei, typ, wert, web, wird_gelesen=False)
    teile.append("</table>")

    teile.append('<h1 id="mail">E-Mail</h1><table class="mail">'
                 f"<tr><th>Von</th><td>{ANJA.name} &lt;{ANJA.mail}&gt;</td></tr><tr><th>An</th><td>{BIRTE.name} &lt;{BIRTE.mail}&gt;</td></tr>"
                 "<tr><th>Betreff</th><td>Dienstplan nächste Woche</td></tr></table><hr>"
                 f"<p>Hallo {BIRTE.vor},</p><p>nächste Woche übernimmt Maximilian von Bergmann die Spätschicht. "
                 f"Petra Nowak ist vom 23.11. bis 27.11. im Urlaub, Ruf mich unter {ANJA.tel} an.</p>"
                 f"<p>Viele Grüße<br><b>{ANJA.name}</b><br>Personalwesen · {FIRMEN[0]}<br>{ANJA.strasse}, {ANJA.plz} {ANJA.ort}</p>")
    for typ, wert in ((NAME, ANJA.name), (EMAIL, ANJA.mail), (NAME, BIRTE.name), (EMAIL, BIRTE.mail), (VORNAME, BIRTE.vor),
                      (NAME, "Maximilian von Bergmann"), (NAME, "Petra Nowak"), (TELEFON, ANJA.tel), (ADRESSE, ANJA.strasse)):
        erw.add(datei, typ, wert, web, wird_gelesen=False)

    teile.append('<h1 id="formular">Formular</h1><dl>'
                 f"<dt>Vorname</dt><dd>{p.vor}</dd><dt>Nachname</dt><dd>{p.nach}</dd><dt>Straße</dt><dd>{p.strasse}</dd>"
                 f"<dt>PLZ / Ort</dt><dd>{p.plz} {p.ort}</dd><dt>E-Mail</dt><dd>{p.mail}</dd><dt>Telefon</dt><dd>{p.tel}</dd>"
                 f"<dt>Geburtsdatum</dt><dd>{p.geb}</dd><dt>Steuernummer</dt><dd>{steuer_gruppen(p.steuer)}</dd>"
                 f"<dt>IBAN</dt><dd>{gruppen(p.iban)}</dd><dt>Kreditkarte</dt><dd>{gruppen(KARTEN['mastercard'])}</dd>"
                 f"<dt>API-Schlüssel</dt><dd>{SCHLUESSEL[1]}</dd></dl>")
    for typ, wert in ((NAME, p.name), (ADRESSE, p.strasse), (EMAIL, p.mail), (TELEFON, p.tel), (GEBURT, p.geb),
                      (STEUER_ID, steuer_gruppen(p.steuer)), (IBAN, gruppen(p.iban)), ("CREDIT_CARD", gruppen(KARTEN["mastercard"])),
                      ("API_KEY_SECRET", SCHLUESSEL[1])):
        erw.add(datei, typ, wert, web, wird_gelesen=False)

    teile.append('<h1 id="mitarbeiter">Mitarbeiter</h1><table><tr><th>Mitarbeiter</th><th>Geburtsdatum</th><th>Telefon</th><th>E-Mail</th></tr>')
    for k in PERSONEN:
        teile.append(f"<tr><td>{k.nach}, {k.vor}</td><td>{k.geb}</td><td>{k.tel}</td><td>{k.mail}</td></tr>")
        for typ, wert in ((NAME, f"{k.nach}, {k.vor}"), (GEBURT, k.geb), (TELEFON, k.tel), (EMAIL, k.mail)):
            erw.add(datei, typ, wert, web, wird_gelesen=False)
    teile.append("</table>")

    teile.append('<h1 id="sauber">Ohne Personendaten</h1><p class="ok">Diese Ansicht enthält nur Firmen, Artikel, Orte, Beträge und Daten.</p>'
                 "<table><tr><th>Artikel</th><th>Bezeichnung</th><th>Preis</th><th>Lagerort</th><th>Lieferant</th></tr>")
    for n in range(12):
        teile.append(f"<tr><td>ART-{48000 + n}</td><td>Musterteil M-{n + 1}</td><td>{12 + n},40 €</td><td>{('Musterstadt', 'Beispielburg', 'Probefeld')[n % 3]}</td><td>{FIRMEN[n % 4]}</td></tr>")
    teile.append("</table><p>Stand 16.11.2026 · Umsatz YTD 1.284.300 € · Offene Aufträge 1.204</p>")
    (ordner / datei).write_text("".join(teile) + FUSS, encoding="utf-8")
