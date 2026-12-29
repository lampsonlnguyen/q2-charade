/* SPDX-License-Identifier: MIT
 * The screens. Everything is drawn on one canvas in memory; the platform copies it to the panel. */
#include "app.h"
#include "../gen/font.h"
#include "../gen/emoji.h"

u32 canvas[WIDTH * HEIGHT];

enum { F74, F54, F40, F34, F28, F20, F16 };
enum { LEFT, CENTRE, RIGHTWARD };
enum { WHITE = 0xffffff, INK = 0x2b2440, GREEN = 0x1f9d63, ORANGE = 0xf08a24, GOLD = 0xffcd4a, RED = 0xe8505b };

static const u32 team_color[TEAMS_MAX] = {0xe8505b, 0x2f6fdb, 0x1f9d63, 0xc7791a};
static const char *const team_name[TEAMS_MAX] = {"Red Team", "Blue Team", "Green Team", "Gold Team"};

static int clip_top, clip_bottom;

/* ---- shapes ---- */

static u32 blend(u32 under, u32 color, unsigned alpha) /* alpha: 0 to 255 */
{
    unsigned rb = ((color & 0xff00ff) * alpha + (under & 0xff00ff) * (255 - alpha) + 0x800080) >> 8;
    unsigned g = ((color & 0xff00) * alpha + (under & 0xff00) * (255 - alpha) + 0x8000) >> 8;
    return alpha >= 255 ? color : (rb & 0xff00ff) | (g & 0xff00);
}

static void put(int x, int y, u32 color, unsigned alpha)
{
    if (x < 0 || x >= WIDTH || y < clip_top || y >= clip_bottom || !alpha)
        return;
    u32 *p = &canvas[x * HEIGHT + HEIGHT - 1 - y];
    *p = 0xff000000u | blend(*p, color, alpha);
}

static void fill(int x, int y, int w, int h, u32 color)
{
    int x1 = x + w, y1 = y + h;
    if (x < 0) x = 0;
    if (y < clip_top) y = clip_top;
    if (x1 > WIDTH) x1 = WIDTH;
    if (y1 > clip_bottom) y1 = clip_bottom;
    for (; x < x1; ++x) {
        u32 *column = &canvas[x * HEIGHT + HEIGHT - 1];
        for (int row = y; row < y1; ++row)
            column[-row] = 0xff000000u | color;
    }
}

static void box(int x, int y, int w, int h, int r, u32 color)
{
    if (y >= clip_bottom || y + h <= clip_top)
        return;
    fill(x + r, y, w - 2 * r, h, color);
    fill(x, y + r, r, h - 2 * r, color);
    fill(x + w - r, y + r, r, h - 2 * r, color);
    for (int j = 0; j < r; ++j)
        for (int i = 0; i < r; ++i) {
            unsigned inside = 0;
            for (int s = 0; s < 16; ++s) {
                int dx = 8 * (r - i) - 1 - 2 * (s & 3), dy = 8 * (r - j) - 1 - 2 * (s >> 2);
                inside += dx * dx + dy * dy <= 64 * r * r;
            }
            unsigned alpha = inside * 255 / 16;
            put(x + i, y + j, color, alpha);
            put(x + w - 1 - i, y + j, color, alpha);
            put(x + i, y + h - 1 - j, color, alpha);
            put(x + w - 1 - i, y + h - 1 - j, color, alpha);
        }
}

/* A round-ended line; r is half its width in quarter pixels. */
static void line(int x0, int y0, int x1, int y1, int r, u32 color)
{
    int left = (x0 < x1 ? x0 : x1) - r / 4 - 1, right = (x0 > x1 ? x0 : x1) + r / 4 + 1;
    int top = (y0 < y1 ? y0 : y1) - r / 4 - 1, bottom = (y0 > y1 ? y0 : y1) + r / 4 + 1;
    int vx = 4 * (x1 - x0), vy = 4 * (y1 - y0), len = vx * vx + vy * vy;
    for (int y = top; y <= bottom; ++y)
        for (int x = left; x <= right; ++x) {
            unsigned inside = 0;
            for (int s = 0; s < 16; ++s) {
                int px = 4 * (x - x0) + (s & 3), py = 4 * (y - y0) + (s >> 2);
                int along = px * vx + py * vy;
                if (along >= 0 && along <= len) {
                    long long off = px * vy - py * vx;
                    inside += off * off <= (long long)r * r * len;
                } else {
                    if (along > len)
                        px -= vx, py -= vy;
                    inside += px * px + py * py <= r * r;
                }
            }
            put(x, y, color, inside * 255 / 16);
        }
}

