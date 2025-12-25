/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2025 STMicroelectronics.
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
#include "spi.h"
#include "tim.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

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
uint16_t FlashChipID = 0;
uint8_t readTemp[256] = {0};

uint8_t uart_rx_byte;
volatile uint8_t rx_byte = 0;  // 串口接收字节

extern volatile uint8_t xmodemDownloadingFlag;
extern volatile uint8_t xmodemNewPackComingFlag;

extern volatile uint8_t xmodemDownloadMode;
XModem_Handle_t xmodemHandle;
uint8_t xmodemBuffer[256];

vidplayer_t vidInfo;

volatile uint8_t vidPlayFlag = 1;

volatile uint8_t brightnessLevel = 9; // 0-20% 1-40% 2-60% 3-80% 4-100%
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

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
  MX_SPI1_Init();
  MX_USART1_UART_Init();
  MX_ADC1_Init();
  MX_TIM14_Init();
  /* USER CODE BEGIN 2 */
  HAL_TIM_PWM_Start(&htim14, TIM_CHANNEL_1);

  W25QXX_InitConfig();
  ST7735_BackLight_OFF();
  ST7735_Init();
  ST7735_FillScreen(ST7735_BLACK);
  ST7735_BackLight_ON();
  HAL_GPIO_WritePin(GPIOB,GPIO_PIN_7,GPIO_PIN_SET);

  //ST7735_BackLight_ON();
  videoInit(&vidInfo);

  HAL_UART_Receive_IT(&huart1, &uart_rx_byte, 1);

    
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    //printf("xmodemDownloadMode=%d, xmodemDownloadingFlag=%d, xmodemNewPackComingFlag=%d\r\n",xmodemDownloadMode,xmodemDownloadingFlag,xmodemNewPackComingFlag);
    if(xmodemDownloadMode == 1){
      if(xmodemDownloadingFlag == 0){
        xmodemWaitTimeOut(&xmodemHandle);
        ST7735_FillScreen(ST7735_BLACK);
        ST7735_WriteString(0,0,"Download Mode...",Font_7x10,ST7735_WHITE,ST7735_BLACK);
      }else if(xmodemDownloadingFlag == 1 && xmodemNewPackComingFlag == 1){
        xmodemProcessData(&xmodemHandle, xmodemBuffer);   
        xmodemNewPackComingFlag = 0;
      }
    }else if(vidPlayFlag == 1){
       videoPlay(&vidInfo); 
    } 

    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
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

  __HAL_FLASH_SET_LATENCY(FLASH_LATENCY_1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSIDiv = RCC_HSI_DIV1;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
  RCC_ClkInitStruct.SYSCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_APB1_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_1) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart){
    static uint8_t cmdBuffer[10] = {0};
    static uint8_t cmdCharIndex = 0;
    if(huart->Instance == USART1){
        uint8_t rxByte = 0;
        if(xmodemDownloadMode == 1){
          xmodemDownloadingFlag = 1;
          xmodemNewPackComingFlag = 1;
        }else{
            rxByte = uart_rx_byte;
            if(rxByte == '\n' || rxByte == '\r'){
                cmdBuffer[cmdCharIndex] = '\0';
                cmdCharIndex = 0;
                if(strcmp(cmdBuffer, "download") == 0){
                    xmodemDownloadMode = 1;
                    vidPlayFlag = 0;
                    xmodemInit(&xmodemHandle, xmodemBuffer, vidInfo.vidWidth, vidInfo.vidHeight, vidInfo.targetFPS, vidInfo.totalFrames);
                }else{
                    printf("'%s' is invalid or unknown command\r\n",cmdBuffer);
                    memset(cmdBuffer, 0, sizeof(cmdBuffer));
                }
            }else{
                cmdBuffer[cmdCharIndex] = rxByte;
                cmdCharIndex++;
            }
            HAL_UART_Receive_IT(&huart1, &uart_rx_byte, 1);
        }
    }
}

void HAL_GPIO_EXTI_Falling_Callback(uint16_t GPIO_Pin){
  if(GPIO_Pin == GPIO_PIN_6){
    if(brightnessLevel >= 9){
      brightnessLevel = 0;
    }else{
      brightnessLevel += 1;
    }
  }
  ST7735_SetBrightness(brightnessLevel);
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
