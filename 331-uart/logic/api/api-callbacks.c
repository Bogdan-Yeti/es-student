#include "api-commands.h"

#include <stdint.h>
#include <stdbool.h>
#include "profiling/profiling.h"
#include "device/device.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <errno.h>
#include "led-task/led-task.h"
#include "button-task/button-task.h"
#include "pi-task/pi-task.h"
#include "firmware.h"
#include "systime/systime.h"
#include "edge-task/edge-task.h"
#include "uart-task/uart-task.h"

static bool parse_u32(const char *text, uint32_t *value)
{
    if (!isdigit((unsigned char)text[0]))
    {
        return false;
    }

    char *end;
    errno = 0;
    unsigned long number = strtoul(text, &end, 10);

    if (*end != '\0' || errno == ERANGE || number > UINT32_MAX)
    {
        return false;
    }

    *value = (uint32_t)number;
    return true;
}

static void cmd_info(const command_t *command)
{
    device_info_t info;
    device_get_info(&info);

    printf("name: %s\n", FIRMWARE_NAME);
    printf("version: %s\n", FIRMWARE_VERSION);
    printf("project: %s\n", FIRMWARE_PROJECT);
    printf("repo: %s\n", FIRMWARE_REPO);
    printf("board: %s\n", info.board_type);
    printf("serial: %s\n", info.serial_num);
    printf("chip: manufacturer 0x%03lx, part 0x%04lx, revision %lu\n", info.manufacturer, info.part, info.revision);
    printf("pico-sdk: %s\n", info.pico_sdk);
}

static void cmd_uptime_info(const command_t *command) 
{
    printf("uptime: %lu ms\n", systime_ms());
}

static void cmd_start_pi(const command_t *command)
{
    uint32_t CALC_PI_TERMS = 1000000;
    if (command->argc > 1 || (command->argc == 1 && !parse_u32(command->argv[0], &CALC_PI_TERMS))) {
        printf("error: usage pi_start [<terms>]\n");
        return;
    }
    if (CALC_PI_TERMS <= 0) {
        printf("error: terms must be greater than 0\n");
        return;
    }
    if (pi_task_get_state() == PI_COUNTING) {
        printf("error: pi is busy\n");
        return;
    }
    pi_task_start(CALC_PI_TERMS);

    printf("pi: started, %lu terms\n", CALC_PI_TERMS);
}

static void cmd_pi(const command_t *command) {
    double res;
    uint32_t time;
    switch (pi_task_get_state()) {
        case PI_NOT_RUNNING:
            printf("pi: not started\n");
            break;
        case PI_COUNTING:
            printf("pi: running\n");
            break;
        case PI_READY:
            pi_task_get_result(&res, &time);
            printf("pi: %.9f in %lu ms\n", res, time);
            break;
    }
}

static void print_led_state(void) {
    char *state;
    switch (led_task_get_state()) {
        case LED_STATE_OFF:
            state = "off";
            break;
        case LED_STATE_ON:
            state = "on";
            break;
        case LED_STATE_BLINK:
            state = "blink";
            break;
        default:
            state = "unknown";
            break;
    }
    uint32_t period = led_task_get_period_ms();
    printf("led: %s, period %lu ms\n", state, period);
}

static void cmd_led_period(const command_t *command)
{
    uint32_t period_ms;

    if (command->argc != 1 || !parse_u32(command->argv[0], &period_ms))
    {
        printf("error: usage led_period <period_ms>\n");
        return;
    }

    // годится ли такой период, решает задача светодиода
    if (!led_task_set_period_ms(period_ms))
    {
        printf("error: period_ms must be greater than 0\n");
        return;
    }

    // ответ: состояние и период светодиода
    print_led_state();
}

static void cmd_led_enable(const command_t *command) {
    led_task_set_state(LED_STATE_ON);
    print_led_state();
}

static void cmd_led_disable(const command_t *command) {
    led_task_set_state(LED_STATE_OFF);
    print_led_state();
}

static void cmd_led_blink(const command_t *command) {
    led_task_set_state(LED_STATE_BLINK);
    print_led_state();
}

static void cmd_button_enable(const command_t *command) {
    char *state;
    if (button_task_is_pressed()) {
        state = "pressed";
    } else {
        state = "released";
    }
    printf("button: %s, presses %u\n", state, button_task_get_press_count());
}

