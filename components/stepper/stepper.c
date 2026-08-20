#include "stepper.h"

#include <stdlib.h>

#include "driver/gpio.h"
#include "driver/gptimer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "esp_check.h"
#include "esp_log.h"


/* ============================================================
 * GPIO
 * ============================================================
 */

#define STEPPER_IN1 GPIO_NUM_16
#define STEPPER_IN2 GPIO_NUM_17
#define STEPPER_IN3 GPIO_NUM_25
#define STEPPER_IN4 GPIO_NUM_26


/* ============================================================
 * STEP MODE
 * ============================================================
 */

#define STEPPER_HALF_STEP  0
#define STEPPER_FULL_STEP  1

/*
 * Select step width here.
 */
#define STEPPER_MODE STEPPER_FULL_STEP


/* ============================================================
 * SPEED / ACCELERATION PROFILE
 * ============================================================
 *
 * Smaller period = higher speed.
 *
 * You reported that direct start below about 2500 us loses steps,
 * so the motor now starts slower and accelerates under GPTimer control.
 *
 * Recommended first test:
 *   START   3000 us
 *   CRUISE  1200 us
 *   RAMP     160 phase transitions
 *
 * If the motor loses steps after it has already accelerated,
 * increase STEPPER_CRUISE_PERIOD_US to e.g. 1400 or 1600.
 */

#define STEPPER_START_PERIOD_US    3000U
#define STEPPER_CRUISE_PERIOD_US   2000U
#define STEPPER_RAMP_STEPS          80U

/*
 * Set to 0 to disable the ramp and run at START period.
 */
#define STEPPER_ACCELERATION_ENABLE  1


/* ============================================================
 * GPTIMER
 * ============================================================
 */

#define STEPPER_TIMER_RESOLUTION_HZ 1000000U


static const char *TAG = "STEPPER";

static const gpio_num_t motor_gpio[4] = {
    STEPPER_IN1,
    STEPPER_IN2,
    STEPPER_IN3,
    STEPPER_IN4
};


/* ============================================================
 * STEP SEQUENCES
 * ============================================================
 */

#if STEPPER_MODE == STEPPER_HALF_STEP

static const uint8_t sequence[][4] = {
    {1, 0, 0, 0},
    {1, 1, 0, 0},
    {0, 1, 0, 0},
    {0, 1, 1, 0},
    {0, 0, 1, 0},
    {0, 0, 1, 1},
    {0, 0, 0, 1},
    {1, 0, 0, 1}
};

#define SEQUENCE_LENGTH 8

#elif STEPPER_MODE == STEPPER_FULL_STEP

/*
 * Full-step, two phases energized.
 */
static const uint8_t sequence[][4] = {
    {1, 1, 0, 0},
    {0, 1, 1, 0},
    {0, 0, 1, 1},
    {1, 0, 0, 1}
};

#define SEQUENCE_LENGTH 4

#else
#error "Invalid STEPPER_MODE"
#endif


/* ============================================================
 * DRIVER STATE
 * ============================================================
 */

static gptimer_handle_t s_timer = NULL;
static SemaphoreHandle_t s_done_sem = NULL;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

static volatile bool s_running = false;
static volatile bool s_stop_after_dwell = false;

static volatile int32_t s_steps_remaining = 0;
static volatile uint32_t s_total_steps = 0;
static volatile uint32_t s_steps_done = 0;

static volatile int s_direction = 1;
static volatile int s_sequence_index = 0;


/* ============================================================
 * LOW LEVEL GPIO
 * ============================================================
 */

static inline void stepper_apply_phase(int index)
{
    for (int i = 0; i < 4; i++) {
        gpio_set_level(motor_gpio[i], sequence[index][i]);
    }
}


static inline void stepper_outputs_off(void)
{
    for (int i = 0; i < 4; i++) {
        gpio_set_level(motor_gpio[i], 0);
    }
}


/* ============================================================
 * ACCELERATION PROFILE
 * ============================================================
 */

/*
 * Returns the period for the NEXT phase transition.
 *
 * Ramp is symmetric:
 *
 * START -> accelerate -> CRUISE -> decelerate -> START
 *
 * For a short move where there is not enough distance to reach
 * cruise speed, the two ramps meet automatically and create a
 * triangular speed profile.
 */
