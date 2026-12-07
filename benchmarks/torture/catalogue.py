"""The 30 patterns of the torture suite, in presentation order."""

from __future__ import annotations

from .scene import TortureScene
from .scenes_01_08 import (
    p01_erp_blue_selected_row_split_pane,
    p02_winforms_tahoma11_box_tree,
    p03_jpeg70_urlaubsplaner,
    p04_dpi125_blur_hr_web_app,
    p05_excel_gridlines_payroll,
    p06_ultra_tight_crop_196x380,
    p07_dark_ide_git_blame_code,
    p08_german_invoice_address_block,
)
from .scenes_09_16 import (
    p09_email_reply_chain_coref,
    p10_teams_dark_roster_avatars,
    p11_sap_classic_beleg,
    p12_medical_lab_report,
    p13_jira_kanban_board,
    p14_helpdesk_ticket_form,
    p15_zebra_crm_mixed_table,
    p16_stacked_vertical_form,
)
from .scenes_17_24 import (
    p17_isolated_first_names_safe_rule,
    p18_honorific_single_surname_review,
    p19_eu_diacritics_roster,
    p20_mixed_3level_org_tree,
    p21_window_title_and_status_bar,
    p22_all_caps_shipping_manifest,
    p23_modal_dialog_popup,
    p24_trap_german_capital_nouns,
)
from .scenes_25_30 import (
    p25_trap_cities_hotels_brands,
    p26_trap_software_architecture,
    p27_dense_16col_shift_matrix,
    p28_banking_payment_grid,
    p29_tiny10px_verdana_list,
    p30_hidpi_26px_4k_card,
)


def build_all_30_scenes() -> list[TortureScene]:
    return [
        p01_erp_blue_selected_row_split_pane(),
        p02_winforms_tahoma11_box_tree(),
        p03_jpeg70_urlaubsplaner(),
        p04_dpi125_blur_hr_web_app(),
        p05_excel_gridlines_payroll(),
        p06_ultra_tight_crop_196x380(),
        p07_dark_ide_git_blame_code(),
        p08_german_invoice_address_block(),
        p09_email_reply_chain_coref(),
        p10_teams_dark_roster_avatars(),
        p11_sap_classic_beleg(),
        p12_medical_lab_report(),
        p13_jira_kanban_board(),
        p14_helpdesk_ticket_form(),
        p15_zebra_crm_mixed_table(),
        p16_stacked_vertical_form(),
        p17_isolated_first_names_safe_rule(),
        p18_honorific_single_surname_review(),
        p19_eu_diacritics_roster(),
        p20_mixed_3level_org_tree(),
        p21_window_title_and_status_bar(),
        p22_all_caps_shipping_manifest(),
        p23_modal_dialog_popup(),
        p24_trap_german_capital_nouns(),
        p25_trap_cities_hotels_brands(),
        p26_trap_software_architecture(),
        p27_dense_16col_shift_matrix(),
        p28_banking_payment_grid(),
        p29_tiny10px_verdana_list(),
        p30_hidpi_26px_4k_card(),
    ]
