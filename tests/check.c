/* SPDX-License-Identifier: MIT
 * The rules, the controls, every screen and some noise. With a folder: README pictures too. */
#include "app.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct app app;
static u32 now;
static const char *shots;

static void send(const char *m)
{
    app_input(&app, m, now);
    draw(&app);
}

static void pass_time(int ms)
{
    for (; ms > 0; ms -= 50) {
        now += 50;
        if (app_wait(&app) >= 0)
            app_tick(&app, now);
    }
    draw(&app);
}

static void centre(void) { send("k d 218"); now += 40; send("k u 218"); }
static void back(void) { send("k d 170"); now += 40; send("k u 170"); }

static void turn(int rows) /* clockwise */
{
    char m[16];
    snprintf(m, sizeof m, "w %d", -28 * rows);
    send(m);
    pass_time(1500);
}

static void tap(int x, int y)
{
    char m[32];
    snprintf(m, sizeof m, "t d %d %d", x, y);
    send(m);
    now += 60;
    m[2] = 'u';
    send(m);
}

static void shot(const char *name)
{
    draw(&app);
    for (int i = 0; i < WIDTH * HEIGHT; ++i)
        assert(canvas[i] >> 24 == 0xff);
    if (!shots)
        return;
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", shots, name);
    FILE *f = fopen(path, "wb");
    assert(f);
    fprintf(f, "P6 %d %d 255\n", WIDTH, HEIGHT);
    for (int y = 0; y < HEIGHT; ++y)
        for (int x = 0; x < WIDTH; ++x) {
            u32 c = canvas[x * HEIGHT + HEIGHT - 1 - y];
            fputc((int)(c >> 16 & 255), f), fputc((int)(c >> 8 & 255), f), fputc((int)(c & 255), f);
        }
    fclose(f);
}

static void fresh(void)
{
    memset(&app, 0, sizeof app);
    app_init(&app, 12345);
    static const char own[] = "\xef\xbb\xbf# Nh\xc3\xa0 M\xc3\xacnh\r\nB\xc3\xa0 Ngo\xe1\xba\xa1i\r\n\r\n  Uncle Bob \nUncle Bob\nThe Old Car";
    app_own(&app, "jokes.txt", own, sizeof own - 1);
    app_own(&app, "Empty.txt", "\n\n#\n", 4);
    app_own(&app, "Holiday Songs.txt", "One\nTwo", 7);
    app_start(&app);
    app.now = now;
    app.light = 0;
}

static void open_deck(int id)
{
    assert(app.mode == DECK_LIST);
    int at = 0;
    while (app.cards[at].id != id)
        ++at;
    turn(at - app.sel);
    assert(app.sel == at);
    centre();
    assert(app.mode == READY);
}

static void begin(void) { centre(); assert(app.mode == COUNT); pass_time(COUNT_MS); assert(app.mode == PLAY && app.open); }

static void check_own(void)
{
    fresh();
    assert(app.owns == 2 && app.own_words == 5);
    assert(!strcmp(app.own[0].name, "Nh\xc3\xa0 M\xc3\xacnh") && app.own[0].count == 3);
    assert(!strcmp(word_text(&app, WORDS + 1), "Uncle Bob"));
    assert(!strcmp(app.own[1].name, "Holiday Songs"));
    /* a name cut at its limit keeps whole letters */
    char text[200] = "# ";
    for (int i = 0; i < 30; ++i)
        strcat(text, "\xc3\xa0");
    strcat(text, "\nWord\n");
    app_own(&app, "x.txt", text, (unsigned)strlen(text));
    assert(app.owns == 3 && strlen(app.own[2].name) == 38);
    /* limits: too many words, too much text, too many decks */
    static char big[OWN_TEXT];
    for (int n = 0; n < 40; ++n) {
        int size = 0;
        for (int i = 0; i < 400; ++i)
            size += sprintf(big + size, "a long phrase %d in deck number %d\n", i, n);
        app_own(&app, "big.txt", big, (unsigned)size);
    }
    assert(app.owns <= OWN_DECKS && app.own_words <= OWN_WORDS && app.own_used <= OWN_TEXT);
    app_start(&app);
    app.mode = DECK_LIST;
    for (app.sel = 0; app.sel < app.card_count - 1;)
        turn(1);
}

