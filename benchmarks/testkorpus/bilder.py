"""Which screens go into which corpus folder."""
from __future__ import annotations

from pathlib import Path

from . import apps_leak, apps_leak_erweitert, apps_leak_gross, kontrollen
from . import bilder_formulare as formular
from . import bilder_tabellen as tabelle_bilder
from .daten import Erwartungen

ORDNER = {1: "01_Screenshots", 4: "04_Ohne_Personendaten"}
# (folder number, file name, drawing function)
BILDER = [
    (1, "S1_ERP_Zeitbuchungen.png", tabelle_bilder.s1_zeitbuchungen),
    (1, "S2_Outlook_Posteingang.png", tabelle_bilder.s2_outlook),
    (1, "S3_Chat_Verlauf.png", formular.s3_chat),
    (1, "S4_Kundenprofil_Webformular.png", formular.s4_kundenprofil),
    (1, "S5_Dienstplan_Klinik.png", tabelle_bilder.s5_dienstplan),
    (1, "S6_Kontaktkarte.png", formular.s6_kontaktkarte),
    (1, "S7_HR_Personalakte.png", formular.s7_personalakte),
    (1, "S8_Adressetiketten.png", tabelle_bilder.s8_adressetiketten),
    (1, "S9_E-Mail_Signatur.jpg", tabelle_bilder.s9_signatur_jpg),
    (1, "S10_Support_Ticket_klein.png", formular.s10_ticket),
    (1, "S11_Namensliste_im_Satz.png", formular.s11_namensliste),
    (1, "S13_HR_Liste_englisch.png", tabelle_bilder.s13_englisch),
    (1, "S14_Lernen_Chat_klein_A.png", formular.s14_lernchat),
    (1, "S15_Lernen_Chat_klein_B_verschoben.png", lambda e, o, d: formular.s14_lernchat(e, o, d, 6, 4)),
    (1, "S16_IDE_Terminal_Build.png", apps_leak.s16_ide_terminal),
    (1, "S17_Banking_Webportal.png", apps_leak.s17_banking_portal),
    (1, "S18_Cloud_Freigabe_Dialog.png", apps_leak.s18_cloud_share),
    (1, "S19_Messenger_Zitat.png", apps_leak.s19_messenger_zitat),
    (1, "S20_Dokument_Ansicht_Kommentare.png", apps_leak.s20_dokument_viewer),
    (1, "S21_Zugangsdialog.png", apps_leak.s21_zugangsdialog),
    (1, "S22_Helpdesk_Ticket.png", apps_leak_erweitert.s22_helpdesk_ticket),
    (1, "S23_Kalender_Wochensicht.png", apps_leak_erweitert.s23_kalender_woche),
    (1, "S24_CRM_Kundenakte.png", apps_leak_erweitert.s24_crm_kundenakte),
    (1, "S25_Git_Historie.png", apps_leak_erweitert.s25_git_historie),
    (1, "S26_Praesentation_Folie.png", apps_leak_gross.s26_praesentation_folie),
    (1, "S27_Videokonferenz.png", apps_leak_gross.s27_videokonferenz),
    (1, "S28_Tabelle_gezoomt.png", apps_leak_gross.s28_tabelle_gezoomt),
    (4, "C1_Dashboard_Umsatz.png", kontrollen.c1_dashboard),
    (4, "C2_Artikelliste.png", kontrollen.c2_artikelliste),
    (4, "C4_SAP_Transaktion.png", kontrollen.c4_sap),
    (4, "C5_Logdatei_Zeilen.png", kontrollen.c5_log),
    (4, "C6_Kreditrechner.png", apps_leak.c6_kreditrechner),
    (4, "C7_Explorer_Ordneransicht.png", apps_leak_erweitert.c7_explorer_ohne_daten),
]


def alle_bilder(erw: Erwartungen, basis: Path) -> None:
    """Draws every screen into basis/<folder>; the relative path is also the key in ERWARTET.json."""
    for gruppe, name, funktion in BILDER:
        (basis / ORDNER[gruppe]).mkdir(parents=True, exist_ok=True)
        funktion(erw, basis, f"{ORDNER[gruppe]}/{name}")