static void tick_mark(int x, int y, int s, u32 color) /* centred, s about half its size */
{
    int r = s * 4 / 5 > 6 ? s * 4 / 5 : 6;
    line(x - s, y + s / 8, x - s / 3, y + s * 3 / 4, r, color);
    line(x - s / 3, y + s * 3 / 4, x + s, y - s * 3 / 4, r, color);
}

static void cross_mark(int x, int y, int s, u32 color)
{
    int r = s * 4 / 5 > 6 ? s * 4 / 5 : 6;
    line(x - s * 3 / 4, y - s * 3 / 4, x + s * 3 / 4, y + s * 3 / 4, r, color);
    line(x + s * 3 / 4, y - s * 3 / 4, x - s * 3 / 4, y + s * 3 / 4, r, color);
}

static void picture(int n, int x, int y)
{
    const u8 *p = emoji_pixels[n];
    for (int i = 0; i < EMOJI * EMOJI; ++i) {
        unsigned v = p[i / 2] >> (i & 1) * 4 & 15;
        if (v)
            put(x + i % EMOJI, y + i / EMOJI, emoji_colors[n][v], 255);
    }
}

static u32 ink_on(u32 color)
{
    unsigned l = (color >> 16) * 299 + (color >> 8 & 255) * 587 + (color & 255) * 114;
    return l > 165000 ? INK : WHITE;
}

/* ---- text ---- */

static unsigned letter(const char **text) /* UTF-8; a bad byte is a '?' */
{
    const u8 *p = (const u8 *)*text;
    unsigned c = *p++, more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
    if (c >= 0x80) {
        c = more ? c & (0x3fu >> more) : '?';
        while (more && (*p & 0xc0) == 0x80)
            c = c << 6 | (*p++ & 0x3f), --more;
        if (more)
            c = '?';
    }
    *text = (const char *)p;
    return c;
}

static const struct glyph *find(int font, unsigned code)
{
    int low = 0, high = fonts[font].count - 1;
    while (low <= high) {
        int mid = (low + high) / 2;
        unsigned c = fonts[font].glyph[mid].code;
        if (c == code)
            return &fonts[font].glyph[mid];
        if (c < code)
            low = mid + 1;
        else
            high = mid - 1;
    }
    return 0;
}

static int width(int font, const char *text, const char *end)
{
    int w = 0;
    while (*text && text != end) {
        const struct glyph *g = find(font, letter(&text));
        w += (g ? g : find(font, '?'))->advance;
    }
    return w;
}

static int has_all(int font, const char *text)
{
    while (*text)
        if (!find(font, letter(&text)))
            return 0;
    return 1;
}

static void write(int font, int x, int base, const char *text, const char *end, u32 color)
{
    while (*text && text != end) {
        const struct glyph *g = find(font, letter(&text));
        if (!g)
            g = find(font, '?');
        const u8 *p = font_data + g->at;
        int size = g->w * g->h;
        for (int i = 0; i < size; ++p) {
            int run = (*p & 15) + 1;
            unsigned level = *p >> 4;
            if (level)
                for (int k = 0; k < run; ++k)
                    put(x + g->left + (i + k) % g->w, base + g->top + (i + k) / g->w, color, level * 17);
            i += run;
        }
        x += g->advance;
    }
}

/* One line in a box, in the largest font from this one down that fits; y is its middle. */
static void label(int font, int x, int y, int w, int align, const char *text, u32 color)
{
    while (font < F16 && width(font, text, 0) > w)
        ++font;
    const char *end = 0;
    int size = width(font, text, 0), dots = 0;
    if (size > w) {
        dots = find(font, 0x2026)->advance;
        size = 0;
        for (const char *p = text; *p;) {
            const char *next = p;
            letter(&next);
            int more = width(font, p, next);
            if (size + more + dots > w)
                break;
            size += more;
            end = p = next;
        }
        if (!end)
            return;
        size += dots;
    }
    if (align == CENTRE)
        x += (w - size) / 2;
    else if (align == RIGHTWARD)
        x += w - size;
    int base = y + fonts[font].cap / 2;
    write(font, x, base, text, end, color);
    if (dots)
        write(font, x + size - dots, base, "…", 0, color);
}

