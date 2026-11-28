#ifndef ILLUSTRATED_LAYOUT_H
#define ILLUSTRATED_LAYOUT_H

#define CLOAK_PICTURE_HEIGHT 104
#define CLOAK_STATUS_ROW (CLOAK_PICTURE_HEIGHT / 8)
#define CLOAK_TEXT_ROWS (24 - CLOAK_STATUS_ROW - 1)
#ifdef NEXT_STANDALONE_BLORB
extern unsigned char picture_panel_hidden;
#define ACTIVE_STATUS_ROW (picture_panel_hidden ? 0 : CLOAK_STATUS_ROW)
#define ACTIVE_TEXT_ROWS (picture_panel_hidden ? 23 : CLOAK_TEXT_ROWS)
#else
#define ACTIVE_STATUS_ROW CLOAK_STATUS_ROW
#define ACTIVE_TEXT_ROWS CLOAK_TEXT_ROWS
#endif
#ifdef NEXT_NARROW_FONT
#define CLOAK_TEXT_COLUMNS 64
#else
#define CLOAK_TEXT_COLUMNS 32
#endif

void cloak_text_char(unsigned char ch, unsigned char replay);
void cloak_text_flush(unsigned char replay);
void cloak_text_new_turn(void);

#endif
