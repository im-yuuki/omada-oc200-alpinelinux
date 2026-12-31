/* Test only the input state machine. No device access or reboot. */
#define main listener_main
#include "../reset-button.c"
#undef main
#include <assert.h>

static enum action hold(long sec, long usec)
{
    struct button b = {0};
    struct input_event e = {.type = EV_KEY, .code = KEY_RESTART, .value = 1};
    e.time.tv_sec = 100;
    assert(handle(&b, &e) == NONE);
    e.time.tv_sec += sec;
    e.time.tv_usec = usec;
    e.value = 2;
    assert(handle(&b, &e) == NONE);
    e.value = 0;
    return handle(&b, &e);
}

int main(void)
{
    assert(hold(0, 100000) == REBOOT);
    assert(hold(15, 0) == REBOOT);
    assert(hold(15, 1) == RESET);
    assert(hold(60, 0) == RESET);
    assert(hold(60, 1) == NONE);
    assert(hold(3600, 0) == NONE);

    struct button b = {0};
    struct input_event release = {.type = EV_KEY, .code = KEY_RESTART};
    struct input_event press = release;
    press.value = 1;
    release.time.tv_sec = 20;
    assert(handle(&b, &release) == NONE);
    assert(handle(&b, &press) == NONE);
    assert(handle(&b, &(struct input_event){.type = EV_SYN, .code = SYN_DROPPED}) == NONE);
    assert(handle(&b, &(struct input_event){.type = EV_SYN, .code = SYN_REPORT}) == NONE);
    assert(handle(&b, &release) == NONE);
    return 0;
}