static inline uint32_t stepper_calculate_period_us(
    uint32_t steps_done,
    uint32_t steps_remaining)
{
#if STEPPER_ACCELERATION_ENABLE

    if (STEPPER_RAMP_STEPS == 0U ||
        STEPPER_START_PERIOD_US <= STEPPER_CRUISE_PERIOD_US) {
        return STEPPER_CRUISE_PERIOD_US;
    }

    /*
     * Distance, in phase transitions, from the nearest end of the move.
     * This makes acceleration and deceleration symmetrical.
     */
    uint32_t edge_distance =
        (steps_done < steps_remaining)
            ? steps_done
            : steps_remaining;

    if (edge_distance >= STEPPER_RAMP_STEPS) {
        return STEPPER_CRUISE_PERIOD_US;
    }

    uint32_t period_range =
        STEPPER_START_PERIOD_US - STEPPER_CRUISE_PERIOD_US;

    /*
     * Linear interpolation of PERIOD, all integer arithmetic.
     * No floating point in ISR.
     */
    uint32_t reduction =
        (uint32_t)(((uint64_t)period_range * edge_distance) /
                   STEPPER_RAMP_STEPS);

    return STEPPER_START_PERIOD_US - reduction;

#else
    (void)steps_done;
    (void)steps_remaining;
    return STEPPER_START_PERIOD_US;
#endif
}


/* ============================================================
 * GPTIMER ISR CALLBACK
 * ============================================================
 */

static bool stepper_timer_on_alarm(
    gptimer_handle_t timer,
    const gptimer_alarm_event_data_t *edata,
    void *user_data)
{
    (void)user_data;

    bool stop_now = false;
    bool apply_phase = false;
    bool signal_done = false;

    int phase_to_apply = 0;

    uint32_t next_period_us = STEPPER_START_PERIOD_US;


    portENTER_CRITICAL_ISR(&s_lock);

    if (!s_running) {
        portEXIT_CRITICAL_ISR(&s_lock);
        return false;
    }


    /*
     * The last motor phase remains energized until this additional alarm.
     * Then the timer and coils are switched off.
     */
    if (s_stop_after_dwell) {

        s_stop_after_dwell = false;
        s_running = false;

        stop_now = true;
        signal_done = true;

    } else if (s_steps_remaining > 0) {

        /*
         * One electrical phase transition = one half/full step,
         * depending on STEPPER_MODE.
         */
        s_sequence_index += s_direction;

        if (s_sequence_index >= SEQUENCE_LENGTH) {
            s_sequence_index = 0;
        } else if (s_sequence_index < 0) {
            s_sequence_index = SEQUENCE_LENGTH - 1;
        }

        phase_to_apply = s_sequence_index;
        apply_phase = true;

        s_steps_remaining--;
        s_steps_done++;

        if (s_steps_remaining == 0) {

            /*
             * Hold final phase briefly before de-energizing.
             */
            s_stop_after_dwell = true;
            next_period_us = STEPPER_START_PERIOD_US;

        } else {

            next_period_us = stepper_calculate_period_us(
                s_steps_done,
                (uint32_t)s_steps_remaining
            );
        }
    }

    portEXIT_CRITICAL_ISR(&s_lock);


    if (apply_phase) {
        stepper_apply_phase(phase_to_apply);
    }


    BaseType_t high_task_woken = pdFALSE;


    if (stop_now) {

        gptimer_stop(timer);
        stepper_outputs_off();

        if (signal_done && s_done_sem != NULL) {
            xSemaphoreGiveFromISR(s_done_sem, &high_task_woken);
        }

    } else {

        /*
         * Dynamic one-shot alarm.
         *
         * The timer runs continuously. We schedule the NEXT absolute alarm
         * relative to the previous alarm value, so there is no polling and
         * no software delay loop.
         */
        gptimer_alarm_config_t next_alarm = {
            .alarm_count = edata->alarm_value + next_period_us,
            .reload_count = 0,
            .flags.auto_reload_on_alarm = false
        };

        (void)gptimer_set_alarm_action(timer, &next_alarm);
    }


    return high_task_woken == pdTRUE;
}


/* ============================================================
 * INITIALIZATION
 * ============================================================
 */

esp_err_t stepper_init(void)
{
    gpio_config_t gpio_cfg = {
        .pin_bit_mask =
            (1ULL << STEPPER_IN1) |
            (1ULL << STEPPER_IN2) |
            (1ULL << STEPPER_IN3) |
            (1ULL << STEPPER_IN4),

        .mode = GPIO_MODE_OUTPUT,

        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,

        .intr_type = GPIO_INTR_DISABLE
    };

    ESP_RETURN_ON_ERROR(
        gpio_config(&gpio_cfg),
        TAG,
        "GPIO configuration failed"
    );

    stepper_outputs_off();


    s_done_sem = xSemaphoreCreateBinary();

    if (s_done_sem == NULL) {
        return ESP_ERR_NO_MEM;
    }


    gptimer_config_t timer_cfg = {
        .clk_src = GPTIMER_CLK_SRC_DEFAULT,
        .direction = GPTIMER_COUNT_UP,
        .resolution_hz = STEPPER_TIMER_RESOLUTION_HZ
    };

    ESP_RETURN_ON_ERROR(
        gptimer_new_timer(&timer_cfg, &s_timer),
        TAG,
        "GPTimer creation failed"
    );


    gptimer_event_callbacks_t callbacks = {
        .on_alarm = stepper_timer_on_alarm
    };

    ESP_RETURN_ON_ERROR(
        gptimer_register_event_callbacks(
            s_timer,
            &callbacks,
            NULL
        ),
        TAG,
        "GPTimer callback registration failed"
    );


    /*
     * One-shot alarm. Its value is updated dynamically by the ISR.
     */
    gptimer_alarm_config_t alarm_cfg = {
        .alarm_count = STEPPER_START_PERIOD_US,
        .reload_count = 0,
        .flags.auto_reload_on_alarm = false
    };

    ESP_RETURN_ON_ERROR(
        gptimer_set_alarm_action(
            s_timer,
            &alarm_cfg
        ),
        TAG,
        "GPTimer alarm configuration failed"
    );


    ESP_RETURN_ON_ERROR(
        gptimer_enable(s_timer),
        TAG,
        "GPTimer enable failed"
    );


    ESP_LOGI(
        TAG,
        "Initialized: mode=%s, start=%u us, cruise=%u us, ramp=%u",
#if STEPPER_MODE == STEPPER_HALF_STEP
        "HALF STEP",
#else
        "FULL STEP",
#endif
        (unsigned)STEPPER_START_PERIOD_US,
        (unsigned)STEPPER_CRUISE_PERIOD_US,
        (unsigned)STEPPER_RAMP_STEPS
    );

    return ESP_OK;
}


