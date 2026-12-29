/* SPDX-License-Identifier: MIT
 * Charades on the Q2: the framebuffer, the input socket and the files, by plain system calls.
 * MIPS startup and syscall trampoline from Buddy by Diamond Bond. See ../LICENSE.txt.
 */
#include "app.h"

long sc(long n, long a, long b, long c, long d, long e, long f);
__asm__(".text\n.set noreorder\n.globl sc\nsc:\n"
        "move $2, $4\nmove $4, $5\nmove $5, $6\nmove $6, $7\n"
        "lw $7, 16($29)\nlw $8, 20($29)\nlw $9, 24($29)\n"
        "addiu $29, $29, -32\nsw $8, 16($29)\nsw $9, 20($29)\n"
        "syscall\naddiu $29, $29, 32\n"
        "beqz $7, 1f\nnop\nsubu $2, $0, $2\n1: jr $31\nnop\n"
        ".globl __start\n__start:\n"
        "lw $4, 0($29)\naddiu $5, $29, 4\nli $8, -8\nand $29, $29, $8\naddiu $29, $29, -32\n"
        "jal q2_main\nnop\nmove $4, $2\nli $2, 4246\nsyscall\n1: b 1b\nnop\n.set reorder\n");

enum { SYS_fork = 4002, SYS_execve = 4011, SYS_setuid = 4023, SYS_setgid = 4046, SYS_geteuid = 4049,
       SYS_dup2 = 4063, SYS_setgroups = 4081, SYS_nanosleep = 4166, SYS_send = 4178, SYS_socketpair = 4184, SYS_prctl = 4192, SYS_exit = 4246,
       SYS_read = 4003, SYS_write = 4004, SYS_open = 4005, SYS_close = 4006, SYS_unlink = 4010,
       SYS_rename = 4038, SYS_mkdir = 4039, SYS_ioctl = 4054, SYS_mmap = 4090, SYS_munmap = 4091,
       SYS_fsync = 4118, SYS_bind = 4169, SYS_recv = 4175, SYS_socket = 4183, SYS_poll = 4188,
       SYS_getdents64 = 4219, SYS_clock_gettime = 4263 };
enum { FBIOGET_VSCREENINFO = 0x4600, FBIOGET_FSCREENINFO = 0x4602, FBIOPAN_DISPLAY = 0x4606 };
enum { O_WRONLY = 1, O_RDWR = 2, O_CREAT = 0x100, O_TRUNC = 0x200, O_DIRECTORY = 0x10000,
       O_CLOEXEC = 0x80000, MSG_DONTWAIT = 0x40, MSG_NOSIGNAL = 0x4000, EINTR = 4 };

#define INPUT_SOCKET "/tmp/q2-charade.input.sock"
#define SEEN_FILE "/tmp/q2-addon.seen"
#define Q2_APP_ID "charade"
#include "q2_app_dir_fs.h"

static struct app app;
static char file_text[OWN_TEXT];

void *memset(void *dest, int value, __SIZE_TYPE__ length)
{
    unsigned char *p = dest;
    while (length--)
        *p++ = (unsigned char)value;
    return dest;
}

void *memcpy(void *dest, const void *src, __SIZE_TYPE__ length)
{
    unsigned char *d = dest;
    const unsigned char *s = src;
    while (length--)
        *d++ = *s++;
    return dest;
}

static u32 now_ms(void)
{
    long t[2] = {0};
    sc(SYS_clock_gettime, 1, (long)t, 0, 0, 0, 0); /* CLOCK_MONOTONIC */
    return (u32)t[0] * 1000u + (u32)t[1] / 1000000u;
}

