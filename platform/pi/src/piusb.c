/* SPDX-License-Identifier: MIT */
/* The Pi USB port (proto/piusb.h). A stock Pi (no dtoverlay=dwc2 line) runs the port as a USB host with its
 * dwc_otg driver, so a sound card on it only needs snd-usb-audio, which nb_usbcard_driver loads. A Pi set up for
 * the Mac link has the dwc2 line, and its role is the dr_mode of that line in /boot/usercfg.txt: the Mac link
 * (peripheral) or a USB host for a sound card (host). The role is boot config, so setting it writes the file and
 * schedules a reboot of the Pi, which nextboxd performs when nb_usbrole_reboot_due says so; setting the role the
 * Pi booted with cancels a pending reboot. get reads the file once and keeps the role, which set updates: the page
 * image of HOME asks on the audio thread, so no file is read there (sloop_page.c core_page_warm reads it first). set
 * reads the file before it remounts /boot, so /boot is remounted only to write a change. The file logic
 * (nb_usbrole_get_at, nb_usbrole_set_at) is pure and host-tested; the remount and the reboot are thin wrappers that
 * fail cleanly off the Pi. */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>
#if defined(__linux__)
#include <sys/reboot.h>
#endif
#include "../../proto/piusb.h"

#define NB_USBROLE_BOOT    "/boot"
#define NB_USBROLE_CFG     "/boot/usercfg.txt"
#define NB_USBROLE_MAX     4096        /* the most of usercfg.txt read or written */
#define NB_USBROLE_PATHMAX 256
#define NB_USBROLE_DWC2    "dtoverlay=dwc2"
#define NB_USBROLE_DRMODE  "dr_mode="
#define NB_USBCARD_PORT    "/sys/bus/usb/devices/1-1"   /* the device on the Pi's one port, while it is a host */

static int g_boot = -1;                 /* the role the Pi booted with, captured at the first read; -1 not yet */
static int g_cfg = -1;                  /* the configured role of g_file, kept by get and set; -1 not read yet */
static int g_pending;                   /* a reboot is scheduled */
static uint64_t g_deadline;             /* monotonic ms when the reboot is due */
static unsigned g_delay_ms = 1000;     /* the reply must reach the app before the Pi goes down */
static const char *g_file = NB_USBROLE_CFG;
static const char *g_port = NB_USBCARD_PORT;
static int remount_boot(const char *opt);
static int (*g_remount)(const char *opt) = remount_boot;
static int run_tool(const char *const argv[]);
static int (*g_tool)(const char *const argv[]) = run_tool;

static uint64_t now_ms(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

/* the role of a dr_mode value, NB_USBROLE_* */
static int role_of(const char *v, size_t n)
{
    if (n == 10 && !memcmp(v, "peripheral", 10)) return NB_USBROLE_LINK;
    if (n == 4 && !memcmp(v, "host", 4)) return NB_USBROLE_CARD;
    return NB_USBROLE_UNKNOWN;
}

/* the dwc2 line in the config text, or NULL: the line must begin with dtoverlay=dwc2 and end the name at a comma,
 * a carriage return or the end of the line, so dtoverlay=dwc2foo does not match. */
static char *dwc2_line(char *text)
{
    for (char *p = text; *p;) {
        char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        if (len >= 14 && !memcmp(p, NB_USBROLE_DWC2, 14) &&
            (len == 14 || p[14] == ',' || p[14] == '\r'))
            return p;
        if (!eol) break;
        p = eol + 1;
    }
    return NULL;
}

/* the end of the line content (before the newline or carriage return) */
static char *line_end(char *line)
{
    char *e = line;
    while (*e && *e != '\n' && *e != '\r') e++;
    return e;
}

/* the dr_mode value within the dwc2 line: its start in *v and its length in *n, 1 when found, 0 when the line has
 * none. The value sits at the line start or after a comma (so xdr_mode= does not match) and runs to the next
 * comma or the line end. Does not modify the text. */
static int drmode_value(char *line, char **v, size_t *n)
{
    char *lend = line_end(line);
    for (char *p = line; p + 8 <= lend; p++)
        if ((p == line || p[-1] == ',') && !memcmp(p, NB_USBROLE_DRMODE, 8)) {
            char *s = p + 8, *e = s;
            while (e < lend && *e != ',') e++;
            *v = s; *n = (size_t)(e - s);
            return 1;
        }
    return 0;
}

/* the configured role of a config text, NB_USBROLE_* */
static int parse_role(char *text)
{
    char *line = dwc2_line(text);
    char *v; size_t n;
    if (!line || !drmode_value(line, &v, &n)) return NB_USBROLE_UNKNOWN;
    return role_of(v, n);
}

/* reads the whole file into buf (cap bytes, NUL-terminated); 0 ok, -1 on an error or a file of cap bytes or more */
static int read_file(const char *path, char *buf, size_t cap)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;
    ssize_t n = read(fd, buf, cap - 1);
    char c;
    ssize_t more = n == (ssize_t)(cap - 1) ? read(fd, &c, 1) : 0;
    close(fd);
    if (n < 0 || more != 0) return -1;
    buf[n] = 0;
    return 0;
}

