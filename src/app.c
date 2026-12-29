/* SPDX-License-Identifier: MIT
 * Charades: the rules, the menus and the controls. No libc, no clock and no files of its own. */
#include "app.h"

enum { KEY_RETURN = 170, KEY_CENTRE = 218, WHEEL_PASS = 60, WHEEL_REST_MS = 250,
       HOLD_MS = 500, TAP_MS = 700, TAP_PX = 18, SPLASH_MS = 1300, MAGIC = 0x31484351 };

static const short times[TIMES] = {30, 60, 90, 120, 180, 0};

/* ---- small things ---- */

static u32 random_next(struct app *app)
{
    u32 x = app->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return app->rng = x;
}

static int same(const char *a, const char *b)
{
    while (*a && *a == *b)
        ++a, ++b;
    return *a == *b;
}

char *append(char *to, const char *end, const char *text)
{
    while (*text && to + 1 < end)
        *to++ = *text++;
    *to = 0;
    return to;
}

void number(char *to, int value)
{
    char digits[12];
    int n = 0;
    if (value < 0)
        *to++ = '-', value = -value;
    do
        digits[n++] = (char)('0' + value % 10);
    while (value /= 10);
    while (n)
        *to++ = digits[--n];
    *to = 0;
}

static int bit(const u32 *bits, int n) { return bits[n / 32] >> (n % 32) & 1; }
static void set_bit(u32 *bits, int n) { bits[n / 32] |= 1u << (n % 32); }
static void clear_bit(u32 *bits, int n) { bits[n / 32] &= ~(1u << (n % 32)); }

static u32 decks_hash(void)
{
    u32 h = 2166136261u;
    for (unsigned i = 0; i < sizeof deck_text; ++i)
        h = (h ^ (u8)deck_text[i]) * 16777619u;
    return h;
}

/* ---- decks ---- */

const char *word_text(const struct app *app, int word)
{
    return word < WORDS ? deck_text + deck_word[word] : app->own_text + app->own_at[word - WORDS];
}

const char *pick_name(const struct app *app, int id)
{
    switch (id) {
    case MIX_ALL: return "Everything";
    case MIX_FAMILY: return "Family Mix";
    case MIX_SURPRISE: return "Surprise Me";
    case MIX_MINE: return "My Mix";
    case ADD_OWN: return "Add Your Own";
    }
    return id >= OWN ? app->own[id - OWN].name : deck_info[id].name;
}

u32 pick_color(int id)
{
    return id < DECKS ? group_info[deck_info[id].group].color : id < ADD_OWN ? 0x5b4bb7 : 0x44506b;
}

int pick_picture(int id) { return id >= OWN ? ADD_OWN : id; }

int pick_marked(const struct app *app, int id)
{
    return id < DECKS ? bit(app->saved.mix, id) : id >= OWN ? app->own[id - OWN].mix : 0;
}

/* Is a real deck part of what was picked? */
static int within(const struct app *app, int pick, int id)
{
    switch (pick) {
    case MIX_ALL: return 1;
    case MIX_FAMILY: return id < DECKS && deck_info[id].kids;
    case MIX_MINE: return pick_marked(app, id);
    }
    return pick == id;
}

static int deck_at(const struct app *app, int n) /* the nth real deck, or -1 */
{
    return n < DECKS ? n : n < DECKS + app->owns ? OWN + n - DECKS : -1;
}

static void deck_range(const struct app *app, int id, int *first, int *count)
{
    if (id >= OWN)
        *first = WORDS + app->own[id - OWN].first, *count = app->own[id - OWN].count;
    else
        *first = deck_info[id].first, *count = deck_info[id].count;
}

int pick_words(const struct app *app, int id)
{
    int total = 0, first, count;
    if (id == MIX_SURPRISE || id == ADD_OWN)
        return 0;
    for (int n = 0, deck; (deck = deck_at(app, n)) >= 0; ++n)
        if (within(app, id, deck))
            deck_range(app, deck, &first, &count), total += count;
    return total;
}