/* A whole file, at most cap bytes; -1 when it can't be read or is longer. */
static long read_file(const char *path, void *to, long cap)
{
    int fd = (int)sc(SYS_open, (long)path, O_CLOEXEC, 0, 0, 0, 0);
    if (fd < 0)
        return -1;
    long n = 0, got = 1;
    char more;
    while (n < cap) {
        got = sc(SYS_read, fd, (long)((char *)to + n), cap - n, 0, 0, 0);
        if (got == -EINTR)
            continue;
        if (got <= 0)
            break;
        n += got;
    }
    if (got > 0 && sc(SYS_read, fd, (long)&more, 1, 0, 0, 0) > 0)
        got = -1;
    sc(SYS_close, fd, 0, 0, 0, 0, 0);
    return got < 0 ? -1 : n;
}

static void load(void)
{
    static struct saved saved;
    if (read_file(q2_app_path("userdata/state"), &saved, sizeof saved) == (long)sizeof saved)
        app_saved(&app, &saved);
}

/* Written whole beside the old one, then renamed over it. */
static void save(void)
{
    const char *path = q2_app_path("userdata/state.new");
    app.dirty = 0;
    int fd = (int)sc(SYS_open, (long)path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644, 0, 0, 0);
    if (fd < 0)
        return;
    int ok = sc(SYS_write, fd, (long)&app.saved, sizeof app.saved, 0, 0, 0) == (long)sizeof app.saved &&
             sc(SYS_fsync, fd, 0, 0, 0, 0, 0) == 0;
    if (sc(SYS_close, fd, 0, 0, 0, 0, 0))
        ok = 0;
    if (!ok || sc(SYS_rename, (long)path, (long)q2_app_path("userdata/state"), 0, 0, 0, 0))
        sc(SYS_unlink, (long)path, 0, 0, 0, 0, 0);
}

static int before(const char *a, const char *b)
{
    while (*a && *a == *b)
        ++a, ++b;
    return (unsigned char)*a < (unsigned char)*b;
}

/* userdata/decks/ *.txt, by name */
static void load_own_decks(void)
{
    static char names[OWN_DECKS][96];
    static union { char bytes[4096]; long long align; } dir;
    int count = 0;
    sc(SYS_mkdir, (long)q2_app_path("userdata"), 0755, 0, 0, 0, 0);
    sc(SYS_mkdir, (long)q2_app_path("userdata/decks"), 0755, 0, 0, 0, 0);
    int fd = (int)sc(SYS_open, (long)q2_app_path("userdata/decks"), O_DIRECTORY | O_CLOEXEC, 0, 0, 0, 0);
    if (fd < 0)
        return;
    long size;
    while ((size = sc(SYS_getdents64, fd, (long)&dir, sizeof dir, 0, 0, 0)) > 0)
        for (long at = 0; at < size; at += *(unsigned short *)(dir.bytes + at + 16)) {
            const char *name = dir.bytes + at + 19;
            unsigned n = q2fs_len(name);
            if (n < 5 || n >= sizeof names[0] || name[0] == '.' || name[n - 4] != '.' ||
                (name[n - 3] | 32) != 't' || (name[n - 2] | 32) != 'x' || (name[n - 1] | 32) != 't')
                continue;
            int slot = count < OWN_DECKS ? count++ : OWN_DECKS;
            while (slot > 0 && before(name, names[slot - 1])) {
                if (slot < OWN_DECKS)
                    q2fs_join(names[slot], sizeof names[0], names[slot - 1], "", 0);
                --slot;
            }
            if (slot < OWN_DECKS)
                q2fs_join(names[slot], sizeof names[0], name, "", 0);
        }
    sc(SYS_close, fd, 0, 0, 0, 0, 0);
    for (int i = 0; i < count; ++i) {
        char path[128];
        q2fs_join(path, sizeof path, "userdata/decks/", names[i], 0);
        long n = read_file(q2_app_path(path), file_text, sizeof file_text);
        if (n > 0)
            app_own(&app, names[i], file_text, (unsigned)n);
    }
}

/* ---- the buzzer ----
 *
 * The Q2's own speaker is a buzzer that the X2000's MCU clicks when "buzzer" is written to /dev/mcu,
 * and only root may open that. So q2app asks for root, and this opens the buzzer, gives root up for
 * good, and only then goes on: no file, socket or input is touched before that. The buzzer goes to a
 * helper process that holds nothing else, as a click waits on the MCU and the clock mustn't. */