/* what a set of role does to the file at path: 0 nothing to write (it says role already), 1 a write, -1 refused (a
 * bad role, an unreadable file, no dwc2 line); *cur the role it says */
static int set_needs(const char *path, int role, char *buf, size_t cap, int *cur)
{
    if (role != NB_USBROLE_LINK && role != NB_USBROLE_CARD) return -1;
    if (read_file(path, buf, cap) != 0 || !dwc2_line(buf)) return -1;
    *cur = parse_role(buf);
    return *cur != role;
}

/* writes len bytes to path through path.new (fsynced, renamed); 0 ok */
static int write_file(const char *path, const char *buf, size_t len)
{
    char tmp[NB_USBROLE_PATHMAX];
    int n = snprintf(tmp, sizeof tmp, "%s.new", path);
    if (n < 0 || (size_t)n >= sizeof tmp) return -1;
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return -1;
    int ok = write(fd, buf, len) == (ssize_t)len && fsync(fd) == 0;
    if (close(fd) != 0) ok = 0;
    if (ok) ok = rename(tmp, path) == 0;
    if (!ok) unlink(tmp);
    return ok ? 0 : -1;
}

/* rewrites the dr_mode value of the dwc2 line in text (cap bytes, NUL-terminated) to the role name, inserting
 * ,dr_mode=name when the line has none; 0 ok, -1 on no dwc2 line or a result of cap bytes or more */
static int rewrite(char *text, size_t cap, int role)
{
    const char *name = role == NB_USBROLE_CARD ? "host" : "peripheral";
    char *line = dwc2_line(text);
    if (!line) return -1;
    char *lend = line_end(line);
    char *v; size_t n;
    if (drmode_value(line, &v, &n)) {
        char *e = v + n;
        size_t need = strlen(text) - n + strlen(name);
        if (need >= cap) return -1;
        memmove(v + strlen(name), e, strlen(e) + 1);
        memcpy(v, name, strlen(name));
    } else {
        char ins[24];
        int n = snprintf(ins, sizeof ins, ",%s%s", NB_USBROLE_DRMODE, name);
        size_t need = strlen(text) + (size_t)n;
        if (n < 0 || need >= cap) return -1;
        memmove(lend + n, lend, strlen(lend) + 1);
        memcpy(lend, ins, (size_t)n);
    }
    return 0;
}

int nb_usbrole_get_at(const char *path)
{
    char buf[NB_USBROLE_MAX];
    if (read_file(path, buf, sizeof buf) != 0) return NB_USBROLE_UNKNOWN;
    return parse_role(buf);
}

int nb_usbrole_get(void)
{
    if (g_cfg < 0) {
        g_cfg = nb_usbrole_get_at(g_file);
        if (g_boot < 0) g_boot = g_cfg;  /* the first read is the boot config */
    }
    return g_cfg;
}

