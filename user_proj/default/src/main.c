/** @file main.c
 *  @brief Encoder based wheel position control using a periodic PID task.
 */
#include <349_lib.h>
#include <349_peripheral.h>
#include <349_threads.h>
#include <stdlib.h>
#include <stdint.h>

/** @brief ticks for one revolution */
#define TICKS_PER_REV 1200

/** @brief motor speed bounds*/
#define MAX_MOTOR_SPEED 20
#define MIN_MOTOR_SPEED 0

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
#define PID_KP_NUM 2
#define PID_KP_DEN 20
#define PID_KI_DEN 1
#define PID_KD_DEN 5
#define PID_INTEGRAL_LIMIT (MAX_MOTOR_SPEED*PID_KI_DEN)

/** @brief Set sign to -1 if forward motion decrements */
#define LEFT_ENCODER_FORWARD_SIGN 1
#define RIGHT_ENCODER_FORWARD_SIGN -1

#define NUM_ENCODERS 2

static volatile int32_t wheel_position[NUM_ENCODERS];
static volatile int32_t wheel_speed_rpm[NUM_ENCODERS];
static volatile int32_t speed_error[NUM_ENCODERS];
static volatile int32_t pid_p[NUM_ENCODERS];
static volatile int32_t pid_i[NUM_ENCODERS];
static volatile int32_t pid_d[NUM_ENCODERS];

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
    uint8_t previous = (uint8_t)((((a & 1) ^ 1) << 1) | (b & 1));
    //define transition as (prev, curr)
    uint8_t transition = (uint8_t)((previous << 2) | state);
    //depends if forward means decrement or increment
    int32_t sign = encoder == LEFT_ENCODER ? LEFT_ENCODER_FORWARD_SIGN
                                           : RIGHT_ENCODER_FORWARD_SIGN;
    //find change in wheel position based on transition, update wheel position
    wheel_position[encoder] += sign * quadrature_delta[transition];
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
    if (duty < MIN_MOTOR_SPEED) duty = MIN_MOTOR_SPEED;
    return (uint32_t)duty;
}

static void drive_wheel(motor_t motor, int32_t speed, int32_t target,
                        int32_t *integral, int32_t *previous_error)
{
    int32_t error = target - speed;

    //update integral, keep it in bounds
    *integral += error;
    if (*integral > PID_INTEGRAL_LIMIT) *integral = PID_INTEGRAL_LIMIT;
    if (*integral < -PID_INTEGRAL_LIMIT) *integral = -PID_INTEGRAL_LIMIT;
    //calculate derivative
    int32_t derivative = error - *previous_error;
    //pid terms
    int32_t p = (error*PID_KP_NUM) / PID_KP_DEN;
    int32_t i = *integral / PID_KI_DEN;
    int32_t d = derivative / PID_KD_DEN;
    *previous_error = error;

    speed_error[motor] = error;
    pid_p[motor] = p;
    pid_i[motor] = i;
    pid_d[motor] = d;

    // pid controlled duty cycle
    motor_set(motor, clamp_duty(p+i+d), MOTOR_FORWARD);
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
        int32_t target = get_target_speed();

        // get speed in rpm based on change in ticks since previous position
        wheel_speed_rpm[LEFT_ENCODER] = TICKS_TO_RPM(left_position-previous_position_left);
        wheel_speed_rpm[RIGHT_ENCODER] = TICKS_TO_RPM(right_position-previous_position_right);
        previous_position_left = left_position;
        previous_position_right = right_position;

        // call drive wheel
        drive_wheel(LEFT_MOTOR, wheel_speed_rpm[LEFT_ENCODER], target,
                    &integral_left, &previous_error_left);
        drive_wheel(RIGHT_MOTOR, wheel_speed_rpm[RIGHT_ENCODER], target,
                    &integral_right, &previous_error_right);
        wait_until_next_period();
    }
}

static void uart_thread(void *argument UNUSED)
{
    while (1) {
        printf("%ld,%ld\n",
               wheel_speed_rpm[LEFT_ENCODER], wheel_speed_rpm[RIGHT_ENCODER]);
        fflush(stdout);
        wait_until_next_period();
    }
}

static void lcd_thread(void *argument UNUSED)
{
    char line[LCD_LINE_CHARS+1];
    uint32_t side = LEFT_MOTOR;

    while (1) {
        lcd_clear();
        lcd_set_cursor(0, 0);
        snprintf(line, sizeof(line), "%c error:%ld", 
                 side==(LEFT_MOTOR ? 'L':'R'),
                 speed_error[side]);
        lcd_print(line);

        lcd_set_cursor(1, 0);
        snprintf(line, sizeof(line), "P%ld I%ld D%ld",
                 pid_p[side], pid_i[side], pid_d[side]);
        lcd_print(line);

        side = (side+1)%NUM_ENCODERS;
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
    ABORT_ON_ERROR(thread_create(lcd_thread, 2, 30, LCD_PERIOD_TICKS, NULL));
    ABORT_ON_ERROR(scheduler_start(1000));

    return RET_0349;
}
