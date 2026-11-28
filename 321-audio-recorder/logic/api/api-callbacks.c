#include "api-commands.h"

#include <stdint.h>
#include <stdbool.h>
#include <math.h>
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
#include "platform/platform.h"
#include "telemetry-task/telemetry-task.h"
#include "block-task/block-task.h"
#include "api.h"

#define TELEMETRY_DEFAULT_PERIOD_MS 100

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

static void cmd_get_voltage(const command_t *command) {
    printf("voltage: %.3f V\n", platform_voltage_read());
}

static void cmd_get_temp(const command_t *command) {
    printf("temp: %.1f C\n", platform_temp_read());
}

static void cmd_tm_start(const command_t *command) {
    uint32_t period = TELEMETRY_DEFAULT_PERIOD_MS;
    if (command->argc > 1 || (command->argc == 1 && !parse_u32(command->argv[0], &period))) {
        printf("error: usage tm_start [<period_ms>]\n");
        return;
    }
    if (!telemetry_task_start(period)) {
        printf("error: period_ms must be at least 10\n");
        return;
    }
    printf("telemetry: started, period %lu ms\n", period);
}

static void cmd_tm_stop(const command_t *command) {
    telemetry_task_stop();
    printf("telemetry: stopped\n");
}

static void cmd_charge_on(const command_t *command) {
    platform_charge_set(true);
    printf("charge: on\n");
}

static void cmd_charge_off(const command_t *command) {
    platform_charge_set(false);
    printf("charge: off\n");
}

static void cmd_timer_blink_start(const command_t *command) {
    uint32_t period;
    if (command->argc != 1 || !parse_u32(command->argv[0], &period)) {
        printf("error: usage timer_blink_start <period_ms>\n");
        return;
    }
    if (!platform_blink_start(period)) {
        printf("error: period_ms must be 10..60000\n");
        return;
    }
    led_task_set_state(LED_STATE_OFF);
    printf("timer_blink: started, period %lu ms\n", period);
}

static void cmd_timer_blink_stop(const command_t *command) {
    uint32_t toggles = platform_blink_stop();
    printf("timer_blink: stopped, %lu toggles\n", toggles);
}

static void cmd_cap_start(const command_t *command) {
    uint32_t N;
    uint32_t period_us;
    if (command->argc != 2 || !parse_u32(command->argv[0], &N) || !parse_u32(command->argv[1], &period_us)) {
        printf("error: usage cap_start <N> <period_us>\n");
        return;
    }
    if ( N == 0 || N > PLATFORM_CAPTURE_MAX || period_us < 10) {
        printf("error: N must be 1..2000, period_us at least 10\n");
        return;
    }
    if (telemetry_task_get_state() == TELEMETRY_STATE_RUN || !platform_capture_start(N, period_us)) {
        printf("error: adc busy\n");
        return;
    }
    printf("capture: started, %lu samples, period %lu us\n", N, period_us);
}

static void cmd_cap_dump(const command_t *command) {
    if (!platform_capture_done()) {
        printf("error: no capture\n");
        return;
    }
    platform_capture_t ans;
    platform_capture_get(&ans);
    printf("capture: %lu samples, period %lu us, interval %lu..%lu us, handler %.1f %%\n", 
           ans.count, ans.period_us, ans.min_interval_us, ans.max_interval_us, ans.handler_percent);
    for (int i = 0; i != ans.count; i++) {
        if (i % 16 == 0) {
            printf("cap: %u ", ans.samples[i]);
        } else if (i % 16 == 15 || i == ans.count - 1) {
            printf("%u\n", ans.samples[i]);
        } else {
            printf("%u ", ans.samples[i]);
        }
    }
}

static void cmd_dma_cap(const command_t *command) {
    uint32_t n;
    if (command->argc != 1 || !parse_u32(command->argv[0], &n)) {
        printf("error: usage dma_cap <N>\n");
        return;
    }
    if (n == 0 || n > PLATFORM_BLOCK_MAX) {
        printf("error: N must be 1..8192\n");
        return;
    }
    if (!block_task_start(n, &print_dma_cap)) {
        printf("error: adc busy\n");
        return;
    }
}

#define STREAM_BLINK_PERIOD_MS 250

static void cmd_stream_start(const command_t *command) {
    uint32_t bits = 16;
    if (command->argc > 1 || (command->argc == 1 && !parse_u32(command->argv[0], &bits)) || !(bits == 8 || bits == 16)) {
        printf("error: usage stream_start [8|16]\n");
        return;
    }
    if (!stream_task_start((uint8_t)bits)) {
        printf("error: adc busy\n");
        return;
    }

    platform_blink_start(STREAM_BLINK_PERIOD_MS);
    led_task_set_state(LED_STATE_OFF);

    printf("stream: started, 44100 Hz, %lu bit\n", bits);
}

static void cmd_stream_stop(const command_t *command) {
    stream_task_stop();
    platform_blink_stop();

    printf("stream: stopped, %lu frames, %lu samples, %lu overruns\n",
            stream_task_get_frames(), stream_task_get_samples(), stream_task_get_overruns());
}

static void cmd_generate_tone(const command_t *command) {
    uint32_t freq;
    if (command->argc != 1 || !parse_u32(command->argv[0], &freq)) {
        printf("error: usage generate_tone <Hz>]\n");
        return;
    }
    if (!platform_tone_set(freq)) {
        printf("error: Hz must be 0 or 20..20000\n");
        return;
    }
    if (freq == 0) {
        printf("tone: off\n");
    } else {
        printf("tone: %lu Hz\n", freq);
    }
}