static int word_used(const struct app *app, int word)
{
    return word < WORDS ? bit(app->saved.used, word) : bit(app->own_seen, word - WORDS);
}

/* The same word can be in several decks: once played, it is played in all of them. */
static void use_word(struct app *app, int word)
{
    const char *text = word_text(app, word);
    for (int i = 0; i < WORDS; ++i)
        if (same(deck_text + deck_word[i], text))
            set_bit(app->saved.used, i);
    for (int i = 0; i < app->own_words; ++i)
        if (same(app->own_text + app->own_at[i], text))
            set_bit(app->own_seen, i);
    app->dirty = 1;
}

static int in_round(const struct app *app, int word)
{
    for (int i = 0; i < app->count; ++i)
        if (same(word_text(app, app->played[i].word), word_text(app, word)))
            return 1;
    return 0;
}

/* Counts the picked decks' unplayed words, or finds the nth of them. */
static int fresh_word(const struct app *app, int nth)
{
    int found = 0, first, count;
    for (int n = 0, deck; (deck = deck_at(app, n)) >= 0; ++n) {
        if (!within(app, app->deck, deck))
            continue;
        deck_range(app, deck, &first, &count);
        for (int w = first; w < first + count; ++w)
            if (!word_used(app, w) && found++ == nth)
                return w;
    }
    return nth < 0 ? found : -1;
}

/* Every word has been played: start the decks over, apart from this round's. */
static void reshuffle(struct app *app)
{
    int first, count;
    for (int n = 0, deck; (deck = deck_at(app, n)) >= 0; ++n) {
        if (!within(app, app->deck, deck))
            continue;
        deck_range(app, deck, &first, &count);
        for (int w = first; w < first + count; ++w)
            if (!in_round(app, w)) {
                if (w < WORDS)
                    clear_bit(app->saved.used, w);
                else
                    clear_bit(app->own_seen, w - WORDS);
            }
    }
}

static int deal(struct app *app)
{
    app->open = 0;
    if (app->count == ROUND_MAX)
        return 0;
    int left = fresh_word(app, -1);
    if (!left) {
        reshuffle(app);
        left = fresh_word(app, -1);
    }
    if (!left)
        return 0;
    int word = fresh_word(app, (int)(random_next(app) % (u32)left));
    u8 gold = app->saved.gold && random_next(app) % 8 == 0;
    app->played[app->count++] = (struct played){(u16)word, OPEN, OPEN, gold};
    use_word(app, word);
    return app->open = 1;
}

/* A deck of the user's: one word or phrase a line, "# Name" on the first for a title. */
void app_own(struct app *app, const char *file, const char *text, unsigned size)
{
    if (app->owns == OWN_DECKS)
        return;
    int slot = app->owns;
    char *name = app->own[slot].name, *name_end = name + sizeof app->own[slot].name;
    char *p = append(name, name_end, file);
    if (p - name > 4 && p[-4] == '.')
        p[-4] = 0;
    int first = app->own_words, titled = 0;
    unsigned i = size >= 3 && (u8)text[0] == 0xef && (u8)text[1] == 0xbb && (u8)text[2] == 0xbf ? 3 : 0;
    while (i < size) {
        unsigned a = i;
        while (i < size && text[i] != '\n' && text[i] != '\r')
            ++i;
        unsigned b = i;
        ++i;
        while (a < b && (u8)text[a] <= ' ')
            ++a;
        while (b > a && (u8)text[b - 1] <= ' ')
            --b;
        if (a == b)
            continue;
        if (text[a] == '#') {
            for (++a; a < b && text[a] == ' ';)
                ++a;
            if (!titled && a < b && app->own_words == first) {
                char *to = name;
                while (a < b && to + 1 < name_end)
                    *to++ = text[a++];
                while (a < b && to > name && ((u8)text[a] & 0xc0) == 0x80) { /* not half a letter */
                    --to;
                    --a;
                }
                *to = 0;
                titled = 1;
            }
            continue;
        }
        if (b - a > OWN_LINE || app->own_words == OWN_WORDS || app->own_used + b - a + 1 > OWN_TEXT)
            continue;
        u32 at = app->own_used;
        while (a < b) {
            char c = text[a++];
            app->own_text[app->own_used++] = (u8)c < ' ' ? ' ' : c;
        }
        app->own_text[app->own_used++] = 0;
        int twice = 0;
        for (int w = first; w < app->own_words && !twice; ++w)
            twice = same(app->own_text + app->own_at[w], app->own_text + at);
        if (twice)
            app->own_used = at;
        else
            app->own_at[app->own_words++] = at;
    }
    if (app->own_words == first)
        return;
    app->own[slot].first = (u16)first;
    app->own[slot].count = (u16)(app->own_words - first);
    app->owns++;
}