enum { APP_UID = 1000, GID_VIDEO = 28, NO_NEW_PRIVS = 38, MCU_TIMEOUT_US = 300000 };
#define MCU_WRITE 0x80044d76u

static int clicker = -1; /* our end of the helper's socket */

static int drop_root(void)
{
    static const unsigned groups[] = {GID_VIDEO};
    if (sc(SYS_geteuid, 0, 0, 0, 0, 0, 0) != 0)
        return 1;
    return !sc(SYS_setgroups, 1, (long)groups, 0, 0, 0, 0) && !sc(SYS_setgid, APP_UID, 0, 0, 0, 0, 0) &&
           !sc(SYS_setuid, APP_UID, 0, 0, 0, 0, 0) && !sc(SYS_prctl, NO_NEW_PRIVS, 1, 0, 0, 0, 0);
}

/* The helper, "q2-charade buzzer": the buzzer is its 0 and the game's cues its 1. The game's end
 * closes them, and that ends it. */
static int click_cues(void)
{
    static const struct { unsigned char clicks, gap_ms; } patterns[CUES] = {
        [TICK] = {1, 0}, [START] = {3, 60}, [CORRECT] = {2, 80}, [PASS] = {1, 0}, [BUZZER] = {8, 45}};
    unsigned char cue;
    long n;
    while ((n = sc(SYS_read, 1, (long)&cue, 1, 0, 0, 0)) == 1 || n == -EINTR) {
        if (n != 1 || cue >= CUES)
            continue;
        for (int i = 0; i < patterns[cue].clicks; ++i) {
            struct { const char *data; int size; unsigned timeout; } click = {"buzzer", 7, MCU_TIMEOUT_US};
            long pause[2] = {0, patterns[cue].gap_ms * 1000000L};
            if (i)
                sc(SYS_nanosleep, (long)pause, 0, 0, 0, 0, 0);
            if (sc(SYS_ioctl, 0, (long)MCU_WRITE, (long)&click, 0, 0, 0) <= 0)
                break;
        }
    }
    return 0;
}

/* The helper is this program started again, so it has none of the game's memory, and every other
 * file is closed on the way (O_CLOEXEC). */
static void start_clicker(int mcu)
{
    int ends[2];
    if (mcu < 0)
        return; /* no root, or no buzzer: the game is silent */
    if (!sc(SYS_socketpair, 1, 2 | O_CLOEXEC, 0, (long)ends, 0, 0)) { /* AF_UNIX, MIPS SOCK_STREAM */
        long pid = sc(SYS_fork, 0, 0, 0, 0, 0, 0);
        if (!pid) {
            const char *path = q2_app_path("q2-charade");
            const char *argv[] = {path, "buzzer", 0}, *environment[] = {0};
            if (sc(SYS_dup2, mcu, 0, 0, 0, 0, 0) == 0 && sc(SYS_dup2, ends[1], 1, 0, 0, 0, 0) == 1)
                sc(SYS_execve, (long)path, (long)argv, (long)environment, 0, 0, 0);
            sc(SYS_exit, 127, 0, 0, 0, 0, 0);
        }
        sc(SYS_close, ends[1], 0, 0, 0, 0, 0);
        if (pid > 0)
            clicker = ends[0];
        else
            sc(SYS_close, ends[0], 0, 0, 0, 0, 0);
    }
    sc(SYS_close, mcu, 0, 0, 0, 0, 0);
}

static void click(void)
{
    unsigned char cue = (unsigned char)app.cue;
    app.cue = NO_CUE;
    if (clicker >= 0 && cue)
        sc(SYS_send, clicker, (long)&cue, 1, MSG_DONTWAIT | MSG_NOSIGNAL, 0, 0);
}