int nb_usbrole_set_at(const char *path, int role)
{
    char buf[NB_USBROLE_MAX];
    int cur;
    int need = set_needs(path, role, buf, sizeof buf, &cur);
    if (need < 0) return -1;
    if (g_boot < 0) g_boot = cur;        /* the first read is the boot config */
    if (need) {
        if (rewrite(buf, sizeof buf, role) != 0) return -1;
        if (write_file(path, buf, strlen(buf)) != 0) return -1;
    }
    /* the config now says role: reboot when it differs from the booted role, else no reboot is needed */
    if (role == g_boot) g_pending = 0;
    else { g_pending = 1; g_deadline = now_ms() + g_delay_ms; }
    return 0;
}

/* runs the system tool argv[0] (a NULL-ended argv) from /sbin, /bin or /usr/sbin and waits for it; 0 when it
 * exited 0. Off the Pi the exec or the tool fails and this returns -1. */
static int run_tool(const char *const argv[])
{
    static const char *const dirs[] = { "/sbin/", "/bin/", "/usr/sbin/" };
    char path[NB_USBROLE_PATHMAX];
    for (unsigned i = 0; i < sizeof dirs / sizeof *dirs; i++) {
        int n = snprintf(path, sizeof path, "%s%s", dirs[i], argv[0]);
        if (n < 0 || (size_t)n >= sizeof path) return -1;
        pid_t p = fork();
        if (p == 0) { execv(path, (char *const *)argv); _exit(127); }
        if (p < 0) return -1;
        int st = 0;
        while (waitpid(p, &st, 0) < 0)
            if (errno != EINTR) return -1;
        if (WIFEXITED(st) && WEXITSTATUS(st) == 0) return 0;
        if (!WIFEXITED(st) || WEXITSTATUS(st) != 127) return -1;   /* the tool ran and failed */
    }
    return -1;
}

/* mount -o remount,rw|ro /boot, as pi-access.md does by hand; 0 ok. A failure fails the set before the file is
 * touched. */
static int remount_boot(const char *opt)
{
    const char *const argv[] = { "mount", "-o", opt, NB_USBROLE_BOOT, NULL };
    return g_tool(argv);
}

int nb_usbrole_set(int role)
{
    char buf[NB_USBROLE_MAX];
    int cur, r;
    int need = set_needs(g_file, role, buf, sizeof buf, &cur);
    if (need < 0) return -1;             /* refused before /boot is touched */
    if (need) {
        if (g_remount("remount,rw") != 0) return -1;
        r = nb_usbrole_set_at(g_file, role);
        g_remount("remount,ro");
        if (r == 0) sync();
    } else {
        r = nb_usbrole_set_at(g_file, role);   /* nothing to write: the schedule only */
    }
    if (r == 0) g_cfg = role;
    return r;
}

int nb_usbrole_reboot_due(void) { return g_pending && now_ms() >= g_deadline; }

int nb_usbrole_reboot(void)
{
    static const char *const argv[] = { "reboot", NULL };
    g_pending = 0;
    sync();
    if (g_tool(argv) == 0) return 0;     /* init stops the services, unmounts and reboots: this process included */
#if defined(__linux__)
    if (g_tool == run_tool) reboot(RB_AUTOBOOT);   /* no reboot command: at once, after the sync above */
#endif
    return -1;
}

int nb_usbcard_driver(void)
{
    static const char *const argv[] = { "modprobe", "-q", "snd-usb-audio", NULL };
    if (access(g_port, F_OK) != 0) return 0;
    return g_tool(argv) == 0 ? 1 : -1;
}

void nb_usbrole_reboot_delay(unsigned ms) { g_delay_ms = ms; }

void nb_usbrole_file(const char *path) { g_file = path ? path : NB_USBROLE_CFG; g_cfg = -1; }

void nb_usbrole_remount(int (*fn)(const char *opt)) { g_remount = fn ? fn : remount_boot; }

void nb_usbrole_tool(int (*fn)(const char *const argv[])) { g_tool = fn ? fn : run_tool; }

void nb_usbcard_port(const char *path) { g_port = path ? path : NB_USBCARD_PORT; }

void nb_usbrole_reset(void)
{
    g_boot = -1; g_cfg = -1; g_pending = 0; g_deadline = 0; g_delay_ms = 1000;
    g_file = NB_USBROLE_CFG; g_remount = remount_boot; g_tool = run_tool; g_port = NB_USBCARD_PORT;
}