/* ---- the deck list ---- */

enum { MARGIN = 23, GAP = 13 };

static int lay_heading(struct app *app, const char *text, int y)
{
    app->headings[app->heading_count++] = (struct heading){text, (short)y};
    return y + 34;
}

static void lay_card(struct app *app, int id, int column, int y)
{
    app->cards[app->card_count++] =
        (struct card){id, (short)(MARGIN + column * (CARD_W + GAP)), (short)y};
}

static void lay_out(struct app *app)
{
    app->card_count = app->heading_count = 0;
    int y = lay_heading(app, "Mixes", 22), column = 0;
    for (int id = MIX_ALL; id <= MIX_MINE; ++id, column ^= 1) {
        lay_card(app, id, column, y);
        y += column * (CARD_H + GAP);
    }
    for (int g = 0; g < GROUPS; ++g) {
        if (column)
            y += CARD_H + GAP;
        y = lay_heading(app, group_info[g].name, y + 6);
        column = 0;
        for (int id = 0; id < DECKS; ++id)
            if (deck_info[id].group == g) {
                lay_card(app, id, column, y);
                y += column * (CARD_H + GAP);
                column ^= 1;
            }
    }
    if (column)
        y += CARD_H + GAP;
    y = lay_heading(app, "Your Decks", y + 6);
    column = 0;
    for (int i = 0; i <= app->owns; ++i, column ^= 1) {
        lay_card(app, i < app->owns ? OWN + i : ADD_OWN, column, y);
        y += column * (CARD_H + GAP);
    }
    if (column)
        y += CARD_H + GAP;
    app->list_height = y + 20;
}

int list_bottom(const struct app *app)
{
    if (app->mode == DECK_LIST)
        return app->list_height - HEIGHT;
    int bottom = LIST_TOP + menu_count(app) * ROW_H + 26 - HEIGHT;
    return bottom > 0 ? bottom : 0;
}

static void show_selected(struct app *app)
{
    int to = app->mode == DECK_LIST ? app->cards[app->sel].y + CARD_H / 2 - HEIGHT / 2
                                    : (app->sel - 2) * ROW_H;
    int bottom = list_bottom(app);
    app->scroll_to = to > bottom ? bottom : to;
    if (app->scroll_to < 0)
        app->scroll_to = 0;
}

/* ---- menus ---- */

int seconds(const struct app *app) { return times[app->saved.time]; }

static const char *time_name(int i)
{
    static const char *const names[TIMES] = {"30 s", "60 s", "90 s", "2 min", "3 min", "No limit"};
    return names[i];
}

int menu_count(const struct app *app)
{
    switch (app->mode) {
    case HOME: return 4;
    case PAUSE: return 3;
    case RESULTS: return (app->team_game ? 1 : 2) + app->count;
    case TEAM_SETUP: return 3;
    case BOARD: return app->turn < app->saved.teams * app->saved.rounds ? 3 : 2;
    case SETTINGS: return 7;
    default: return 0;
    }
}

