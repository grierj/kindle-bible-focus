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

/* Wait for next touch or power button event (timeout_ms < 0 = wait forever). */
InputEvent kindle_input_wait(int timeout_ms);

/* Hardware helpers (Kindle sysfs; safe stubs on desktop) */
int  kindle_get_battery(void);
int  kindle_get_frontlight(void);
void kindle_set_frontlight(int level); /* 0..4095 */

/* Enter low-power sleep until power button pressed. Restores frontlight on wake. */
void kindle_enter_sleep(int saved_frontlight);

#endif