static void cmd_profiling(const command_t *command) {
    if (!PROFILING_ENABLED) {
        printf("profiling is disabled in this build\n");
        return;
    }
    for (int i = 0; i != CLOCK_NUM; i++) {
        profiling_result_t res;
        profiling_get(i, &res);
        printf("%-10s count %-20lu mean %.2f us max %lu us\n", res.name, res.count, res.avg, res.max);
    }
}

static void cmd_profiling_reset(const command_t *command) {
    profiling_reset();
    printf("profiling reset\n");
}

void print_edge(platform_line_mode_t mode, bool ok, uint32_t rise_us, uint32_t fall_us) {
    if (!ok) {
        printf("edge <pp|od>: timeout\n");
        return;
    }
    char *m = (mode == PLATFORM_LINE_PUSH_PULL) ? "pp" : "od";
    printf("edge %s: rise %.1f ms, fall %.1f ms\n", m, rise_us / 1000.0f, fall_us / 1000.0f);
}

static void cmd_edge(const command_t *command) {
    if (command->argc != 1 || (strcmp(command->argv[0], "od") && strcmp(command->argv[0], "pp")))
    {
        printf("error: usage edge pp|od\n");
        return;
    }
    if (!edge_task_start(!strcmp(command->argv[0], "pp") ? PLATFORM_LINE_PUSH_PULL : PLATFORM_LINE_OPEN_DRAIN,
                         print_edge)) 
    {
        printf("error: edge is busy\n");
        return;
    }
}

void print_bytes(const uint8_t *rx_data, size_t size) {
    for (size_t n = 0; n < size; n++) {
        if (isprint(rx_data[n]) == 0) {
            putchar('.');
        } else {
            putchar(rx_data[n]);
        }
    }
}

void print_errors(uint32_t errors) {
    if (!errors) {
        printf("err: none\n");
    } else {
        uint8_t fe = (errors >> 0) & 1;
        uint8_t pe = (errors >> 1) & 1;
        uint8_t be = (errors >> 2) & 1;
        uint8_t oe = (errors >> 3) & 1;
        printf("err: %u %u %u %u\n", fe, pe, be, oe);
    }
}

static void cmd_loop(const command_t *command) {
    if (command->argc != 1 || (strcmp(command->argv[0], "internal") && strcmp(command->argv[0], "pins")))
    {
        printf("error: usage loop internal|pins\n");
        return;
    }
    platform_uart_loop_set(strcmp(command->argv[0], "internal") ? false : true);
    printf("loop: %s\n", command->argv[0]);
}

void print_echo(const uint8_t *data, size_t size, uint32_t errors) {

    printf("rx: ");
    print_bytes(data, size);
    putchar(' ');
    print_errors(errors);
}

const uint8_t MAX_LEN = 32;

static void cmd_echo(const command_t *command) {
    if (command->argc != 1)
    {
        printf("error: usage echo <text>\n");
        return;
    }
    if (strlen(command->argv[0]) > MAX_LEN) {
        printf("error: text longer than 32\n");
        return;
    }
    if (!uart_task_start(PLATFORM_UART0, PLATFORM_UART0, (const uint8_t *)command->argv[0], strlen(command->argv[0]), print_echo)) {
        printf("error: uart is busy\n");
        return;
    }
}

const api_command_t  api_commands[] = {
    { "info", "device passport", cmd_info },
    { "uptime", "time since reset", cmd_uptime_info },
    { "pi_start", "calculate pi: pi_start [terms]", cmd_start_pi },
    { "pi", "result of calculate pi", cmd_pi },
    { "led_period", "set the blinking period", cmd_led_period},
    { "led_enable", "switch the LED to the 'on' state.", cmd_led_enable},
    { "led_disable", "switch the LED to the 'off' state.", cmd_led_disable},
    { "led_blink", "switch the LED to the 'blinking' state.", cmd_led_blink},
    { "button", "the state of the button and the number of presses.", cmd_button_enable},
    { "profiling", "the results of the stopwatches", cmd_profiling },
    { "profiling_reset", "reset the stopwatch results.", cmd_profiling_reset },
    { "edge", "rise and fall of the RC line: edge pp|od", cmd_edge },
    { "loop", "UART0 loopback: loop internal|pins", cmd_loop },
    { "echo", "text through UART0 and back: echo <text>", cmd_echo }
};

const uint32_t api_command_count = sizeof(api_commands) / sizeof(api_commands[0]);