static void check_round(void)
{
    fresh();
    shot("home");
    centre();
    shot("decks");
    turn(4);
    shot("decks-animals");
    turn(24);
    shot("decks-more");
    open_deck(0);
    shot("ready");
    centre();
    assert(app.cue == TICK);
    app.cue = 0;
    pass_time(500);
    assert(!app.cue);
    shot("count");
    pass_time(COUNT_MS - 500);
    assert(app.mode == PLAY && app.count == 1 && app.left == 60000 && app.cue == START);
    shot("play");

    send("k d 218");
    assert(app.flash == RIGHT && app.played[0].state == RIGHT);
    assert(app.cue == CORRECT);
    shot("correct");
    send("k d 218"); /* a repeat, and presses while it shows, do nothing */
    send("k u 218");
    send("k d 218");
    send("k u 218");
    pass_time(TURN_MS);
    assert(app.mode == PLAY && app.count == 2 && !app.flash);

    /* a thumb resting on the wheel is not a pass; a firm turn is one, however long */
    for (int i = 0; i < 20; ++i)
        send(i & 1 ? "w 20" : "w -20"), pass_time(50);
    assert(!app.flash && app.count == 2);
    for (int i = 0; i < 40; ++i)
        send("w -30"), pass_time(50);
    assert(app.count == 3 && app.played[1].state == PASSED && !app.flash);
    pass_time(400);
    send("w 70");
    assert(app.cue == PASS);
    shot("pass");
    pass_time(TURN_MS + 300);
    assert(app.count == 4 && app.played[2].state == PASSED);

    tap(300, 160);
    assert(app.played[3].state == RIGHT);
    pass_time(TURN_MS);
    tap(60, 160);
    assert(app.played[4].state == PASSED);
    pass_time(TURN_MS);
    app.saved.taps = 0;
    tap(300, 160);
    assert(!app.flash);
    app.saved.taps = 1;

    /* paused time doesn't count */
    int left = app.left;
    back();
    assert(app.mode == PAUSE);
    shot("pause");
    now += 100000;
    centre();
    assert(app.mode == PLAY && app.left == left);
    pass_time(100);
    assert(app.left == left - 100);

    int ticks = 0, buzzers = 0; /* one for each of the last five seconds, then the end's */
    for (int i = 0; i < 1200; ++i) {
        app.cue = 0;
        pass_time(50);
        ticks += app.cue == TICK;
        buzzers += app.cue == BUZZER;
    }
    assert(ticks == 5 && buzzers == 1);
    assert(app.mode == RESULTS && round_points(&app) == 2 && app.new_best);
    assert(app.played[app.count - 1].state == OPEN);
    turn(4);
    shot("results");
    assert(app.sel == 4 && app.played[2].state == PASSED);
    centre();
    assert(app.played[2].state == RIGHT && round_points(&app) == 3);
    centre();
    assert(app.played[2].state == PASSED);
    centre();
    turn(-3);
    centre();
    assert(app.mode == DECK_LIST && app.saved.best[0][1] == 3 && app.cards[app.sel].id == 0);
    centre();
    shot("ready-best");

    /* no word comes back until the deck is through, then all do */
    fresh();
    centre();
    open_deck(0);
    app.saved.time = 5;
    begin();
    static char seen[WORDS];
    int words = deck_info[0].count;
    for (int i = 0; i < words; ++i) {
        assert(app.mode == PLAY && app.count == i + 1);
        int w = app.played[i].word;
        assert(w < words && !seen[w]);
        seen[w] = 1;
        send("k d 218");
        send("k u 218");
        pass_time(TURN_MS);
    }
    assert(app.mode == TIME_UP); /* nothing left to deal in this round */
    pass_time(2000);
    assert(app.mode == RESULTS && round_points(&app) == words);
    turn(200);
    assert(app.sel == words + 1);
    turn(-200);
    centre();
    begin();
    assert(app.count == 1);
}