static void cmd_hang(const command_t *command)
{
    printf("hang: superloop stopped\n");

    // суперцикл больше не идёт, прерывания приходят как прежде
    while (1)
    {
    }
}

static void cmd_wdt_enable(const command_t *command) {
    uint32_t time;
    if (command->argc != 1 || !parse_u32(command->argv[0], &time)) {
        printf("error: usage wdt_enable <timeout_ms>\n");
        return;
    }
    if (!platform_watchdog_enable(time)) {
        printf("error: timeout_ms must be 1..8388\n");
        return;
    }
    printf("wdt: enabled, timeout %lu ms\n", time);
}

static void cmd_reset_reason(const command_t *command) {
    uint32_t restarts;
    if (platform_watchdog_caused_reset(&restarts)) {
        printf("reset: watchdog, restarts %lu\n", restarts);
    } else {
        printf("reset: other, restarts %lu\n", restarts);
    }
}

// среднее и отклонение от среднего в кодах АЦП: среднеквадратичное и наибольшее
static void block_stats(const uint16_t *samples, uint32_t count, float *mean, float *rms, float *peak)
{
    uint32_t sum = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        sum += samples[i];
    }
    int32_t center = (int32_t)(sum / count);

    // в целых числах: в float на 8192 отсчётах ядро считало бы в 24 раза дольше
    uint64_t squares = 0;
    uint32_t largest = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        int32_t deviation = (int32_t)samples[i] - center;
        uint32_t size = deviation < 0 ? -deviation : deviation;
        squares += (uint64_t)(deviation * deviation);
        if (size > largest)
        {
            largest = size;
        }
    }

    *mean = (float)sum / count;
    *rms = sqrtf((float)squares / count);
    *peak = (float)largest;
}

void print_mic_bias(const uint16_t *samples, uint32_t count, uint32_t time_us) {
    float mean, rms, peak;
    block_stats(samples, count, &mean, &rms, &peak);
    printf("mic: bias %.3f V\n", mean / 1000);
}

void print_mic_level(const uint16_t *samples, uint32_t count, uint32_t time_us) {
    float mean, rms, peak;
    block_stats(samples, count, &mean, &rms, &peak);
    printf("mic: level %.1f mV rms, peak %1.f mV, %lu ms\n", rms, peak, time_us);
}

static void cmd_mic_bias(const command_t *command) {
    block_task_start(4410, &print_mic_bias);
}

#define MIC_DEFAULT_WINDOW_MS 100

static void cmd_mic_level(const command_t *command) {
    uint32_t n = MIC_DEFAULT_WINDOW_MS;
    if (command->argc > 1 || (command->argc == 1 && !parse_u32(command->argv[0], &n))) {
        printf("error: usage mic_level [<ms>]\n");
        return;
    }
    if (n == 0 || n > 185) {
        printf("error: ms must be 1..185\n");
        return;
    }
    block_task_start(n * 4410, &print_mic_level);
}

const api_command_t  api_commands[] = {
    { "info", "device passport", cmd_info },
    { "uptime", "time since reset", cmd_uptime_info },
    { "pi_start", "calculate pi: pi_start [terms]", cmd_start_pi },
    { "pi", "result of calculate pi", cmd_pi },
    { "led_period", "set the blinking period", cmd_led_period },
    { "led_enable", "switch the LED to the 'on' state.", cmd_led_enable },
    { "led_disable", "switch the LED to the 'off' state.", cmd_led_disable },
    { "led_blink", "switch the LED to the 'blinking' state.", cmd_led_blink },
    { "button", "the state of the button and the number of presses.", cmd_button_enable },
    { "profiling", "the results of the stopwatches", cmd_profiling },
    { "profiling_reset", "reset the stopwatch results.", cmd_profiling_reset },
    { "get_voltage", "voltage on GP26, ADC input 0", cmd_get_voltage },
    { "get_temp", "chip temperature, degrees Celsius", cmd_get_temp },
    { "tm_start", "start telemetry", cmd_tm_start },
    { "tm_stop", "stop telemetry", cmd_tm_stop },
    { "charge_on", "enable capacitor charging", cmd_charge_on },
    { "charge_off", "disable capacitor charging", cmd_charge_off },
    { "timer_blink_start", "blink led by timer: timer_blink_start <period_ms>", cmd_timer_blink_start },
    { "timer_blink_stop", "stop timer blink, number of toggles", cmd_timer_blink_stop },
    { "cap_start", "starts the capture", cmd_cap_start },
    { "cap_dump", "prints the summary", cmd_cap_dump },
    { "dma_cap", "starts measure adc with dma", cmd_dma_cap },
    { "stream_start", "starts measure adc with dma and double buffer", cmd_stream_start },
    { "stream_stop", "stop measure adc with dma and double buffer", cmd_stream_stop },
    { "generate_tone", "generate tone with PWM in hz", cmd_generate_tone },
    { "hang", "stop superloop", cmd_hang },
    { "wdt_enable", "enable watchdog timer", cmd_wdt_enable },
    { "reset_reason", "print last reset reason", cmd_reset_reason },
    { "mic_bias", "start cap a block with 4410 meas and print its mean", cmd_mic_bias },
    { "mic_level", "start cap a block with <N> meas and print its rms and peak", cmd_mic_level },
};

const uint32_t api_command_count = sizeof(api_commands) / sizeof(api_commands[0]);
