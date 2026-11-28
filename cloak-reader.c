#include "illustrated-layout.h"
#include <input.h>
#include <stdio.h>
#include <stdint.h>

#ifdef NEXT_BANKED_READER
#define cloak_text_char banked_text_char
#define cloak_text_flush banked_text_flush
#define cloak_text_new_turn banked_text_new_turn
#endif

/* Leave the final column free so the terminal never wraps a line for us. */
#define LINE_WIDTH (CLOAK_TEXT_COLUMNS - 1)

static uint8_t column, lines, spaces, word_length;
static unsigned char word[LINE_WIDTH];
#ifdef NEXT_CLOAK_AUDIO
extern void next_audio_poll(void);

static void wait_for_key_state(uint8_t pressed)
{
    while ((in_inkey() != 0) != pressed) {
        next_audio_poll();
    }
}
#endif

static void page_if_full(uint8_t replay)
{
    if (lines < ACTIVE_TEXT_ROWS - 1) {
        return;
    }
    if (!replay) {
        fputs("[MORE]", stdout);
#ifdef NEXT_CLOAK_AUDIO
        wait_for_key_state(0);
        wait_for_key_state(1);
        wait_for_key_state(0);
#else
        in_wait_nokey();
        in_wait_key();
        in_wait_nokey();
#endif
    }
    /* This terminal's form feed clears only its clipped text window. */
    putchar(12);
    lines = 0;
    column = 0;
}

static void newline(uint8_t replay)
{
    page_if_full(replay);
    putchar('\n');
    column = 0;
    ++lines;
}

static void glyph(unsigned char ch, uint8_t replay)
{
    if (column == LINE_WIDTH) {
        newline(replay);
    }
    page_if_full(replay);
    putchar(ch);
    ++column;
}

static void emit_word(uint8_t replay)
{
    uint8_t i;
    if (!word_length) {
        return;
    }
    if (column && (uint16_t)column + spaces + word_length > LINE_WIDTH) {
        newline(replay);
        spaces = 0;
    }
    while (spaces) {
        glyph(' ', replay);
        --spaces;
    }
    for (i = 0; i < word_length; ++i) {
        glyph(word[i], replay);
    }
    word_length = 0;
}

void cloak_text_char(unsigned char ch, unsigned char replay)
{
    if (ch == '\n' || ch == '\r') {
        emit_word(replay);
        spaces = 0;
        newline(replay);
    } else if (ch == ' ' || ch == '\t') {
        emit_word(replay);
        if (spaces < LINE_WIDTH) {
            ++spaces;
        }
    } else {
        if (word_length == LINE_WIDTH) {
            emit_word(replay);
        }
        word[word_length++] = ch;
    }
}

void cloak_text_flush(unsigned char replay)
{
    emit_word(replay);
    while (spaces) {
        glyph(' ', replay);
        --spaces;
    }
}

void cloak_text_new_turn(void)
{
    column = 0;
    lines = 0;
    spaces = 0;
    word_length = 0;
}