static int bind_input(void)
{
    struct { unsigned short family; char path[108]; } address = {1, INPUT_SOCKET};
    int fd = (int)sc(SYS_socket, 1, 1, 0, 0, 0, 0); /* AF_UNIX, MIPS SOCK_DGRAM */
    if (fd < 0)
        return -1;
    sc(SYS_unlink, (long)INPUT_SOCKET, 0, 0, 0, 0, 0);
    if (!sc(SYS_bind, fd, (long)&address, sizeof address, 0, 0, 0))
        return fd;
    sc(SYS_close, fd, 0, 0, 0, 0, 0);
    return -1;
}

/* Q2 Pod ends a game after two minutes without input. During a round nobody may press anything for
 * longer than that, so this counts as input (caps word seen; older firmware has no such file). */
static void stay_awake(void)
{
    int fd = (int)sc(SYS_open, (long)SEEN_FILE, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666, 0, 0, 0);
    if (fd < 0)
        return;
    sc(SYS_write, fd, (long)"1", 1, 0, 0, 0);
    sc(SYS_close, fd, 0, 0, 0, 0, 0);
}

/* Q2 Pod's [IPOD] LIGHT=0/1 is dark/light; Auto inherits the
 * existing framebuffer appearance before the game draws over it. */
static int screen_light(const u32 *pixels, unsigned stride)
{
    unsigned bright = 0, count = 0;
    for (int x = 45; x < 330; x += 45)
        for (int y = 60; y < 270; y += 35) {
            u32 c = pixels[x * stride + HEIGHT - 1 - y];
            unsigned l = ((c >> 16) & 255u) * 299u +
                         ((c >> 8) & 255u) * 587u +
                         (c & 255u) * 114u;
            bright += l > 128000u;
            ++count;
        }
    return bright > count / 2;
}

/* A whole number from Q2 Pod's settings, or the fallback. */
static int setting(const char *section, const char *key, int fallback)
{
    static long size = -2; /* read once: file_text serves the own decks after this */
    if (size == -2)
        size = read_file("/mnt/data/config.ini", file_text, sizeof file_text - 1);
    if (size < 0)
        return fallback;
    file_text[size] = 0;
    int inside = 0;
    for (const char *p = file_text; *p;) {
        while (*p == ' ' || *p == '\t')
            ++p;
        const char *want = *p == '[' ? section : key;
        const char *q = *p == '[' ? p + 1 : p;
        while (*want && *q == *want)
            ++q, ++want;
        if (*p == '[') {
            inside = !*want && *q == ']';
        } else if (inside && !*want) {
            while (*q == ' ' || *q == '\t')
                ++q;
            if (*q++ == '=') {
                while (*q == ' ' || *q == '\t')
                    ++q;
                int n = 0, digits = 0;
                for (; *q >= '0' && *q <= '9' && digits < 5; ++q, ++digits)
                    n = n * 10 + *q - '0';
                return digits ? n : fallback;
            }
        }
        while (*p && *p != '\n')
            ++p;
        if (*p)
            ++p;
    }
    return fallback;
}

static void show(u32 *to, unsigned stride)
{
    draw(&app);
    for (int x = 0; x < WIDTH; ++x) {
        u32 *row = to + (unsigned)x * stride;
        const u32 *from = canvas + x * HEIGHT;
        for (int i = 0; i < HEIGHT; ++i)
            row[i] = from[i];
    }
}

