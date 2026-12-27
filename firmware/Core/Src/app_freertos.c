/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * File Name          : app_freertos.c
  * Description        : Code for freertos applications
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "FreeRTOS.h"
#include "task.h"
#include "main.h"
#include "cmsis_os.h"

#include "usb_device.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "indicator.h"
#include "iwdg.h"
#include "watchdog.h"
#include "modem_task.h"
#include "io_task.h"
#include "usb_cdc.h"
#include "diag_board.h"

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
typedef StaticTask_t osStaticThreadDef_t;
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN Variables */

/* USER CODE END Variables */
/* Definitions for io */
osThreadId_t ioHandle;
uint32_t ioTaskBuffer[ 256 ];
osStaticThreadDef_t ioTaskControlBlock;
const osThreadAttr_t io_attributes = {
  .name = "io",
  .stack_mem = &ioTaskBuffer[0],
  .stack_size = sizeof(ioTaskBuffer),
  .cb_mem = &ioTaskControlBlock,
  .cb_size = sizeof(ioTaskControlBlock),
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for modem */
osThreadId_t modemHandle;
uint32_t modemTaskBuffer[ 320 ];
osStaticThreadDef_t modemTaskControlBlock;
const osThreadAttr_t modem_attributes = {
  .name = "modem",
  .stack_mem = &modemTaskBuffer[0],
  .stack_size = sizeof(modemTaskBuffer),
  .cb_mem = &modemTaskControlBlock,
  .cb_size = sizeof(modemTaskControlBlock),
  .priority = (osPriority_t) osPriorityHigh,
};

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN FunctionPrototypes */

/* USER CODE END FunctionPrototypes */

void StartIoTask(void *argument);
void StartModemTask(void *argument);

void MX_FREERTOS_Init(void); /* (MISRA C 2004 rule 8.1) */

/* Hook prototypes */
void vApplicationIdleHook(void);
void vApplicationStackOverflowHook(xTaskHandle xTask, signed char *pcTaskName);

/* USER CODE BEGIN 2 */
void vApplicationIdleHook( void )
{
  /* Refresh the IWDG only when every task checked in since the last refresh (app/rtos/watchdog):
   * a stuck task, or one hogging the CPU so idle never runs, ends in a reset. */
  diag_board_note_wd(wd_peek());
  /* after an IWDG reset: the tasks that had checked in; the missing bit is the stuck one */
  if (wd_take_all()) {
    HAL_IWDG_Refresh(&hiwdg);
  }
}
/* USER CODE END 2 */

/* USER CODE BEGIN 4 */
void vApplicationStackOverflowHook(xTaskHandle xTask, signed char *pcTaskName)
{
  /* Check method 2 found an overflow: memory is already corrupt. Record the task and reset
   * (Error_Handler records nothing more: the first fault wins). */
  (void)xTask;
  diag_board_stack_overflow((const char *)pcTaskName);
  Error_Handler();
}
/* USER CODE END 4 */

/**
  * @brief  FreeRTOS initialization
  * @param  None
  * @retval None
  */
void MX_FREERTOS_Init(void) {
  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* USER CODE BEGIN RTOS_MUTEX */
  /* add mutexes, ... */
  /* USER CODE END RTOS_MUTEX */

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  /* add semaphores, ... */
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* USER CODE BEGIN RTOS_QUEUES */
  /* add queues, ... */
  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* creation of io */
  ioHandle = osThreadNew(StartIoTask, NULL, &io_attributes);

  /* creation of modem */
  modemHandle = osThreadNew(StartModemTask, NULL, &modem_attributes);

  /* USER CODE BEGIN RTOS_THREADS */
  /* add threads, ... */
  if (ioHandle == NULL || modemHandle == NULL) {
    Error_Handler(); /* static-only RTOS: a NULL handle means a missing static buffer */
  }
  io_task_init();
  usb_cdc_init((TaskHandle_t)ioHandle);
  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  /* add events, ... */
  /* USER CODE END RTOS_EVENTS */

}

/* USER CODE BEGIN Header_StartIoTask */
/**
  * @brief  Function implementing the io thread.
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartIoTask */
void StartIoTask(void *argument)
{
  /* init code for USB_Device */
  MX_USB_Device_Init();
  /* USER CODE BEGIN StartIoTask */
  diag_board_stage(DIAG_STAGE_USB);
  io_task_run(); /* KISS over USB CDC, LED timing, watchdog check-in */
  /* USER CODE END StartIoTask */
}

/* USER CODE BEGIN Header_StartModemTask */
/**
* @brief Function implementing the modem thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartModemTask */
void StartModemTask(void *argument)
{
  /* USER CODE BEGIN StartModemTask */
  if (diag_safe_mode()) { /* no audio peripherals in safe mode; excluded from the watchdog */
    for (;;) {
      vTaskSuspend(NULL);
    }
  }
  modem_task_run(); /* never returns */
  /* USER CODE END StartModemTask */
}

/* Private application code --------------------------------------------------*/
/* USER CODE BEGIN Application */

/* USER CODE END Application */