const char *menu_label(const struct app *app, int row, const char **value)
{
    static const char *const digits[] = {"0", "1", "2", "3", "4", "5"};
    static const char *const home[] = {"Play", "Teams", "Settings", "How to Play"};
    static const char *const pause[] = {"Resume", "End Round", "Leave Round"};
    static const char *const board[] = {"Next Turn", "Change Deck", "End Game"};
    static const char *const over[] = {"Play Again", "Done"};
    static const char *const again[] = {"Play Again", "Pick a Deck"};
    static const char *const setup[] = {"Teams", "Rounds", "Pick a Deck"};
    static const char *const settings[] = {"Round Time", "Clues", "Passing", "Golden Cards",
                                           "Screen Taps", "Buzzer", "Reset Played Words"};
    *value = 0;
    switch (app->mode) {
    case HOME: return home[row];
    case PAUSE: return pause[row];
    case RESULTS: return app->team_game ? "Scoreboard" : again[row];
    case BOARD: return menu_count(app) == 3 ? board[row] : over[row];
    case TEAM_SETUP:
        *value = row == 0 ? digits[app->saved.teams] : row == 1 ? digits[app->saved.rounds] : 0;
        return setup[row];
    case SETTINGS:
        switch (row) {
        case 0: *value = time_name(app->saved.time); break;
        case 1: *value = app->saved.act ? "Act only" : "Say anything"; break;
        case 2: *value = app->saved.costs ? "Costs 1" : "Free"; break;
        case 3: *value = app->saved.gold ? "Worth 2" : "Off"; break;
        case 4: *value = app->saved.taps ? "On" : "Off"; break;
        case 5: *value = app->saved.quiet ? "Off" : "On"; break;
        case 6: {
            int used = 0;
            for (int i = 0; i < WORDS && !used; ++i)
                used = bit(app->saved.used, i);
            for (int i = 0; i < app->own_words && !used; ++i)
                used = bit(app->own_seen, i);
            *value = used ? "" : "Done";
        }
        }
        return settings[row];
    default: return "";
    }
}

/* Where a mode's fixed rows are */
void menu_rows(const struct app *app, int *top, int *height)
{
    switch (app->mode) {
    case HOME: *top = 122, *height = 45; break;
    case SETTINGS: *top = 56, *height = 35; break;
    case BOARD: *top = 306 - 38 * menu_count(app), *height = 38; break;
    default: *top = 122, *height = 50; break;
    }
}

static void cue(struct app *app, int what)
{
    if (!app->saved.quiet)
        app->cue = what;
}

static void go(struct app *app, enum mode mode)
{
    if (app->mode == DECK_LIST)
        app->deck_sel = app->sel;
    app->mode = mode;
    app->sel = mode == DECK_LIST ? app->deck_sel : 0;
    app->wheel = 0;
    app->scroll = app->scroll_to = 0;
    if (mode == DECK_LIST) {
        show_selected(app);
        app->scroll = app->scroll_to;
    }
}

/* ---- a round ---- */

int round_points(const struct app *app)
{
    int points = 0;
    for (int i = 0; i < app->count; ++i) {
        const struct played *p = &app->played[i];
        if (p->state == RIGHT)
            points += p->gold ? 2 : 1;
        else if (p->state == PASSED && app->saved.costs)
            --points;
    }
    return points > 0 ? points : 0;
}

static void get_ready(struct app *app)
{
    app->deck = app->pick;
    if (app->pick == MIX_SURPRISE) /* another deck each turn */
        app->deck = (int)(random_next(app) % DECKS);
    app->count = app->open = app->new_best = 0;
    go(app, READY);
}

static void start_round(struct app *app)
{
    app->count = app->open = app->flash = app->new_best = 0;
    app->left = seconds(app) * 1000;
    app->step = COUNT_MS;
    app->wheel_spent = 0;
    cue(app, TICK);
    go(app, COUNT);
}

static void end_round(struct app *app)
{
    app->flash = 0;
    app->step = SPLASH_MS;
    cue(app, BUZZER);
    go(app, TIME_UP);
}