static void check_wheel(void)
{
    /* a row for each step of travel, in any portions; a turn back starts afresh */
    fresh();
    centre();
    for (int i = 0; i < 27; ++i)
        send("w -1"), now += 10;
    assert(app.sel == 0);
    send("w -1");
    assert(app.sel == 1);
    send("w -27"), send("w 27"), send("w -27");
    assert(app.sel == 1);
    app.wheel_step = 14; /* 100% sensitivity */
    send("w -2");
    assert(app.sel == 3 && app.wheel == 1);
    /* slow turns are exact for as long as they last; a long quick spin crosses the whole list */
    fresh();
    centre();
    for (int i = 0; i < 30; ++i)
        send("w -28"), pass_time(300);
    assert(app.sel == 30);
    for (int i = 0; i < 60; ++i)
        send("w -14"), pass_time(50);
    assert(app.sel == app.card_count - 1);
}

static void check_teams(void)
{
    fresh();
    turn(1);
    centre();
    assert(app.mode == TEAM_SETUP);
    centre();
    assert(app.saved.teams == 3);
    shot("teams");
    turn(1);
    for (int i = 0; i < 4; ++i)
        centre();
    assert(app.saved.rounds == 2);
    turn(1);
    centre();
    open_deck(MIX_SURPRISE);
    for (int i = 0; i < 6; ++i) {
        assert(app.mode == READY && app.turn == i && app.deck < DECKS);
        if (i == 1)
            shot("ready-team");
        begin();
        for (int k = 0; k < (i * 5 + 3) % 4 + 1; ++k) {
            send("k d 218");
            send("k u 218");
            pass_time(TURN_MS);
        }
        pass_time(62000);
        assert(app.mode == RESULTS);
        centre();
        assert(app.mode == BOARD && app.turn == i + 1);
        if (i == 3)
            shot("board");
        if (i == 2) { /* a look at the own decks' help doesn't change what is played */
            turn(1);
            centre();
            turn(200);
            centre();
            assert(app.mode == OWN_HELP);
            shot("own");
            back();
            back();
            assert(app.mode == BOARD && app.pick == MIX_SURPRISE);
        }
        if (i < 5)
            centre();
    }
    assert(app.score[0] == 4 + 3 && app.score[1] == 1 + 4 && app.score[2] == 2 + 1);
    shot("winner");
    centre();
    assert(app.mode == READY && !app.turn && !app.score[0]);
}

static void check_mix_and_settings(void)
{
    fresh();
    centre();
    turn(3);
    centre();
    assert(app.mode == OWN_HELP); /* an empty mix explains itself */
    shot("mix-help");
    back();
    turn(1);
    send("k d 218");
    pass_time(600);
    send("k u 218");
    assert(app.mode == DECK_LIST && pick_marked(&app, 0) && pick_words(&app, MIX_MINE) == deck_info[0].count);
    turn(3);
    send("k d 218");
    pass_time(600);
    send("k u 218");
    shot("mix");
    turn(-4);
    centre();
    assert(app.mode == READY && app.deck == MIX_MINE);
    begin();
    for (int i = 0; i < 20; ++i) {
        int w = app.played[app.count - 1].word;
        assert(w < deck_info[0].count || (w >= deck_info[3].first && w < deck_info[3].first + deck_info[3].count));
        send("k d 218"), send("k u 218"), pass_time(TURN_MS);
    }

    /* a finger drags the list and opens what it taps */
    fresh();
    centre();
    send("t d 100 250");
    send("t m 100 100");
    assert(app.scroll == 150);
    send("t u 100 100");
    assert(app.mode == DECK_LIST);
    tap(app.cards[4].x + 20, app.cards[4].y - app.scroll + 20);
    assert(app.mode == READY && app.deck == 0);

    fresh();
    turn(2);
    centre();
    turn(6);
    shot("settings");
    turn(-6);
    centre();
    assert(app.saved.time == 2);
    for (int i = 0; i < 6; ++i) {
        turn(1);
        centre();
    }
    assert(app.saved.quiet);
    app.cue = 0;
    turn(-1);
    centre();
    assert(!app.saved.quiet && app.cue == CORRECT);
    assert(app.saved.act && app.saved.costs && app.saved.gold && !app.saved.taps);
    back();
    turn(3);
    centre();
    assert(app.mode == HELP);
    shot("help-act");
    back();
    assert(app.mode == HOME && !pick_words(&app, MIX_MINE));

    /* a pass costs a point, but not below nothing; a golden card is worth two */
    app.count = 3;
    app.played[0].state = PASSED;
    app.played[1].state = PASSED;
    app.played[2].state = RIGHT;
    app.played[2].gold = 0;
    assert(round_points(&app) == 0);
    app.played[1].state = RIGHT;
    app.played[1].gold = 1;
    assert(round_points(&app) == 2);

    /* saves: kept when sound, settings only for other words, nothing when damaged */
    struct saved save = app.saved;
    save.best[0][1] = 9;
    fresh();
    app_saved(&app, &save);
    assert(app.saved.act && app.saved.best[0][1] == 9);
    save.decks ^= 1;
    fresh();
    app_saved(&app, &save);
    assert(app.saved.act && !app.saved.best[0][1]);
    save.time = 77;
    fresh();
    app_saved(&app, &save);
    assert(!app.saved.act && app.saved.time == 1);
    back();
    assert(app.mode == EXIT);
}

