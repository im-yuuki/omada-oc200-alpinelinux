/* Native Ubuntu host: musl-tools, linux-libc-dev and gcc.
 * musl-gcc -Os -static -s -Wall -Wextra -idirafter /usr/include \
 *   -idirafter /usr/include/$(gcc -print-multiarch) reset-button.c -o reset-button
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MARKER "/.oc200-factory-reset"
#define BIT_SET_IN(map, key) ((map)[(key) / 8] & (1u << ((key) % 8)))

static int is_button(int fd)
{
    struct stat st, driver, expected;
    char path[128];
    unsigned char keys[KEY_MAX / 8 + 1] = {0};

    if (fstat(fd, &st) || !S_ISCHR(st.st_mode))
        return 0;
    snprintf(path, sizeof(path), "/sys/dev/char/%u:%u/device/device/driver",
             major(st.st_rdev), minor(st.st_rdev));
    return !stat(path, &driver) && !stat("/sys/bus/platform/drivers/gpio-keys", &expected)
        && driver.st_dev == expected.st_dev && driver.st_ino == expected.st_ino
        && ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) >= 0
        && BIT_SET_IN(keys, KEY_RESTART);
}

static int find_button(void)
{
    glob_t paths = {0};
    int fd = -1, clock = CLOCK_MONOTONIC;

    if (!glob("/dev/input/event*", 0, NULL, &paths)) {
        for (size_t i = 0; i < paths.gl_pathc; i++) {
            fd = open(paths.gl_pathv[i], O_RDONLY | O_CLOEXEC);
            if (fd < 0)
                continue;
            if (is_button(fd) && !ioctl(fd, EVIOCSCLOCKID, &clock))
                break;
            close(fd);
            fd = -1;
        }
    }
    globfree(&paths);
    return fd;
}

enum action { NONE, REBOOT, RESET };
struct button {
    int down, dropped;
    struct timeval start;
};

static enum action handle(struct button *b, const struct input_event *e)
{
    if (e->type == EV_SYN && e->code == SYN_DROPPED) {
        b->down = 0;
        b->dropped = 1;
    }
    if (b->dropped) {
        if (e->type == EV_SYN && e->code == SYN_REPORT)
            b->dropped = 0;
        return NONE;
    }
    if (e->type != EV_KEY || e->code != KEY_RESTART)
        return NONE;
    if (e->value == 1 && !b->down) {
        b->start = e->time;
        b->down = 1;
    }
    if (e->value != 0 || !b->down)
        return NONE;
    b->down = 0;
    if (timercmp(&e->time, &b->start, <))
        return NONE;
    struct timeval elapsed;
    timersub(&e->time, &b->start, &elapsed);
    const struct timeval reset_after = {15, 0}, cancel_after = {60, 0};
    if (timercmp(&elapsed, &cancel_after, >))
        return NONE;
    return timercmp(&elapsed, &reset_after, >) ? RESET : REBOOT;
}

static int mark_reset(void)
{
    char tmp[] = MARKER ".XXXXXX";
    static const char line[] = "OC200F2FS1\n";
    int fd = mkstemp(tmp);
    if (fd < 0)
        return -1;
    int ok = write(fd, line, sizeof(line) - 1) == sizeof(line) - 1 && !fsync(fd);
    if (!close(fd) && ok && !rename(tmp, MARKER)) {
        sync();
        return 0;
    }
    unlink(tmp);
    return -1;
}

static int reboot_cleanly(void)
{
    pid_t pid = fork();
    if (pid == 0) {
        execl("/sbin/reboot", "reboot", (char *)NULL);
        _exit(127);
    }
    if (pid < 0)
        return -1;
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR)
            return -1;
    return WIFEXITED(status) && !WEXITSTATUS(status) ? 0 : -1;
}

int main(void)
{
    int fd;
    while ((fd = find_button()) < 0)
        sleep(1);

    /* A key held at open produces no new press. Require a complete pair. */
    struct button b = {0};
    struct input_event e;
    for (;;) {
        ssize_t n = read(fd, &e, sizeof(e));
        if (n < 0 && errno == EINTR)
            continue;
        if (n != sizeof(e))
            return 1;
        enum action action = handle(&b, &e);
        if (action == NONE)
            continue;
        if (action == RESET && mark_reset()) {
            fprintf(stderr, "Cannot write reset marker\n");
            continue;
        }
        if (!reboot_cleanly())
            return 0;
        if (action == RESET) {
            if (unlink(MARKER))
                perror("Removing reset marker");
            sync();
        }
        fprintf(stderr, "Reboot failed\n");
    }
}