static void answer(struct app *app, int state)
{
    if (app->flash || !app->open)
        return;
    struct played *p = &app->played[app->count - 1];
    p->state = p->was = (u8)state;
    app->open = 0;
    app->flash = state;
    app->flash_ms = TURN_MS;
    cue(app, state == RIGHT ? CORRECT : PASS);
}

/* Results are left: what they came to, corrections included, counts now. */
static void keep_score(struct app *app)
{
    int points = round_points(app);
    if (app->team_game) {
        app->score[app->turn % app->saved.teams] += points;
        ++app->turn;
    } else if (app->deck < PICKS) {
        u8 *best = &app->saved.best[app->deck][app->saved.time];
        if (points > *best) {
            *best = (u8)(points > 255 ? 255 : points);
            app->dirty = 1;
        }
    }
}

static void check_best(struct app *app)
{
    app->new_best = !app->team_game && app->deck < PICKS &&
                    round_points(app) > app->saved.best[app->deck][app->saved.time];
}

static void toggle_mix(struct app *app, int id)
{
    if (id < DECKS) {
        app->saved.mix[id / 32] ^= 1u << (id % 32);
        app->dirty = 1;
    } else if (id >= OWN) {
        app->own[id - OWN].mix ^= 1;
    }
}

static void new_team_game(struct app *app)
{
    app->turn = 0;
    for (int i = 0; i < TEAMS_MAX; ++i)
        app->score[i] = 0;
}

static void choose(struct app *app)
{
    int row = app->sel;
    struct saved *s = &app->saved;
    switch (app->mode) {
    case HOME:
        app->team_game = 0;
        go(app, row == 0 ? DECK_LIST : row == 1 ? TEAM_SETUP : row == 2 ? SETTINGS : HELP);
        break;
    case DECK_LIST: {
        int id = app->cards[row].id;
        if (id == ADD_OWN || (id == MIX_MINE && !pick_words(app, id))) {
            go(app, OWN_HELP);
            app->help = id;
            break;
        }
        app->pick = id;
        get_ready(app);
        break;
    }
    case READY: start_round(app); break;
    case PAUSE:
        if (row == 0)
            app->mode = PLAY, app->sel = 0, app->wheel_spent = 0;
        else if (row == 1)
            end_round(app);
        else if (app->team_game && app->turn)
            go(app, BOARD);
        else
            go(app, DECK_LIST);
        break;
    case RESULTS: {
        int buttons = app->team_game ? 1 : 2;
        if (row >= buttons) {
            struct played *p = &app->played[row - buttons];
            p->state = p->state != RIGHT ? RIGHT : p->was != RIGHT ? p->was : PASSED;
            check_best(app);
            break;
        }
        keep_score(app);
        if (app->team_game)
            go(app, BOARD);
        else if (row == 0)
            get_ready(app);
        else
            go(app, DECK_LIST);
        break;
    }
    case TEAM_SETUP:
        if (row == 0)
            s->teams = (u8)(s->teams == TEAMS_MAX ? 2 : s->teams + 1), app->dirty = 1;
        else if (row == 1)
            s->rounds = (u8)(s->rounds % 5 + 1), app->dirty = 1;
        else {
            app->team_game = 1;
            new_team_game(app);
            go(app, DECK_LIST);
        }
        break;
    case BOARD:
        if (menu_count(app) == 3) {
            if (row == 0)
                get_ready(app);
            else
                go(app, row == 1 ? DECK_LIST : HOME);
        } else if (row == 0) {
            new_team_game(app);
            get_ready(app);
        } else {
            go(app, HOME);
        }
        break;
    case SETTINGS:
        app->dirty = 1;
        switch (row) {
        case 0: s->time = (u8)((s->time + 1) % TIMES); break;
        case 1: s->act ^= 1; break;
        case 2: s->costs ^= 1; break;
        case 3: s->gold ^= 1; break;
        case 4: s->taps ^= 1; break;
        case 5:
            s->quiet ^= 1;
            cue(app, CORRECT); /* so turning it on is heard */
            break;
        case 6:
            for (unsigned i = 0; i < sizeof s->used / sizeof *s->used; ++i)
                s->used[i] = 0;
            for (unsigned i = 0; i < sizeof app->own_seen / sizeof *app->own_seen; ++i)
                app->own_seen[i] = 0;
        }
        break;
    case HELP: go(app, HOME); break;
    case OWN_HELP: go(app, DECK_LIST); break;
    default: break;
    }
}

