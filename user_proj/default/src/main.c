/** @file main.c
 *  @brief Encoder based wheel position control using a periodic PID task.
 */
#include <349_lib.h>
#include <349_peripheral.h>
#include <349_threads.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>

/** @brief ticks for one revolution */
#define TICKS_PER_REV 1200

#define MAX_TARGET_SPEED_RPM 100

/** @brief motor speed bounds*/
#define MAX_MOTOR_SPEED 50
#define MIN_MOTOR_SPEED 0
#define MIN_RUNNING_DUTY 20

/** @brief pid thread period*/
#define CONTROL_PERIOD_TICKS 50 /* 1 kHz scheduler */

/** @brief uart thread period*/
#define UART_PERIOD_TICKS 100

/** @brief LCD thread period*/
#define LCD_PERIOD_TICKS 500

#define LCD_LINE_CHARS 16

/** @brief converts ticks to RPM; 1 tick is 1ms (60000ms per min)*/
#define TICKS_TO_RPM(delta) ((delta) * 60000 / (TICKS_PER_REV*CONTROL_PERIOD_TICKS))


/** @brief PID gains to be tuned */
#define GAIN_SCALE 1000
#define KP 150      /* 0.15 duty points per speed unit */
#define KI 5        /* 0.005 duty points per accumulated error unit */
#define KD 0        /* start with no D */
#define PID_INTEGRAL_LIMIT 1000

/** @brief Set sign to -1 if forward motion decrements */
#define LEFT_ENCODER_FORWARD_SIGN -1
#define RIGHT_ENCODER_FORWARD_SIGN 1

#define NUM_ENCODERS 2

static volatile int32_t wheel_position[NUM_ENCODERS];
static volatile int32_t wheel_speed_rpm[NUM_ENCODERS];
static volatile int32_t speed_error[NUM_ENCODERS];
static volatile int32_t pid_p[NUM_ENCODERS];
static volatile int32_t pid_i[NUM_ENCODERS];
static volatile int32_t pid_d[NUM_ENCODERS];
static uint8_t previous_encoder_state[NUM_ENCODERS];
static bool encoder_state_initialized[NUM_ENCODERS];

/** @brief Tick change based on transition, indexed by (previous << 2) | current. */
static const int8_t quadrature_delta[16] = {
     0,  1, -1,  0,
    -1,  0,  0,  1,
     1,  0,  0, -1,
     0, -1,  1,  0
};

static void encoder_update(uint32_t encoder, uint32_t a, uint32_t b)
{
    uint8_t state = (uint8_t)(((a & 1) << 1) | (b & 1));
    if (!encoder_state_initialized[encoder]) {
        previous_encoder_state[encoder] = state;
        encoder_state_initialized[encoder] = true;
        return;
    }

    uint8_t transition = (uint8_t)((previous_encoder_state[encoder] << 2) | state);
    //depends if forward means decrement or increment
    int32_t sign = encoder == LEFT_ENCODER ? LEFT_ENCODER_FORWARD_SIGN
                                           : RIGHT_ENCODER_FORWARD_SIGN;
    //find change in wheel position based on transition, update wheel position
    wheel_position[encoder] += sign * quadrature_delta[transition];
    previous_encoder_state[encoder] = state;
}

static void left_encoder_callback(uint32_t a, uint32_t b)
{
    encoder_update(LEFT_ENCODER, a, b);
}

static void right_encoder_callback(uint32_t a, uint32_t b)
{
    encoder_update(RIGHT_ENCODER, a, b);
}

static uint32_t clamp_duty(int32_t output)
{
    int32_t duty=output;
    //keep within bounds
    if (duty > MAX_MOTOR_SPEED) duty = MAX_MOTOR_SPEED;
    if (duty <= MIN_MOTOR_SPEED) duty = MIN_MOTOR_SPEED;
    return (uint32_t)duty;
}