/* ============================================================
 * NON-BLOCKING MOVE
 * ============================================================
 */

esp_err_t stepper_move_async(int32_t steps)
{
    if (steps == 0) {
        return ESP_OK;
    }

    if (s_timer == NULL) {
        return ESP_ERR_INVALID_STATE;
    }


    uint32_t step_count = (uint32_t)abs(steps);


    portENTER_CRITICAL(&s_lock);

    if (s_running) {
        portEXIT_CRITICAL(&s_lock);
        return ESP_ERR_INVALID_STATE;
    }


    s_direction = (steps > 0) ? 1 : -1;

    s_steps_remaining = (int32_t)step_count;
    s_total_steps = step_count;
    s_steps_done = 0;

    s_stop_after_dwell = false;
    s_running = true;

    portEXIT_CRITICAL(&s_lock);


    /*
     * Every movement begins from t=0 with the safe START period.
     */
    esp_err_t ret = gptimer_set_raw_count(s_timer, 0);

    if (ret != ESP_OK) {
        goto start_error;
    }


    gptimer_alarm_config_t first_alarm = {
        .alarm_count = STEPPER_START_PERIOD_US,
        .reload_count = 0,
        .flags.auto_reload_on_alarm = false
    };

    ret = gptimer_set_alarm_action(s_timer, &first_alarm);

    if (ret != ESP_OK) {
        goto start_error;
    }


    ret = gptimer_start(s_timer);

    if (ret != ESP_OK) {
        goto start_error;
    }


    return ESP_OK;


start_error:

    portENTER_CRITICAL(&s_lock);

    s_running = false;
    s_stop_after_dwell = false;
    s_steps_remaining = 0;
    s_total_steps = 0;
    s_steps_done = 0;

    portEXIT_CRITICAL(&s_lock);

    return ret;
}


/* ============================================================
 * BLOCKING, BUT EVENT-DRIVEN WRAPPER
 * ============================================================
 */

esp_err_t stepper_move(int32_t steps)
{
    if (steps == 0) {
        return ESP_OK;
    }

    if (s_done_sem == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    /*
     * Clear an old completion token if a previous async operation ended.
     * This is a single semaphore operation, not polling.
     */
    (void)xSemaphoreTake(s_done_sem, 0);


    esp_err_t ret = stepper_move_async(steps);

    if (ret != ESP_OK) {
        return ret;
    }


    /*
     * Task sleeps. GPTimer + ISR run the motor.
     */
    if (xSemaphoreTake(s_done_sem, portMAX_DELAY) != pdTRUE) {
        return ESP_FAIL;
    }


    return ESP_OK;
}


/* ============================================================
 * STOP
 * ============================================================
 */

esp_err_t stepper_stop(void)
{
    if (s_timer == NULL) {
        stepper_outputs_off();
        return ESP_OK;
    }


    bool was_running;


    portENTER_CRITICAL(&s_lock);

    was_running = s_running;

    s_running = false;
    s_stop_after_dwell = false;
    s_steps_remaining = 0;
    s_total_steps = 0;
    s_steps_done = 0;

    portEXIT_CRITICAL(&s_lock);


    if (was_running) {

        esp_err_t ret = gptimer_stop(s_timer);

        if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
            return ret;
        }
    }


    stepper_outputs_off();


    if (s_done_sem != NULL) {
        xSemaphoreGive(s_done_sem);
    }


    return ESP_OK;
}


/* ============================================================
 * STATUS
 * ============================================================
 */

bool stepper_is_busy(void)
{
    bool busy;

    portENTER_CRITICAL(&s_lock);
    busy = s_running;
    portEXIT_CRITICAL(&s_lock);

    return busy;
}