/* Breaks text at its spaces; 0 when it doesn't fit in so many lines. */
static int wrap(int font, const char *text, int w, int most, const char **from, const char **to)
{
    int n = 0;
    while (*text) {
        const char *fits = 0, *p = text;
        while (*p) {
            while (*p && *p != ' ')
                ++p;
            if (width(font, text, p) > w)
                break;
            fits = p;
            while (*p == ' ')
                ++p;
        }
        if (!fits || n == most)
            return 0;
        from[n] = text;
        to[n++] = fits;
        for (text = fits; *text == ' ';)
            ++text;
    }
    return n;
}

/* Text in the middle of a box, as large as fits. */
static void block(int font, int x, int y, int w, int h, const char *text, u32 color)
{
    const char *from[4], *to[4];
    for (;; ++font) {
        int step = fonts[font].cap * 8 / 5, n = has_all(font, text) || font == F16 ? wrap(font, text, w, 4, from, to) : 0;
        if (n && (n - 1) * step + fonts[font].cap <= h) {
            int base = y + (h - (n - 1) * step + fonts[font].cap) / 2;
            for (int i = 0; i < n; ++i)
                write(font, x + (w - width(font, from[i], to[i])) / 2, base + i * step, from[i], to[i], color);
            return;
        }
        if (font == F16)
            break;
    }
    label(F16, x, y + h / 2, w, CENTRE, text, color);
}

/* ---- screens ---- */

static u32 back, panel, plain, dim, accent;

static void theme(int light)
{
    back = light ? 0xfff6e6 : 0x1d1a2e;
    panel = light ? 0xf3e4cb : 0x322d4b;
    plain = light ? INK : WHITE;
    dim = light ? 0x776d8c : 0xb0a9cc;
    accent = light ? RED : GOLD;
}

static void clear(u32 color)
{
    clip_top = 0;
    clip_bottom = HEIGHT;
    fill(0, 0, WIDTH, HEIGHT, color);
}

static void row(int x, int y, int w, int h, const char *text, const char *value, int selected)
{
    u32 color = selected ? accent : panel, ink = selected ? ink_on(accent) : plain;
    box(x, y, w, h, 12, color);
    if (!value) {
        label(F20, x + 12, y + h / 2, w - 24, CENTRE, text, ink);
        return;
    }
    int right = width(F20, value, 0);
    label(F20, x + 16, y + h / 2, w - 44 - right, LEFT, text, ink);
    label(F20, x + 16, y + h / 2, w - 32, RIGHTWARD, value, selected ? ink : dim);
}

static void menu(const struct app *app, int x, int w)
{
    int top, height;
    menu_rows(app, &top, &height);
    for (int i = 0, n = menu_count(app); i < n; ++i) {
        const char *value, *text = menu_label(app, i, &value);
        row(x, top + i * height, w, height - 6, text, value, i == app->sel);
    }
}

static void draw_home(const struct app *app)
{
    static const u32 colors[] = {0xe8505b, 0xf08a24, 0xe0a100, 0x1f9d63, 0x0f94a3, 0x2f6fdb, 0x7a4fd6, 0xd63f8c};
    static const char title[] = "CHARADES";
    clear(back);
    int x = 0, w = 0;
    for (int i = 0; i < 8; ++i)
        w += width(F40, title + i, title + i + 1) + 13;
    x = (WIDTH - w + 3) / 2;
    for (int i = 0; i < 8; ++i) { /* a hand of cards */
        int size = width(F40, title + i, title + i + 1) + 10, y = 34 + (i & 1) * 9;
        box(x, y, size, 54, 9, colors[i]);
        write(F40, x + 5, y + 27 + fonts[F40].cap / 2, title + i, title + i + 1, WHITE);
        x += size + 3;
    }
    menu(app, 92, 191);
}

