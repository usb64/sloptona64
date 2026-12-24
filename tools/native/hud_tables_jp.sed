# The Japanese HUD's tables out of its hud_data.h, renamed to stand beside the other country's (Makefile, game/hud.c).
/ nm_hud_sheets\[/s/nm_hud_sheets/nm_hud_sheets_jp/p
/ nm_hud_sheet_banks\[/s/nm_hud_sheet_banks/nm_hud_sheet_banks_jp/p
/ nm_hud_sprites\[/,/^};/{
s/nm_hud_sprites/nm_hud_sprites_jp/
p
}
s/.*NM_HUD_REVERSE_X=\([0-9]*\).*/enum { NM_HUD_REVERSE_X_JP = \1 };/p