static void go_back(struct app *app)
{
    switch (app->mode) {
    case HOME: app->mode = EXIT; break;
    case DECK_LIST: go(app, !app->team_game ? HOME : app->turn ? BOARD : TEAM_SETUP); break;
    case READY: go(app, app->team_game && app->turn ? BOARD : DECK_LIST); break;
    case COUNT: go(app, READY); break;
    case PLAY: go(app, PAUSE); break;
    case PAUSE: app->mode = PLAY, app->wheel_spent = 0; break;
    case RESULTS: app->sel = app->team_game ? 0 : 1; choose(app); break;
    case BOARD:
        /* a game under way is only ended by its own row */
        if (menu_count(app) == 2)
            go(app, HOME);
        else
            app->sel = 2;
        break;
    case TIME_UP: case EXIT: break;
    case OWN_HELP: go(app, DECK_LIST); break;
    default: go(app, HOME); break;
    }
}

/* ---- input ---- */

static int integer(const char **cursor, int *value)
{
    const char *p = *cursor;
    while (*p == ' ')
        ++p;
    int minus = *p == '-', n = 0;
    p += minus;
    if (*p < '0' || *p > '9')
        return 0;
    while (*p >= '0' && *p <= '9') {
        if (n > 9999)
            return 0;
        n = n * 10 + *p++ - '0';
    }
    *value = minus ? -n : n;
    *cursor = p;
    return 1;
}

static int turned(struct app *app, int travel)
{
    u32 rest = app->now - app->wheel_at;
    app->wheel_at = app->now;
    if (app->mode == PLAY) {
        /* A pass takes a firm turn, so a thumb resting on the wheel does nothing, and one long
         * turn is one pass. */
        if (rest > WHEEL_REST_MS)
            app->wheel = app->wheel_spent = 0;
        if ((app->wheel > 0) != (travel > 0))
            app->wheel = 0;
        app->wheel += travel;
        if (app->wheel_spent || app->flash || (app->wheel < WHEEL_PASS && app->wheel > -WHEEL_PASS))
            return 0;
        app->wheel_spent = 1;
        answer(app, PASSED);
        return 1;
    }
    /* A long spin speeds up, as Q2 Pod's own lists do. */
    int way = travel > 0 ? 1 : -1;
    if (rest > WHEEL_REST_MS || way != app->wheel_way)
        app->wheel_run_at = app->now;
    if (way != app->wheel_way)
        app->wheel = 0;
    app->wheel_way = way;
    u32 run = app->now - app->wheel_run_at;
    int count = app->mode == DECK_LIST ? app->card_count : menu_count(app);
    if (!count)
        return 0;
    app->wheel -= travel; /* clockwise is negative, and goes down */
    int steps = app->wheel / app->wheel_step;
    app->wheel %= app->wheel_step;
    if (app->mode == DECK_LIST || app->mode == RESULTS)
        steps *= run > 1600 ? 4 : run > 800 ? 2 : 1;
    int sel = app->sel + steps;
    if (sel < 0 || sel >= count) {
        sel = sel < 0 ? 0 : count - 1;
        app->wheel = 0; /* so turning back answers at once */
    }
    if (sel == app->sel)
        return 0;
    app->sel = sel;
    if (app->mode == DECK_LIST || app->mode == RESULTS)
        show_selected(app);
    return 1;
}