static void draw_decks(const struct app *app)
{
    clear(back);
    for (int i = 0; i < app->heading_count; ++i) {
        int y = app->headings[i].y - app->scroll;
        if (y > -34 && y < HEIGHT)
            label(F20, 30, y + 16, 315, LEFT, app->headings[i].text, dim);
    }
    for (int i = 0; i < app->card_count; ++i) {
        const struct card *c = &app->cards[i];
        int y = c->y - app->scroll;
        if (y <= -CARD_H - 4 || y >= HEIGHT + 4)
            continue;
        u32 color = pick_color(c->id);
        if (i == app->sel) {
            box(c->x - 4, y - 4, CARD_W + 8, CARD_H + 8, 16, accent);
            box(c->x - 1, y - 1, CARD_W + 2, CARD_H + 2, 13, back);
        }
        box(c->x + 1, y + 1, CARD_W - 2, CARD_H - 2, 11, color);
        picture(pick_picture(c->id), c->x + 9, y + (CARD_H - EMOJI) / 2);
        block(F20, c->x + 53, y + 5, CARD_W - 59, CARD_H - 10, pick_name(app, c->id), WHITE);
        if (pick_marked(app, c->id)) {
            box(c->x + 34, y + 38, 22, 22, 11, WHITE);
            tick_mark(c->x + 45, y + 49, 6, color);
        }
    }
}

/* "60 seconds · 54 words · Best 9" */
static void facts(const struct app *app, char *to, const char *end)
{
    char n[12];
    if (seconds(app)) {
        number(n, seconds(app));
        to = append(append(to, end, n), end, " seconds");
    } else {
        to = append(to, end, "No time limit");
    }
    number(n, pick_words(app, app->deck));
    to = append(append(append(to, end, "  ·  "), end, n), end, pick_words(app, app->deck) == 1 ? " word" : " words");
    int best = app->deck < PICKS ? app->saved.best[app->deck][app->saved.time] : 0;
    if (best && !app->team_game) {
        number(n, best);
        append(append(to, end, "  ·  Best "), end, n);
    }
}

static void draw_ready(const struct app *app)
{
    u32 color = pick_color(app->deck);
    char text[80];
    clear(color);
    if (app->team_game) {
        int team = app->turn % app->saved.teams;
        char n[12];
        char *p = append(text, text + sizeof text, team_name[team]);
        p = append(p, text + sizeof text, "  ·  Round ");
        number(n, app->turn / app->saved.teams + 1);
        append(p, text + sizeof text, n);
        box(75, 14, 225, 34, 17, WHITE);
        label(F20, 85, 31, 205, CENTRE, text, team_color[team]);
    }
    picture(pick_picture(app->deck), (WIDTH - EMOJI) / 2, 60);
    block(F40, 30, 104, 315, 58, pick_name(app, app->deck), WHITE);
    facts(app, text, text + sizeof text);
    label(F16, 30, 178, 315, CENTRE, text, WHITE);
    block(F20, 34, 194, 307, 54, app->saved.act ? "Keep it to yourself and act it out. No talking!"
                                                : "Hold the Q2 to your forehead, screen to your friends.", WHITE);
    box(107, 262, 161, 40, 20, WHITE);
    label(F20, 112, 282, 151, CENTRE, "Press Centre", color);
}

static void draw_count(const struct app *app)
{
    char n[12];
    u32 color = pick_color(app->deck);
    clear(color);
    number(n, (app->step + 999) / 1000);
    box(117, 90, 140, 140, 70, WHITE);
    label(F74, 117, 160, 140, CENTRE, n, color);
    label(F28, 40, 48, 295, CENTRE, "Get ready", WHITE);
    label(F20, 40, 272, 295, CENTRE, app->saved.act ? "Actor, eyes on the screen" : "Screen to your friends", WHITE);
}

