/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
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
#include "main.h"
#include "can.h"
#include "dma.h"
#include "i2c.h"
#include "spi.h"
#include "tim.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "W25Q.h"
#include "uart_app.h"
#include "OLED.h"

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
volatile uint8_t g_key_flag = 0U;
static volatile uint8_t mpu6050_ok = 0U;
MPU6050_Data_t MPU6050_Data;
static volatile uint8_t DMA_I2C_RX_FLAG = 0U;
static volatile uint8_t ICM_42605_FLAG = 0U;
uint8_t ICM_42605_Data[12];
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
static void scan_i2c_all(void)
{
  for (uint8_t addr = 0x08; addr < 0x78; addr++)  // 7位地址有效范围
  {
    if (HAL_I2C_IsDeviceReady(&hi2c1, (uint16_t)(addr << 1), 2, 50) == HAL_OK)
    ;
  }
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_TIM3_Init();
  MX_TIM4_Init();
  MX_USART2_UART_Init();
  MX_I2C1_Init();
  MX_SPI1_Init();
  MX_CAN1_Init();
  /* USER CODE BEGIN 2 */
  UartApp_Init();
  scan_i2c_all();
  MPU6050_Init(&hi2c1);
  ICM_42605_Init(&hspi1);
  HAL_TIM_Base_Start_IT(&htim3);
  can_filter_init();
  if (HAL_CAN_Start(&hcan1) != HAL_OK) { Error_Handler(); }
  if (HAL_CAN_ActivateNotification(&hcan1,
        CAN_IT_RX_FIFO0_MSG_PENDING |
        CAN_IT_RX_FIFO0_FULL |
        CAN_IT_ERROR_WARNING |
        CAN_IT_ERROR_PASSIVE |
        CAN_IT_BUSOFF |
        CAN_IT_ERROR) != HAL_OK) { Error_Handler(); }

  OLED_Init();
  OLED_ShowString(1, 1, "Hello F407");
  OLED_ShowString(2, 1, "I2C PE0/PE1");
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  { 
    
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    UartApp_Poll();

    if (mpu6050_ok)
    {
      mpu6050_ok = 0U;
      MPU6050_Read(&hi2c1);
    }

    if(ICM_42605_FLAG)
    {
      ICM_42605_Unencode(ICM_42605_Data);
      ICM_42605_FLAG = 0U;
    }

    if (DMA_I2C_RX_FLAG)
    {
      DMA_I2C_RX_FLAG = 0U;
      MPU6050_GetData(&MPU6050_Data);
    }

  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 8;
  RCC_OscInitStruct.PLL.PLLN = 168;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 4;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{

  if (htim->Instance == TIM3)
  {
    mpu6050_ok = 1U;
  }
}

/**
 * @brief GPIO外部中断回调函数
 * @param GPIO_Pin: 触发中断的GPIO引脚
 * @note 该函数在GPIO外部中断触发时由硬件自动调用
 */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  static uint32_t last_ms = 0U;    // 静态变量，记录上次触发中断的时间
  uint32_t current_ms;            // 当前时间变量

    // ICM42605 数据就绪中断：发起一次 12 字节 DMA 读取
  if (GPIO_Pin == ICM_42605_EXIT_Pin)
  {
    if (ICM_42605_FLAG == 0U)
    {
      ICM_42605_ReadData(&hspi1, ICM_42605_Data);
    }
    return;
  }

    // 检查是否为按键引脚触发的中断，如果不是则直接返回
  if (GPIO_Pin != KEY_Pin)
  {
    return;
  }

  current_ms = HAL_GetTick();     // 获取当前系统时间（毫秒）
    // 检查两次中断触发的时间间隔是否小于200ms
    // 如果是，则认为是抖动，直接返回，不处理
  if ((last_ms != 0U) && (current_ms - last_ms < 200U))
  {
    return;
  }
    // 更新上次触发中断的时间
  last_ms = current_ms;
  
    // 翻转LED引脚的电平状态，实现LED的亮灭切换
  HAL_GPIO_TogglePin(LED_GPIO_Port, LED_Pin);

}

void HAL_I2C_MemRxCpltCallback(I2C_HandleTypeDef *hi2c)
{
  if (hi2c->Instance == I2C1)
  {
    DMA_I2C_RX_FLAG = 1U;
  }
}

void HAL_I2C_ErrorCallback(I2C_HandleTypeDef *hi2c)
{
  if (hi2c->Instance == I2C1)
  {
    DMA_I2C_RX_FLAG = 0U;
  }
}

void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef *hspi)
{
  if (hspi->Instance == SPI1)
  {
    ICM_42605_CS_HIGH();
    ICM_42605_FLAG = 1U;
  }
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi)
{
  if (hspi->Instance == SPI1)
  {
    ICM_42605_CS_HIGH();
    ICM_42605_FLAG = 0U;
  }
}

void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan)
{
  if (hcan->Instance == CAN1)
  {
    CAN_RxHeaderTypeDef rx;
    uint8_t data[8];
    if (HAL_CAN_GetRxMessage(hcan, CAN_RX_FIFO0, &rx, data) == HAL_OK)
    {
      /* 回调里只做短操作：拷贝到全局队列/置标志；不要在中断里阻塞发送 */
      // 处理 rxHeader.StdId / ExtId / DLC / rxData
      // 目前来说只需要处理rxData，其余是can总线协议相关的内容，有更多的主机才可能需要处理
    }
  }
}

void HAL_CAN_ErrorCallback(CAN_HandleTypeDef *hcan)
{
  if (hcan->Instance == CAN1)
  {
    /* 调试断点看 hcan->ErrorCode / HAL_CAN_GetError(hcan) / CAN1->ESR */
  }
}

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