static int row_at(const struct app *app, int x, int y) /* what a tap is on, or -1 */
{
    if (app->mode == DECK_LIST) {
        for (int i = 0; i < app->card_count; ++i) {
            int left = app->cards[i].x, top = app->cards[i].y - app->scroll;
            if (x >= left && x < left + CARD_W && y >= top && y < top + CARD_H)
                return i;
        }
        return -1;
    }
    int top, height, row;
    if (app->mode == RESULTS) {
        if (y < LIST_TOP)
            return -1;
        y += app->scroll;
        top = LIST_TOP, height = ROW_H;
    } else {
        menu_rows(app, &top, &height);
    }
    if (y < top)
        return -1;
    row = (y - top) / height;
    return row < menu_count(app) ? row : -1;
}

static int touched(struct app *app, char what, int x, int y)
{
    if (what == 'd') {
        app->touch = 1;
        app->touch_mode = (int)app->mode;
        app->touch_x = x;
        app->touch_y = y;
        app->touch_at = app->now;
        app->touch_scroll = app->scroll;
        app->dragged = 0;
        return 0;
    }
    if (!app->touch || app->touch_mode != (int)app->mode) {
        app->touch = 0;
        return 0;
    }
    int dx = x - app->touch_x, dy = y - app->touch_y;
    if (dx > TAP_PX || dx < -TAP_PX || dy > TAP_PX || dy < -TAP_PX)
        app->dragged = 1;
    if (what == 'm') {
        if (!app->dragged || (app->mode != DECK_LIST && app->mode != RESULTS))
            return 0;
        int to = app->touch_scroll - dy, bottom = list_bottom(app);
        to = to < 0 ? 0 : to > bottom ? bottom : to;
        if (to == app->scroll)
            return 0;
        app->scroll = app->scroll_to = to;
        return 1;
    }
    app->touch = 0;
    if (app->dragged)
        return 0;
    if (app->mode == PLAY) {
        if (!app->saved.taps || app->now - app->touch_at > TAP_MS || app->flash)
            return 0;
        answer(app, x >= WIDTH / 2 ? RIGHT : PASSED);
        return 1;
    }
    if (app->mode == READY || app->mode == HELP || app->mode == OWN_HELP) {
        choose(app);
        return 1;
    }
    int row = row_at(app, x, y);
    if (row < 0)
        return 0;
    app->sel = row;
    choose(app);
    return 1;
}

int app_input(struct app *app, const char *message, u32 now)
{
    app->now = app->input_at = now;
    char kind = message[0];
    if (!kind || message[1] != ' ')
        return 0;
    const char *p = message + 2;
    int a, b;
    if (kind == 'w')
        return integer(&p, &a) && a ? turned(app, a) : 0;
    char what = *p++;
    if (!what || !integer(&p, &a))
        return 0;
    if (kind == 't')
        return integer(&p, &b) ? touched(app, what, a, b) : 0;
    if (kind != 'k')
        return 0;
    if (a == KEY_CENTRE && what == 'd') {
        if (app->centre)
            return 0; /* a repeat */
        app->centre = 1;
        app->centre_mode = (int)app->mode;
        app->centre_at = now;
        if (app->mode == PLAY && !app->flash) {
            answer(app, RIGHT);
            return 1;
        }
    } else if (a == KEY_CENTRE) {
        int counts = app->centre && app->centre_mode == (int)app->mode && app->mode != PLAY;
        app->centre = 0;
        if (counts) {
            choose(app);
            return 1;
        }
    } else if (a == KEY_RETURN && what == 'd') {
        if (!app->back)
            app->back = 1 + (int)app->mode;
    } else if (a == KEY_RETURN) {
        int counts = app->back == 1 + (int)app->mode;
        app->back = 0;
        if (counts) {
            go_back(app);
            return 1;
        }
    }
    return 0;
}

/* ---- time ---- */

static int sliding(const struct app *app) { return app->scroll != app->scroll_to; }

/* Centre, or a finger, held on a deck adds it to My Mix. */
static int holding(const struct app *app)
{
    return app->mode == DECK_LIST && ((app->centre && app->centre_mode == DECK_LIST) ||
                                      (app->touch && app->touch_mode == DECK_LIST && !app->dragged));
}