static void draw_play(const struct app *app)
{
    char n[12];
    const struct played *p = &app->played[app->count - 1];
    if (app->flash) {
        int right = app->flash == RIGHT;
        clear(right ? GREEN : ORANGE);
        if (right)
            tick_mark(WIDTH / 2, 128, 46, WHITE);
        else
            cross_mark(WIDTH / 2, 128, 46, WHITE);
        label(F54, 30, 232, 315, CENTRE, !right ? "Pass" : p->gold ? "Correct! +2" : "Correct!", WHITE);
        return;
    }
    u32 color = p->gold ? GOLD : pick_color(app->deck), ink = p->gold ? INK : WHITE;
    if (seconds(app) && app->left <= 5000 && app->left / 500 % 2)
        color = 0xa8132a, ink = WHITE; /* darker than any deck */
    clear(color);
    if (seconds(app)) {
        int full = 240, bar = app->left * 6 / (seconds(app) * 25);
        number(n, (app->left + 999) / 1000);
        label(F40, 120, 34, 135, CENTRE, n, ink);
        box((WIDTH - full) / 2, 60, full, 10, 5, blend(color, 0, 70));
        if (bar >= 10)
            box((WIDTH - full) / 2, 60, bar, 10, 5, ink);
    }
    block(F74, 22, 80, 331, p->gold ? 160 : 180, word_text(app, p->word), ink);
    int points = round_points(app);
    number(n, points);
    int w = width(F28, n, 0) + 34, x = (WIDTH - w) / 2;
    tick_mark(x + 11, 287, 9, ink);
    label(F28, x + 34, 287, w - 34, LEFT, n, ink);
    if (p->gold)
        label(F20, 40, 257, 295, CENTRE, "Golden card: worth 2", ink);
}

static void draw_time_up(const struct app *app)
{
    clear(RED);
    block(F74, 30, 70, 315, 180, seconds(app) && app->left <= 0 ? "Time's up!" : "Round over", WHITE);
}

static void draw_results(const struct app *app)
{
    char n[12], text[64];
    int right = 0, passed = 0, points = round_points(app), buttons = app->team_game ? 1 : 2;
    clear(back);
    clip_top = LIST_TOP - 4;
    for (int i = 0, count = menu_count(app); i < count; ++i) {
        int y = LIST_TOP + i * ROW_H - app->scroll;
        if (y <= LIST_TOP - ROW_H || y >= HEIGHT)
            continue;
        if (i < buttons) {
            const char *value, *name = menu_label(app, i, &value);
            row(76, y, 223, ROW_H - 6, name, 0, i == app->sel);
            continue;
        }
        const struct played *p = &app->played[i - buttons];
        u32 ink = i == app->sel ? ink_on(accent) : plain;
        box(32, y, 311, ROW_H - 6, 12, i == app->sel ? accent : panel);
        box(40, y + 6, 24, 24, 12, p->state == RIGHT ? GREEN : p->state == PASSED ? ORANGE : 0x8a83a3);
        if (p->state == RIGHT)
            tick_mark(52, y + 18, 6, WHITE);
        else
            cross_mark(52, y + 18, 6, WHITE);
        if (p->gold)
            label(F16, 290, y + 18, 40, RIGHTWARD, "x2", ink);
        label(F20, 74, y + 18, p->gold ? 220 : 256, LEFT, word_text(app, p->word), ink);
    }
    clip_top = 0;
    for (int i = 0; i < app->count; ++i)
        right += app->played[i].state == RIGHT, passed += app->played[i].state == PASSED;
    number(n, points);
    int size = width(F74, n, 0);
    label(F74, 44, 56, size, LEFT, n, accent);
    int x = 44 + size + 16;
    label(F28, x, 42, 335 - x, LEFT, app->new_best ? "New best!" : app->team_game ?
          team_name[app->turn % app->saved.teams] : points == 1 ? "point" : "points", plain);
    char *p = text, *end = text + sizeof text;
    number(n, right);
    p = append(append(p, end, n), end, " correct, ");
    number(n, passed);
    append(append(p, end, n), end, " passed");
    label(F16, x, 74, 335 - x, LEFT, text, dim);
}

