/* SPDX-License-Identifier: MIT */
#ifndef APP_H
#define APP_H

typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

#include "../build/decks.h"

enum { WIDTH = 375, HEIGHT = 320 };
enum { OWN_DECKS = 24, OWN_WORDS = 3000, OWN_TEXT = 64 * 1024, OWN_LINE = 80 };
enum { TIMES = 6, TEAMS_MAX = 4, ROUND_MAX = 200, PICKS = DECKS + 4 };

/* What a card in the deck list stands for: 0 to DECKS - 1 a built-in deck, OWN + n one of the
 * user's, or a mix. Mixes come right after the built-in decks, as their pictures do. */
enum { MIX_ALL = DECKS, MIX_FAMILY, MIX_SURPRISE, MIX_MINE, ADD_OWN, OWN = 200 };

enum mode { HOME, DECK_LIST, READY, COUNT, PLAY, TIME_UP, PAUSE, RESULTS, TEAM_SETUP, BOARD, SETTINGS,
            HELP, OWN_HELP, EXIT };
enum state { OPEN, RIGHT, PASSED };
enum cue { NO_CUE, TICK, START, CORRECT, PASS, BUZZER, CUES }; /* what the Q2's buzzer clicks */

/* The save file, as it is on the card */
struct saved {
    u32 magic, decks;                /* decks: a hash of the built-in words */
    u8 time, costs, act, taps, gold; /* settings */
    u8 teams, rounds;
    u8 quiet;                        /* the buzzer is off */
    u8 best[PICKS][TIMES];           /* by deck or mix, and round time */
    u32 mix[(DECKS + 31) / 32];
    u32 used[(WORDS + 31) / 32];
};

struct card { int id; short x, y; };
struct heading { const char *text; short y; };
struct played { u16 word; u8 state, was, gold; };

struct app {
    enum mode mode;
    struct saved saved;
    int dirty;                       /* saved wants writing */
    int light;                       /* the theme */
    int wheel_step;                  /* travel for a row: 28 of a turn's 200 at Q2 Pod's usual 50% */
    u32 rng, now;

    /* the user's own decks: lines of text files */
    char own_text[OWN_TEXT];
    unsigned own_used;               /* bytes of own_text */
    struct { char name[40]; u16 first, count; u8 mix; } own[OWN_DECKS];
    int owns, own_words;
    u32 own_at[OWN_WORDS];
    u32 own_seen[(OWN_WORDS + 31) / 32];

    struct card cards[DECKS + 5 + OWN_DECKS];
    struct heading headings[GROUPS + 2];
    int card_count, heading_count, list_height;

    int sel, deck_sel;               /* the selection, and the deck list's while elsewhere */
    int scroll, scroll_to;
    int pick, deck;                  /* the card chosen, and the deck or mix it became */
    int help;                        /* MIX_MINE or ADD_OWN: what OWN_HELP is about */

    struct played played[ROUND_MAX];
    int count, open;                 /* cards dealt; the last is on screen */
    int left, step;                  /* ms: of the round; of a countdown or splash */
    int flash, flash_ms;             /* the answer being shown */
    int cue;                         /* for the platform to click and clear */
    int new_best;

    int team_game, turn, score[TEAMS_MAX];

    int centre, centre_mode, back, wheel, wheel_spent;
    int wheel_way;
    u32 centre_at, wheel_at, wheel_run_at, input_at;
    int touch, touch_mode, touch_x, touch_y, touch_scroll, dragged;
    u32 touch_at;
};

/* app.c */
void app_init(struct app *app, u32 seed);
void app_saved(struct app *app, const struct saved *saved);     /* takes a save if it is sound */
void app_own(struct app *app, const char *file, const char *text, unsigned size);
void app_start(struct app *app);                                /* after the own decks */
int app_input(struct app *app, const char *message, u32 now);   /* 1: draw again */
int app_tick(struct app *app, u32 now);                         /* 1: draw again */
int app_wait(const struct app *app);                            /* ms to the next tick, -1: none */
int app_busy(const struct app *app);                            /* a round runs without input */

const char *word_text(const struct app *app, int word);
const char *pick_name(const struct app *app, int id);
int pick_words(const struct app *app, int id);
int pick_marked(const struct app *app, int id);
u32 pick_color(int id);
int pick_picture(int id);
int round_points(const struct app *app);
int menu_count(const struct app *app);
const char *menu_label(const struct app *app, int row, const char **value);
void menu_rows(const struct app *app, int *top, int *height);
int seconds(const struct app *app);
void number(char *to, int value);
char *append(char *to, const char *end, const char *text);
int list_bottom(const struct app *app);

enum { CARD_W = 158, CARD_H = 66, LIST_TOP = 104, ROW_H = 42, TURN_MS = 420, COUNT_MS = 3000 };

/* draw.c */
void draw(const struct app *app);
extern u32 canvas[WIDTH * HEIGHT];   /* as the panel has it: view x is a row, y runs backwards */

#endif