static void drive_wheel(motor_t motor, int32_t speed, int32_t target,
                        int32_t *integral, int32_t *previous_error)
{
    if (target <= 0) *integral = 0;
    int32_t error = target - speed;

    /* Feed forward from the target so higher requested speeds produce
     * higher duty even when the measured error is small. */
    int32_t base_duty = 0;
    if (target > 0) {
        base_duty = MIN_RUNNING_DUTY +
            (target * (MAX_MOTOR_SPEED - MIN_RUNNING_DUTY)) /
                MAX_TARGET_SPEED_RPM;
    }

    int32_t derivative = error - *previous_error;
    int32_t correction = (KP*error + KI*(*integral) + KD*derivative) /
                         GAIN_SCALE;
    int32_t raw = base_duty + correction;

    /* anti-windup: only integrate if not saturated in the direction of the error */
    if (!((raw >= MAX_MOTOR_SPEED && error > 0) || (raw <= MIN_MOTOR_SPEED && error < 0))) {
        *integral += error;
        if (*integral > PID_INTEGRAL_LIMIT) *integral = PID_INTEGRAL_LIMIT;
        if (*integral < -PID_INTEGRAL_LIMIT) *integral = -PID_INTEGRAL_LIMIT;
    }
    int32_t out = base_duty +
                  (KP*error + KI*(*integral) + KD*derivative) / GAIN_SCALE;

    speed_error[motor] = error;
    pid_p[motor] = KP*error;
    pid_i[motor] = KI*(*integral);
    pid_d[motor] = KD*derivative;
    *previous_error = error;

    // pid controlled duty cycle
    uint32_t duty = clamp_duty(out);
    if (target <= 0) duty = 0;
    else if (duty < MIN_RUNNING_DUTY) duty = MIN_RUNNING_DUTY;
    motor_set(motor, duty, MOTOR_FORWARD);
    char line[LCD_LINE_CHARS+1];
    lcd_set_cursor(0, 0);
    snprintf(line, sizeof(line), "d: %ld t: %ld", duty, target);
    lcd_print(line);
}

static void pid_thread(void *argument UNUSED)
{
    int32_t integral_left = 0;
    int32_t integral_right = 0;
    int32_t previous_error_left = 0;
    int32_t previous_error_right = 0;
    int32_t previous_position_left = 0;
    int32_t previous_position_right = 0;

    while (1) {
        // read wheel position
        int32_t left_position = wheel_position[LEFT_ENCODER];
        int32_t right_position = wheel_position[RIGHT_ENCODER];
        int32_t target = (get_target_speed() * 100) / MAX_TARGET_SPEED_RPM;

        // get speed in rpm based on change in ticks since previous position
        wheel_speed_rpm[LEFT_ENCODER] = TICKS_TO_RPM(left_position-previous_position_left);
        wheel_speed_rpm[RIGHT_ENCODER] = TICKS_TO_RPM(right_position-previous_position_right);
        previous_position_left = left_position;
        previous_position_right = right_position;

        // call drive wheel
        drive_wheel(LEFT_MOTOR, (wheel_speed_rpm[LEFT_ENCODER] * 100)/MAX_TARGET_SPEED_RPM, target,
                    &integral_left, &previous_error_left);
        drive_wheel(RIGHT_MOTOR, (wheel_speed_rpm[RIGHT_ENCODER] * 100)/MAX_TARGET_SPEED_RPM, target,
                    &integral_right, &previous_error_right);
        wait_until_next_period();
    }
}

static void uart_thread(void *argument UNUSED)
{
    while (1) {
        printf("%ld,%ld\n",
               (wheel_speed_rpm[LEFT_ENCODER] * 100)/MAX_TARGET_SPEED_RPM, (wheel_speed_rpm[RIGHT_ENCODER] * 100)/MAX_TARGET_SPEED_RPM);
        fflush(stdout);
        wait_until_next_period();
    }
}

static void lcd_thread(void *argument UNUSED)
{
    char line[LCD_LINE_CHARS+1];
    //int show_right = 0;

    while (1) {
        lcd_set_cursor(0, 0);
        // snprintf(line, sizeof(line), "%c error:%d", 
        //          show_right ? 'R' : 'L', (int)speed_error[show_right]);
        lcd_print(line);

        // lcd_set_cursor(1, 0);
        // snprintf(line, sizeof(line), "P%d I%d D%d",
        //          (int)pid_p[show_right], (int)pid_i[show_right], (int)pid_d[show_right]);
        // lcd_print(line);

        // show_right = !show_right;
        wait_until_next_period();
    }
}

int main(UNUSED int argc, UNUSED char const *argv[])
{
    ABORT_ON_ERROR(register_encoder_callback(LEFT_ENCODER,
                                               left_encoder_callback));
    ABORT_ON_ERROR(register_encoder_callback(RIGHT_ENCODER,
                                               right_encoder_callback));
    
    ABORT_ON_ERROR(thread_init(3, 512, NULL, 0));
    ABORT_ON_ERROR(thread_create(pid_thread, 0, 3, CONTROL_PERIOD_TICKS, NULL));
    ABORT_ON_ERROR(thread_create(uart_thread, 1, 5, UART_PERIOD_TICKS, NULL)); // placeholder C value
    ABORT_ON_ERROR(thread_create(lcd_thread, 2, 40, LCD_PERIOD_TICKS, NULL));
    ABORT_ON_ERROR(scheduler_start(1000));

    return RET_0349;
}
