#include "edge-task.h"
#include "systime/systime.h"

typedef enum {
    IDLE,
    DISCHARGE,
    RISE,
    CHARGE,
    FALL
} edge_state_t;

#define EMPTY_V 0.05f
#define RISE_V 2.0f
#define FULL_V 3.2f
#define FALL_V 1.3f
#define TIMEOUT_US 2000000

static edge_state_t state = IDLE;
static platform_line_mode_t line_mode;
static edge_task_callback_t func;
static uint32_t beg_us;
static uint32_t rise_us = 0;
static uint32_t fall_us = 0;

void enter(edge_state_t st, bool high) {
    state = st;
    beg_us = systime_us();
    platform_line_set(line_mode, high);
}

void finish(bool ok) {
    state = IDLE;
    func(line_mode, ok, rise_us, fall_us);
}

bool edge_task_start(platform_line_mode_t mode, edge_task_callback_t on_done) {
    if (state != IDLE) {
        return false;
    }
    line_mode = mode;
    func = on_done;
    enter(DISCHARGE, 0);
    return true;
}

void edge_task_handle(void) {
    float volt;
    uint32_t spend;
    if (state != IDLE) {
        spend = systime_us() - beg_us;
        if (spend > TIMEOUT_US) {
            finish(false);
        }
        volt = platform_voltage_read();
    }
    switch (state)
    {
        case IDLE:
            break;
        case DISCHARGE:
            if (volt < 0.05) enter(RISE, 1);
            break;
        case RISE:
            if (volt > 2) {
                rise_us = spend;
                enter(CHARGE, 1);
            }
            break;
        case CHARGE:
            if (volt > 3.2) enter(FALL, 0);
            break;
        case FALL:
            if (volt < 1.3) {
                fall_us = spend;
                finish(true);
            }
            break;
    }
}