static void draw_board(const struct app *app)
{
    int teams = app->saved.teams, over = menu_count(app) == 2, most = 0, leaders = 0;
    char n[12], text[32];
    for (int i = 0; i < teams; ++i)
        if (app->score[i] > most)
            most = app->score[i];
    for (int i = 0; i < teams; ++i)
        if (app->score[i] == most)
            ++leaders;
    clear(back);
    if (!over) {
        number(n, app->turn / teams + 1);
        char *p = append(append(append(text, text + sizeof text, "Round "), text + sizeof text, n),
                         text + sizeof text, " of ");
        number(n, app->saved.rounds);
        append(p, text + sizeof text, n);
    }
    label(F28, 60, 34, 255, CENTRE, !over ? text : leaders > 1 ? "It's a tie!" : "And the winner is…", plain);
    int bottom, height;
    menu_rows(app, &bottom, &height);
    int gap = 8, w = (WIDTH - 46 - gap * (teams - 1)) / teams, h = bottom - 72;
    for (int i = 0; i < teams; ++i) {
        int x = 23 + i * (w + gap), next = !over && i == app->turn % teams;
        int wins = over && app->score[i] == most;
        if (next || wins)
            box(x - 3, 57, w + 6, h + 6, 15, accent);
        box(x, 60, w, h, 12, team_color[i]);
        number(n, app->score[i]);
        label(F54, x + 4, 60 + h / 2 - 8, w - 8, CENTRE, n, WHITE);
        label(F16, x + 4, 60 + h - 16, w - 8, CENTRE,
              next ? "Up next" : wins ? leaders > 1 ? "Tied" : "Winner" : "", WHITE);
        char name[8];
        const char *from = team_name[i];
        int k = 0;
        while (from[k] != ' ')
            name[k] = from[k], ++k;
        name[k] = 0;
        label(F16, x + 4, 60 + 14, w - 8, CENTRE, name, WHITE);
    }
    menu(app, 76, 223);
}

static void draw_text_page(const char *title, const char *const *lines, int count)
{
    clear(back);
    label(F28, 50, 34, 275, CENTRE, title, plain);
    for (int i = 0; i < count; ++i) {
        int y = 58 + i * 50;
        box(28, y, 319, 46, 12, panel);
        block(F20, 38, y + 2, 299, 42, lines[i], plain);
    }
}

static void draw_help(const struct app *app)
{
    static const char *const say[] = {
        "Hold the Q2 to your forehead. Friends give clues, but never the word.",
        "Got it? Press Centre, or tap the right half of the screen.",
        "Stuck? Turn the wheel to pass, or tap the left half.",
        "Return pauses. Afterwards you can fix any wrong call.",
        "Hold Centre on decks to build My Mix."};
    static const char *const act[] = {
        "Look at the word and act it out. No talking, no pointing at things.",
        "They got it? Press Centre, or tap the right half of the screen.",
        "Too hard? Turn the wheel to pass, or tap the left half.",
        "Return pauses. Afterwards you can fix any wrong call.",
        "Hold Centre on decks to build My Mix."};
    draw_text_page("How to Play", app->saved.act ? act : say, 5);
}

static void draw_own_help(const struct app *app)
{
    static const char *const own[] = {
        "Write a text file with one word or phrase on each line.",
        "Start it with # and a name, such as: # Family Jokes",
        "Save it as .txt in this app's folder, under userdata/decks",
        "Open Charades again and it's here, with your other decks."};
    static const char *const mix[] = {
        "My Mix deals words from all the decks you choose.",
        "Hold Centre, or your finger, on a deck to add it.",
        "A tick shows it's in. Hold again to take it out.",
        "Then come back here and press My Mix to play."};
    int is_mix = app->help == MIX_MINE;
    draw_text_page(is_mix ? "My Mix" : "Add Your Own", is_mix ? mix : own, 4);
}

void draw(const struct app *app)
{
    theme(app->light);
    switch (app->mode) {
    case HOME: draw_home(app); break;
    case DECK_LIST: draw_decks(app); break;
    case READY: draw_ready(app); break;
    case COUNT: draw_count(app); break;
    case PLAY: draw_play(app); break;
    case TIME_UP: draw_time_up(app); break;
    case PAUSE:
        clear(back);
        label(F40, 40, 74, 295, CENTRE, "Paused", plain);
        menu(app, 76, 223);
        break;
    case RESULTS: draw_results(app); break;
    case TEAM_SETUP:
        clear(back);
        label(F40, 40, 74, 295, CENTRE, "Teams", plain);
        menu(app, 62, 251);
        break;
    case BOARD: draw_board(app); break;
    case SETTINGS:
        clear(back);
        label(F28, 50, 34, 275, CENTRE, "Settings", plain);
        menu(app, 36, 303);
        break;
    case HELP: draw_help(app); break;
    case OWN_HELP: draw_own_help(app); break;
    case EXIT: break;
    }
}
