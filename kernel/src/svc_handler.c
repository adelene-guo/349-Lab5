/**
 * @file svc_handler.c
 *
 * @brief This handler is called when a SVC instruction is executed.
 * It extracts the SVC number and arguments from the stack, 
 * calls the appropriate system call handler, and stores the return value back on the stack. 
 *
 * @date 11/3/2026
 *
 * @author Adie and Alexis
 */

#include <stdint.h>
#include <debug.h>
#include <syscall.h>
#include <servok.h>
#include <svc_num.h>
#include <syscall_thread.h>
#include <syscall_mutex.h>
#include <lcd_driver.h>
#include <motor_driver.h>
#include <exti.h>

/** @brief Documents UNUSED. */
#define UNUSED __attribute__((unused))

/** @brief Documents svc c handler. */
void svc_c_handler(uint32_t *psp) {
  uint8_t *svc_instr = (uint8_t *)psp[6] - 2;   // address of the svc instruction
  uint8_t svc_num = svc_instr[0];               // low byte of the halfword = immediate
  int return_val;
  switch (svc_num) {
    case SVC_WRITE:
      return_val = sys_write((int)psp[0], (char *)psp[1], (int)psp[2]);
      break;
    case SVC_READ:
      return_val = sys_read((int)psp[0], (char *)psp[1], (int)psp[2]);
      break;
    case SVC_SBRK:
      return_val = (int)sys_sbrk((int)psp[0]);
      break;
    case SVC_EXIT:
      sys_exit((int)psp[0]);
      return_val = 0;
      break;
    case SVC_SERVO_ENABLE:
      return_val = sys_servo_enable((uint8_t)psp[0], (uint8_t)psp[1]);
      break;
    case SVC_SERVO_SET:
      return_val = sys_servo_set((uint8_t)psp[0], (uint8_t)psp[1]);
      break;
    case SVC_THR_INIT:
      return_val = (int)sys_thread_init((uint32_t)psp[0], (uint32_t)psp[1],
                                    (void *)psp[2], (uint32_t)psp[3]);
      break;
    case SVC_THR_CREATE:
      return_val = sys_thread_create((void *)psp[0], psp[1], psp[2], psp[3],
                                    (void *)psp[8]);
      break;
    case SVC_SCHD_START:
      return_val = (int)sys_scheduler_start((uint32_t)psp[0]);
      break;
    case SVC_THR_KILL:
      sys_thread_kill();
      return_val = 0;
      break;
    case SVC_WAIT:
      sys_wait_until_next_period();
      return_val = 0;
      break;
    case SVC_TIME:
      return_val = (uint32_t)sys_get_time();
      break;
    case SVC_PRIORITY:
      return_val = (uint32_t)sys_get_priority();
      break;
    case SVC_THR_TIME:
      return_val = (uint32_t)sys_thread_time();
      break;
    case SVC_MUT_INIT:
      return_val = (int)(uintptr_t)sys_mutex_init(psp[0]);
      break;
    case SVC_MUT_LOK:
      sys_mutex_lock((void *)psp[0]);
      return_val = 0;
      break;
    case SVC_MUT_ULK:
      sys_mutex_unlock((void *)psp[0]);
      return_val = 0;
      break;
    case SVC_LCD_PRINT:
      lcd_print((char *)psp[0]);
      return_val = 0;
      break;
    case SVC_LCD_SET_CURSOR:
      lcd_set_cursor((uint8_t) psp[0], (uint8_t) psp[1]);
      return_val = 0;
      break;
    case SVC_LCD_CLEAR:
      lcd_clear();
      return_val = 0;
      break;
    case SVC_REG_ENC_CALLBACK:
      return_val = sys_register_encoder_callback((uint32_t) psp[0], (void *) psp[1]);
      break;
    case SVC_SET_MOTOR:
      return_val = sys_motor_set((enum motor_mapping) psp[0], (uint32_t) psp[1], (direction_t) psp[2]);
      break;
    case SVC_GET_TARGET_SPEED:
      return_val = sys_get_target_speed();
      break;
    default:
      return_val = -1;
      break;
  }

  psp[0] = (uint32_t)return_val;
}