int app_wait(const struct app *app)
{
    if (sliding(app))
        return 16;
    if (app->mode == COUNT || app->mode == PLAY || app->mode == TIME_UP || holding(app))
        return 50;
    return -1;
}

int app_busy(const struct app *app)
{
    /* Without a limit, a forgotten round lets go after ten minutes. */
    return app->mode == PLAY && (seconds(app) || app->now - app->input_at < 600000);
}

int app_tick(struct app *app, u32 now)
{
    int passed = (int)(now - app->now), changed = 0;
    if (passed < 0)
        passed = 0;
    app->now = now;
    if (sliding(app)) {
        int away = app->scroll_to - app->scroll, step = away / 4;
        app->scroll += step ? step : away > 0 ? 1 : -1;
        changed = 1;
    }
    if (holding(app) && now - (app->centre ? app->centre_at : app->touch_at) >= HOLD_MS) {
        int row = app->centre ? app->sel : row_at(app, app->touch_x, app->touch_y);
        app->centre_mode = app->touch_mode = -1; /* its release does nothing */
        if (row >= 0) {
            app->sel = row;
            toggle_mix(app, app->cards[row].id);
            changed = 1;
        }
    }
    if (app->mode == COUNT) {
        int before = app->step;
        app->step -= passed;
        if (app->step <= 0) {
            go(app, PLAY);
            app->input_at = now;
            cue(app, START);
            if (!deal(app))
                end_round(app);
            return 1;
        }
        if ((before + 999) / 1000 == (app->step + 999) / 1000)
            return changed;
        cue(app, TICK);
        return 1;
    }
    if (app->mode == TIME_UP) {
        app->step -= passed;
        if (app->step > 0)
            return changed;
        go(app, RESULTS);
        check_best(app);
        return 1;
    }
    if (app->mode != PLAY)
        return changed;
    if (app->flash && (app->flash_ms -= passed) <= 0) {
        app->flash = 0;
        changed = 1;
        if (!deal(app)) {
            end_round(app);
            return 1;
        }
    }
    if (seconds(app)) {
        int before = app->left;
        app->left -= passed;
        if (app->left <= 0) {
            end_round(app);
            return 1;
        }
        /* the last five seconds are heard, unless an answer just was */
        if (app->left <= 5000 && (before + 999) / 1000 != (app->left + 999) / 1000 && !app->flash)
            cue(app, TICK);
        /* the clock's digits, and its bar at 240 px */
        changed |= (before + 999) / 1000 != (app->left + 999) / 1000 ||
                   before * 6 / (seconds(app) * 25) != app->left * 6 / (seconds(app) * 25);
    }
    return changed;
}

/* ---- start ---- */

void app_init(struct app *app, u32 seed)
{
    app->mode = HOME;
    app->wheel_step = 28;
    app->rng = seed ? seed : 1;
    app->saved.magic = MAGIC;
    app->saved.decks = decks_hash();
    app->saved.time = 1;
    app->saved.taps = 1;
    app->saved.teams = 2;
    app->saved.rounds = 3;
}

void app_saved(struct app *app, const struct saved *s)
{
    if (s->magic != MAGIC || s->time >= TIMES || s->costs > 1 || s->act > 1 || s->taps > 1 || s->gold > 1 ||
        s->quiet > 1 || s->teams < 2 || s->teams > TEAMS_MAX || s->rounds < 1 || s->rounds > 5)
        return;
    u32 decks = app->saved.decks;
    if (s->decks == decks) {
        app->saved = *s;
        return;
    }
    /* Another version's words: only the settings still mean the same. */
    app->saved.time = s->time;
    app->saved.costs = s->costs;
    app->saved.act = s->act;
    app->saved.taps = s->taps;
    app->saved.gold = s->gold;
    app->saved.quiet = s->quiet;
    app->saved.teams = s->teams;
    app->saved.rounds = s->rounds;
}

void app_start(struct app *app) { lay_out(app); }
