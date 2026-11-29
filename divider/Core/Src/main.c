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
#include "adc.h"
#include "dma.h"
#include "tim.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "string.h"
#include "stdio.h"
#include "stdlib.h"
#include "adc_debug.h"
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

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
//发送文本
void HMI_send_string(char* name,char* showdata)
{
printf("%s=\"%s\"\xff\xff\xff",name,showdata);
}
void HMI_send_gb2312_string(char* name, uint8_t* gb2312_data, uint16_t data_len)
{
    uint8_t cmd_buffer[128];
    uint16_t cmd_len = 0;
    
    // ???????????"t0.txt"??
    while (*name != '\0' && cmd_len < sizeof(cmd_buffer) - 10 - data_len) {
        cmd_buffer[cmd_len++] = *name++;
    }
    
    // ??????????= " ????????????????????
    cmd_buffer[cmd_len++] = '=';
    cmd_buffer[cmd_len++] = '"';
    
    // ???GB2312?????????????
    for (uint16_t i=0; i<data_len && cmd_len < sizeof(cmd_buffer)-5; i++) {
        cmd_buffer[cmd_len++] = gb2312_data[i];
    }
    
    // ???????????3??0xFF????????????
    cmd_buffer[cmd_len++] = '"';
    cmd_buffer[cmd_len++] = 0xFF;
    cmd_buffer[cmd_len++] = 0xFF;
    cmd_buffer[cmd_len++] = 0xFF;
    
    HAL_UART_Transmit(&huart1, cmd_buffer, cmd_len, HAL_MAX_DELAY);
}
//发送数字
void HMI_send_number(char* name, int num)
{
    // 正确：加英文双引号 + 3个\xFF结束符
    printf("%s=\"%d\"\xFF\xFF\xFF", name, num);
}
////发送浮点数*100
//void HMI_send_float(char* name,float num)
//{
//printf("%s=\"%d\"\xFF\xFF\xFF", name, (int)(num*100));
//}没用
// 发送浮点数到HMI，保留2位小数（支持显示小数点）
void HMI_send_float2(char* name, float num)
{
    uint8_t cmd_buffer[64]; // 缓冲区，足够存储"控件名=xx.xx\xff\xff\xff"
    uint16_t cmd_len = 0;

    // 1. 拼接控件名（比如"t2"）
    while (*name != '\0' && cmd_len < sizeof(cmd_buffer) - 15) { // 留足后续字符空间
        cmd_buffer[cmd_len++] = *name++;
    }

    // 2. 拼接"="和浮点数（保留2位小数，自动添加小数点）
 // 加英文双引号（适配要求严格的HMI）
cmd_len += sprintf((char*)&cmd_buffer[cmd_len], "=\"%.2f\"", num); 
    // 注：sprintf会自动把num转为"xx.xx"格式的字符串，比如2.34→"2.34"

    // 3. 拼接HMI指令结束符（3个0xFF）
    cmd_buffer[cmd_len++] = 0xFF;
    cmd_buffer[cmd_len++] = 0xFF;
    cmd_buffer[cmd_len++] = 0xFF;

    // 4. 发送指令
    HAL_UART_Transmit(&huart1, cmd_buffer, cmd_len, HAL_MAX_DELAY);
}

void HMI_switch_to_MODE2(void)
{
    // 完整十六进制指令字节流（直接固化，无需拼接，效率最高）
    uint8_t mode2_cmd[] = {
        0x70, 0x61, 0x67, 0x65, 0x20,  // "page\""（指令前缀+左双引号）
        0x4D, 0x4F, 0x44, 0x45, 0x32,  // "MODE2"的GB2312编码（与ASCII一致）
                          // 右双引号
        0xFF, 0xFF, 0xFF               // HMI指令结束符
    };
    
    // 串口发送（使用huart1，与你的其他HMI函数一致）
    HAL_UART_Transmit(&huart1, mode2_cmd, sizeof(mode2_cmd), HAL_MAX_DELAY);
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
  MX_ADC1_Init();
  MX_TIM3_Init();
  MX_USART1_UART_Init();
  MX_USART2_UART_Init();
  /* USER CODE BEGIN 2 */
  ADC_Debug_Init();
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    ADC_Debug_Task();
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
  RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL9;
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
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }

  PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_ADC;
  PeriphClkInit.AdcClockSelection = RCC_ADCPCLK2_DIV6;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

int fputc(int ch, FILE *f) {
    (void)f;
    if (ch == '\n') {
        uint8_t cr = '\r';
        HAL_UART_Transmit(&huart1, &cr, 1, 500); 
    }
    HAL_UART_Transmit(&huart1, (uint8_t*)&ch, 1, 500);
    return ch; 
}
void usart1_send_str(char* str) {
    HAL_UART_Transmit(&huart1, (uint8_t*)str, strlen(str), 500);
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