int q2_main(int argc, char **argv)
{
    if (argc == 2 && argv[1][0] == 'b') /* Q2 Pod itself gives this game no arguments */
        return click_cues();
    /* The two devices, then never root again. */
    int fb = (int)sc(SYS_open, (long)"/dev/fb0", O_RDWR | O_CLOEXEC, 0, 0, 0, 0);
    int mcu = (int)sc(SYS_open, (long)"/dev/mcu", O_RDWR | O_CLOEXEC, 0, 0, 0, 0);
    if (!drop_root())
        return 126;
    q2_app_dir_init(argc, argv);
    start_clicker(mcu);
    unsigned var[40], fix[17];
    if (fb < 0 || sc(SYS_ioctl, fb, FBIOGET_VSCREENINFO, (long)var, 0, 0, 0) ||
        sc(SYS_ioctl, fb, FBIOGET_FSCREENINFO, (long)fix, 0, 0, 0))
        return 1;
    unsigned stride = fix[11] / sizeof(u32), front = var[5];
    if (var[0] != HEIGHT || var[1] != WIDTH || var[4] || var[6] != 32 ||
        var[8] != 16 || fix[11] % sizeof(u32) || stride < HEIGHT)
        return 1;
    unsigned rows = fix[5] / fix[11];
    if (rows > var[3])
        rows = var[3];
    if (rows < WIDTH || front > rows - WIDTH)
        return 1;
    long mapped = sc(SYS_mmap, 0, (long)fix[5], 3, 1, fb, 0); /* RW, MAP_SHARED */
    if (mapped < 0 && mapped >= -4095)
        return 1;
    u32 *memory = (u32 *)mapped;
    int input = bind_input();
    if (input < 0)
        return 1;

    long clock[2] = {0};
    sc(SYS_clock_gettime, 0, (long)clock, 0, 0, 0, 0);
    app_init(&app, (u32)clock[0] * 2654435761u ^ (u32)clock[1]);
    int light = setting("IPOD", "LIGHT", 2), percent = setting("Q2POD", "WHEELSENSITIVITY", 50);
    app.light = light < 2 ? light : screen_light(memory + front * stride, stride);
    if (percent >= 10 && percent <= 200)
        app.wheel_step = 28 * 50 / percent;
    load();
    load_own_decks();
    app_start(&app);
    app.now = now_ms();

    unsigned visible = front;
    int can_pan = rows >= 2 * WIDTH && (front == 0 || front == WIDTH);
    struct { int fd; short events, revents; } wait = {input, 1, 0};
    int redraw = 1;
    u32 awake = app.now;
    while (app.mode != EXIT) {
        if (redraw) {
            if (can_pan) {
                unsigned back = visible ? 0 : WIDTH;
                show(memory + back * stride, stride);
                var[5] = back;
                if (sc(SYS_ioctl, fb, FBIOPAN_DISPLAY, (long)var, 0, 0, 0) == 0)
                    visible = back;
                else
                    can_pan = 0;
            }
            /* Some framebuffer modes reject page flips. Draw on the visible page. */
            if (!can_pan)
                show(memory + visible * stride, stride);
            redraw = 0;
        }
        /* The card is never written with the clock running. */
        if (app.dirty && app.mode != PLAY && app.mode != COUNT)
            save();

        long ready = sc(SYS_poll, (long)&wait, 1, app_wait(&app), 0, 0, 0);
        if (ready < 0 && ready != -EINTR)
            break;
        u32 now = now_ms();
        if (app_wait(&app) >= 0)
            redraw |= app_tick(&app, now);
        if (ready > 0) {
            if (!(wait.revents & 1))
                break;
            char message[64];
            long n;
            while (app.mode != EXIT &&
                   (n = sc(SYS_recv, input, (long)message, sizeof message - 1, MSG_DONTWAIT, 0, 0)) > 0) {
                message[n] = 0;
                redraw |= app_input(&app, message, now);
            }
        }
        if (app.cue)
            click();
        if (app_busy(&app) && now - awake > 30000) {
            stay_awake();
            awake = now;
        }
    }
    if (app.dirty)
        save();

    if (visible != front) {
        var[5] = front;
        sc(SYS_ioctl, fb, FBIOPAN_DISPLAY, (long)var, 0, 0, 0);
    }
    sc(SYS_close, input, 0, 0, 0, 0, 0);
    sc(SYS_unlink, (long)INPUT_SOCKET, 0, 0, 0, 0, 0);
    sc(SYS_munmap, mapped, (long)fix[5], 0, 0, 0, 0);
    sc(SYS_close, fb, 0, 0, 0, 0, 0);
    return app.mode == EXIT ? 0 : 1;
}
