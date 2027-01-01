#ifndef KINDLE_INPUT_H
#define KINDLE_INPUT_H

typedef enum {
    EV_NONE = 0,
    EV_TAP,
    EV_SWIPE_LEFT,
    EV_SWIPE_RIGHT,
    EV_POWER_BUTTON,
    EV_IDLE_SLEEP
} InputEventType;

typedef struct {
    InputEventType type;
    int x, y;
} InputEvent;

int  kindle_input_init(void);
void kindle_input_shutdown(void);
void kindle_input_set_running_flag(const volatile int *running);

/* Wait for next touch or power button event (timeout_ms < 0 = wait forever). */
InputEvent kindle_input_wait(int timeout_ms);

/* Hardware helpers (Kindle sysfs; safe stubs on desktop) */
int  kindle_get_battery(void);
int  kindle_get_frontlight(void);
void kindle_set_frontlight(int level); /* 0..4095 */

/* Enter low-power sleep until woken (power button or cover). Restores frontlight on wake.
   app_initiated=1 when triggered by Settings->Sleep or idle timeout; 0 when triggered by powerd.
   Returns 0 on normal wake, -1 if interrupted by a termination signal. */
int  kindle_enter_sleep(int saved_frontlight, int app_initiated);

#endif