/* Every word is drawn whole: the largest type that takes it leaves nothing outside its box. */
static void check_words(void)
{
    fresh();
    app.mode = PLAY;
    app.count = app.open = 1;
    app.left = 60000;
    app.light = 1;
    for (int w = 0; w < WORDS + app.own_words; ++w) {
        app.played[0] = (struct played){(u16)w, OPEN, OPEN, 0};
        draw(&app);
        u32 ground = canvas[0];
        for (int y = 74; y < 270; ++y)
            if (canvas[12 * HEIGHT + HEIGHT - 1 - y] != ground ||
                canvas[362 * HEIGHT + HEIGHT - 1 - y] != ground) {
                printf("too wide: %s\n", word_text(&app, w));
                abort();
            }
        if (!strcmp(word_text(&app, w), "Everything Everywhere All at Once")) shot("play-long");
        if (!strcmp(word_text(&app, w), "Phở Bò")) shot("play-viet");
        if (!strcmp(word_text(&app, w), "Teenage Mutant Ninja Turtles")) app.played[0].gold = 1, shot("play-gold");
        if (!strcmp(word_text(&app, w), "Pachycephalosaurus")) shot("play-one");
    }
    fresh();
    app.light = 1;
    shot("home-light");
    centre();
    turn(16);
    shot("decks-light");
    back();
    turn(3);
    centre();
    shot("help-light");
}

static void check_noise(void)
{
    static const char *const good[] = {"k d 218", "k u 218", "k d 170", "k u 170", "w -28", "w 70", "w -70",
                                       "t d 90 200", "t u 90 200", "t m 90 90", "t d 300 150", "t u 300 150"};
    for (int seed = 1; seed < 12; ++seed) {
        fresh();
        srand((unsigned)seed);
        for (int i = 0; i < 30000; ++i) {
            char m[24];
            int n = rand() % 14;
            if (n < 12) {
                strcpy(m, good[n]);
            } else {
                int len = rand() % 20;
                for (int k = 0; k < len; ++k)
                    m[k] = "kwtdum -0123456789\xff"[rand() % 19];
                m[len] = 0;
            }
            app_input(&app, m, now);
            now += (u32)(rand() % 300);
            if (app_wait(&app) >= 0)
                app_tick(&app, now);
            if (i % 16 == 0)
                draw(&app);
            assert(app.count <= ROUND_MAX && app.sel >= 0 && app.scroll >= 0);
            if (app.mode == EXIT)
                app.mode = HOME, app.sel = 0;
        }
    }
}

int main(int argc, char **argv)
{
    shots = argc > 1 ? argv[1] : 0;
    now = 0xffff0000u; /* the clock wraps on the way */
    check_own();
    check_round();
    check_wheel();
    check_teams();
    check_mix_and_settings();
    check_words();
    check_noise();
    printf("Charades checks passed: %d decks, %d words\n", DECKS, WORDS);
    return 0;
}
