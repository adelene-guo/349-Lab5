#include <encoder.h>
#include <gpio.h>
#include <motor_driver.h>
#include <pwm.h>
#include <stdint.h>
#include <unistd.h>

#define PWM_PERIOD 4000
#define PWM_MAX_DUTY 100

#define MAX_DUTY_CYCLE 100

#define NUM_MOTORS UINT32_C(2)

#define GPIO_MOTOR_IN_ATTR \
    MODE_GP_OUTPUT, OUTPUT_PUSH_PULL, OUTPUT_SPEED_HIGH, PUPD_NONE, ALT0

static struct motor_attr motors[NUM_MOTORS];

void motor_init(enum motor_mapping motor, struct motor_attr *attr,
                struct encoder_pin_attr *enc_attr)
{
    motors[motor] = *attr;

    gpio_init(attr->motor_in1.port, attr->motor_in1.num, GPIO_MOTOR_IN_ATTR);
    gpio_init(attr->motor_in2.port, attr->motor_in2.num, GPIO_MOTOR_IN_ATTR);
    gpio_init(attr->motor_en.port, attr->motor_en.num, MODE_ALT,
              OUTPUT_PUSH_PULL, OUTPUT_SPEED_VERY_HIGH, PUPD_PULL_DOWN,
              attr->timer.gpio_alt);

    encoder_init((enum encoder_mapping)motor, enc_attr);

    IS_COMP = (attr->timer.is_comp) ? 1 : 0;
    timer_start_pwm(PWM_PERIOD, 0, attr->timer.timer, attr->timer.channel);
}

int sys_motor_set(enum motor_mapping motor, uint32_t duty_cycle,
                  direction_t direction)
{   
    if ((uint32_t)motor >= NUM_MOTORS || duty_cycle > MAX_DUTY_CYCLE ||
        (uint32_t)direction > STOP) return -1;

    struct motor_attr attr = motors[motor];

    if (direction == FREE || direction == STOP) duty_cycle = 0;
    uint32_t compare = (PWM_PERIOD * duty_cycle) / PWM_MAX_DUTY;
    timer_set_duty_cycle(attr.timer.timer, attr.timer.channel, compare);
    
    if (direction == FREE) {
        gpio_clr(attr.motor_in1.port, attr.motor_in1.num);
        gpio_clr(attr.motor_in2.port, attr.motor_in2.num);
    } else if (direction == FORWARD || direction == BACKWARD) {
        /* The left motor is mounted in the opposite orientation. */
        bool in1_high = direction == FORWARD;
        if (motor == LEFT_MOTOR) in1_high = !in1_high;

        if (in1_high) {
            gpio_set(attr.motor_in1.port, attr.motor_in1.num);
            gpio_clr(attr.motor_in2.port, attr.motor_in2.num);
        } else {
            gpio_clr(attr.motor_in1.port, attr.motor_in1.num);
            gpio_set(attr.motor_in2.port, attr.motor_in2.num);
        }
    } else if (direction == STOP){
        gpio_set(attr.motor_in1.port, attr.motor_in1.num);
        gpio_set(attr.motor_in2.port, attr.motor_in2.num);
    }

    return 0;
}

