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

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define SOIL_ADC_TIMEOUT_MS       100U
#define DHT_DATA_PORT             GPIOB
#define DHT_DATA_PIN              GPIO_PIN_0
#define RGB_PORT                  GPIOC
#define RGB_RED_PIN               GPIO_PIN_0
#define RGB_GREEN_PIN             GPIO_PIN_1
#define RGB_BLUE_PIN              GPIO_PIN_2

/* Monitoring interval: edit these four values as required. */
uint32_t HOUR = 0U;
uint32_t MINUTE = 0U;
uint32_t SECOND = 5U;
uint32_t MILLISECOND = 0U;

/* Calibrate these two ADC values using your own soil sensor. */
#define SOIL_DRY_ADC              1800U  /* ADC reading in dry soil */
#define SOIL_WET_ADC              800U  /* ADC reading in wet soil */

/* Local status thresholds (adjust for your plant). */
#define SOIL_DRY_PERCENT          35U
#define SOIL_OVERWATERED_PERCENT  80U
#define TEMP_HOT_C                34U

#define REMOTE_TIMEOUT_MS  (10UL * 60UL * 1000UL)  // 10 minutes
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
ADC_HandleTypeDef hadc1;

UART_HandleTypeDef huart1;
UART_HandleTypeDef huart2;

/* USER CODE BEGIN PV */
static uint32_t cycles_per_us = 84U;
static uint8_t uart1_rx_byte;
static volatile uint8_t received_status_code = 0U;
static volatile uint8_t received_status_valid = 0U;
static volatile uint8_t received_status_pending = 0U;

static volatile uint32_t last_remote_status_tick = 0U;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_ADC1_Init(void);
static void MX_USART1_UART_Init(void);
static void MX_USART2_UART_Init(void);
/* USER CODE BEGIN PFP */
static void DWT_Delay_Init(void);
static void delay_us(uint32_t us);
static uint8_t DHT11_Read(uint8_t *humidity, uint8_t *temperature);
static uint8_t DHT11_WaitForLevel(GPIO_PinState level, uint32_t timeout_us);
static uint16_t Soil_ReadADC(void);
static uint8_t Soil_ToPercent(uint16_t adc);
static uint8_t DetermineLocalStatus(uint8_t temperature, uint8_t soil_percent);
static void RGB_SetStatus(uint8_t status);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
/* DWT cycle counter provides microsecond timing for the DHT11 protocol. */
static void DWT_Delay_Init(void)
{
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  cycles_per_us = HAL_RCC_GetHCLKFreq() / 1000000U;
  if (cycles_per_us == 0U) cycles_per_us = 1U;
}

static void delay_us(uint32_t us)
{
  uint32_t start = DWT->CYCCNT;
  uint32_t cycles = us * cycles_per_us;
  while ((uint32_t)(DWT->CYCCNT - start) < cycles) { }
}

static uint8_t DHT11_WaitForLevel(GPIO_PinState level, uint32_t timeout_us)
{
  uint32_t start = DWT->CYCCNT;
  uint32_t timeout_cycles = timeout_us * cycles_per_us;

  while (HAL_GPIO_ReadPin(DHT_DATA_PORT, DHT_DATA_PIN) != level)
  {
    if ((uint32_t)(DWT->CYCCNT - start) >= timeout_cycles)
      return 0U;
  }
  return 1U;
}

/* Reads the KY-015 (DHT11-compatible) sensor. Returns 1 on valid data. */
static uint8_t DHT11_Read(uint8_t *humidity, uint8_t *temperature)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  uint8_t data[5] = {0};

  /* Host start pulse: hold DATA low for at least 18 ms. */
  GPIO_InitStruct.Pin = DHT_DATA_PIN;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_OD;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(DHT_DATA_PORT, &GPIO_InitStruct);
  HAL_GPIO_WritePin(DHT_DATA_PORT, DHT_DATA_PIN, GPIO_PIN_SET);
  HAL_GPIO_WritePin(DHT_DATA_PORT, DHT_DATA_PIN, GPIO_PIN_RESET);
  HAL_Delay(18);
  HAL_GPIO_WritePin(DHT_DATA_PORT, DHT_DATA_PIN, GPIO_PIN_SET);
  delay_us(30);

  /* Release the bus so the sensor can respond. */
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(DHT_DATA_PORT, &GPIO_InitStruct);

  if (!DHT11_WaitForLevel(GPIO_PIN_RESET, 120U)) goto dht_error;
  if (!DHT11_WaitForLevel(GPIO_PIN_SET, 120U)) goto dht_error;
  if (!DHT11_WaitForLevel(GPIO_PIN_RESET, 120U)) goto dht_error;

  /* Each bit starts with a low pulse, followed by a high pulse.
     A longer high pulse represents logic 1. */
  for (uint8_t bit = 0; bit < 40U; bit++)
  {
    uint32_t high_start;
    uint32_t high_cycles;

    if (!DHT11_WaitForLevel(GPIO_PIN_SET, 100U)) goto dht_error;
    high_start = DWT->CYCCNT;
    if (!DHT11_WaitForLevel(GPIO_PIN_RESET, 100U)) goto dht_error;
    high_cycles = (uint32_t)(DWT->CYCCNT - high_start);

    data[bit / 8U] <<= 1;
    if (high_cycles > (40U * cycles_per_us))
      data[bit / 8U] |= 1U;
  }

  /* Return PB0 to its idle, released open-drain state. */
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_OD;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(DHT_DATA_PORT, &GPIO_InitStruct);
  HAL_GPIO_WritePin(DHT_DATA_PORT, DHT_DATA_PIN, GPIO_PIN_SET);

  if ((uint8_t)(data[0] + data[1] + data[2] + data[3]) != data[4])
    return 0U;

  *humidity = data[0];
  *temperature = data[2];
  return 1U;

dht_error:
  /* Restore the pin to its idle state even if communication times out. */
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_OD;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(DHT_DATA_PORT, &GPIO_InitStruct);
  HAL_GPIO_WritePin(DHT_DATA_PORT, DHT_DATA_PIN, GPIO_PIN_SET);
  return 0U;
}

static uint16_t Soil_ReadADC(void)
{
  uint16_t value = 0;
  if (HAL_ADC_Start(&hadc1) == HAL_OK)
  {
    if (HAL_ADC_PollForConversion(&hadc1, SOIL_ADC_TIMEOUT_MS) == HAL_OK)
      value = (uint16_t)HAL_ADC_GetValue(&hadc1);
    HAL_ADC_Stop(&hadc1);
  }
  return value;
}

/* Convert ADC to soil moisture percentage.
   This assumes ADC is higher when dry and lower when wet. */
static uint8_t Soil_ToPercent(uint16_t adc)
{
  int32_t percent;
  if (SOIL_DRY_ADC == SOIL_WET_ADC) return 0U;
  percent = ((int32_t)SOIL_DRY_ADC - (int32_t)adc) * 100L /
            ((int32_t)SOIL_DRY_ADC - (int32_t)SOIL_WET_ADC);
  if (percent < 0) percent = 0;
  if (percent > 100) percent = 100;
  return (uint8_t)percent;
}

/* Local recommendation code sent in the L field. */
static uint8_t DetermineLocalStatus(uint8_t temperature, uint8_t soil_percent)
{
  if (soil_percent >= SOIL_OVERWATERED_PERCENT) return 4U;

  uint8_t needs_water = (soil_percent <= SOIL_DRY_PERCENT);
  uint8_t needs_shade = (temperature >= TEMP_HOT_C);

  if (needs_water && needs_shade) return 3U;
  if (needs_water) return 1U;
  if (needs_shade) return 2U;
  return 0U;
}

/* Incoming status code controls the RGB LED (common-cathode assumption).
   0=green, 1=blue, 2=yellow, 3=red, 4=purple. */
static void RGB_SetStatus(uint8_t status)
{
  uint8_t red = 0U, green = 0U, blue = 0U;

  switch (status)
  {
    case 0U: green = 1U; break;
    case 1U: blue = 1U; break;
    case 2U: red = 1U; green = 1U; break;
    case 3U: red = 1U; break;
    case 4U: red = 1U; blue = 1U; break;
    default: break;
  }

  HAL_GPIO_WritePin(RGB_PORT, RGB_RED_PIN, red ? GPIO_PIN_SET : GPIO_PIN_RESET);
  HAL_GPIO_WritePin(RGB_PORT, RGB_GREEN_PIN, green ? GPIO_PIN_SET : GPIO_PIN_RESET);
  HAL_GPIO_WritePin(RGB_PORT, RGB_BLUE_PIN, blue ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{
  HAL_Init();
  SystemClock_Config();

  MX_GPIO_Init();
  MX_ADC1_Init();
  MX_USART1_UART_Init();
  MX_USART2_UART_Init();

  DWT_Delay_Init();
  HAL_GPIO_WritePin(DHT_DATA_PORT, DHT_DATA_PIN, GPIO_PIN_SET);

  last_remote_status_tick = HAL_GetTick();
  /* Keep the RGB LED OFF at startup. It changes only after a valid
     status code is received from USART1. */
  RGB_SetStatus(0xFFU);

  /* Receive one byte at a time; reception is re-armed in the callback. */
  HAL_UART_Receive_IT(&huart1, &uart1_rx_byte, 1U);

  uint32_t last_sample_tick = HAL_GetTick();
  char uart1_packet[48];
  char uart2_log[128];

  while (1)
  {
    uint32_t now = HAL_GetTick();
    uint64_t interval_ms_64 = ((uint64_t)HOUR * 3600000ULL) +
                              ((uint64_t)MINUTE * 60000ULL) +
                              ((uint64_t)SECOND * 1000ULL) +
                              (uint64_t)MILLISECOND;
    uint32_t interval_ms;

    /* HAL_GetTick is 32-bit; cap very long intervals to its range. */
    if (interval_ms_64 == 0ULL) interval_ms_64 = 1ULL;
    if (interval_ms_64 > 0xFFFFFFFFULL) interval_ms_64 = 0xFFFFFFFFULL;
    interval_ms = (uint32_t)interval_ms_64;

    /* Log asynchronous status updates on the PC monitoring UART. */
    if (received_status_pending)
    {
      uint8_t status_snapshot = received_status_code;
      received_status_pending = 0U;
      int log_length = snprintf(uart2_log, sizeof(uart2_log),
                                "[USART1 RX] Remote status=%u\r\n",
                                status_snapshot);
      if (log_length > 0 && (size_t)log_length < sizeof(uart2_log))
      {
        HAL_UART_Transmit(&huart2, (uint8_t *)uart2_log,
                          (uint16_t)log_length, 100U);
      }
    }

    if ((uint32_t)(now - last_sample_tick) >= interval_ms)
    {
      uint16_t soil_adc;
      uint8_t soil_percent;
      uint8_t humidity = 0U;
      uint8_t temperature = 0U;
      uint8_t local_status;
      uint8_t dht_ok;
      int packet_length;
      int log_length;
      char remote_led_text[8];

      last_sample_tick = now;
      soil_adc = Soil_ReadADC();
      soil_percent = Soil_ToPercent(soil_adc);
      dht_ok = DHT11_Read(&humidity, &temperature);

      /* Packet format is always T%dH%dS%dL%dE\r\n.
         If DHT11 fails, temperature/humidity are sent as zero. */
      if (!dht_ok)
      {
        temperature = 0U;
        humidity = 0U;
      }

      local_status = DetermineLocalStatus(temperature, soil_percent);

      /* Switch to local LED control if no external status
         has been received for 10 minutes. */
      if ((uint32_t)(HAL_GetTick() - last_remote_status_tick)
          >= REMOTE_TIMEOUT_MS)
      {
          RGB_SetStatus(local_status);
      }
      /* Machine-readable packet for the ESP32 over USART1. */
      packet_length = snprintf(uart1_packet, sizeof(uart1_packet),
                               "T%uH%uS%uL%uE\r\n",
                               temperature, humidity, soil_percent, local_status);

      if (packet_length > 0 && (size_t)packet_length < sizeof(uart1_packet))
      {
        HAL_UART_Transmit(&huart1, (uint8_t *)uart1_packet,
                          (uint16_t)packet_length, 100U);
      }

      /* Human-readable monitoring output for the PC over USART2. */
      if (received_status_valid)
        snprintf(remote_led_text, sizeof(remote_led_text), "%u", received_status_code);
      else
        snprintf(remote_led_text, sizeof(remote_led_text), "WAIT");

      if (dht_ok)
      {
        log_length = snprintf(uart2_log, sizeof(uart2_log),
                              "[SENSORS] T=%u C, H=%u%%, Soil=%u%% (ADC=%u), LocalStatus=%u, RemoteLED=%s\r\n",
                              temperature, humidity, soil_percent, soil_adc,
                              local_status, remote_led_text);
      }
      else
      {
        log_length = snprintf(uart2_log, sizeof(uart2_log),
                              "[SENSORS] DHT11=READ_ERROR, Soil=%u%% (ADC=%u), LocalStatus=%u, RemoteLED=%s\r\n",
                              soil_percent, soil_adc, local_status,
                              remote_led_text);
      }

      if (log_length > 0 && (size_t)log_length < sizeof(uart2_log))
      {
        HAL_UART_Transmit(&huart2, (uint8_t *)uart2_log,
                          (uint16_t)log_length, 100U);
      }
    }
  }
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
  RCC_OscInitStruct.PLL.PLLM = 16;
  RCC_OscInitStruct.PLL.PLLN = 336;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV4;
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
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief ADC1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_ADC1_Init(void)
{

  /* USER CODE BEGIN ADC1_Init 0 */

  /* USER CODE END ADC1_Init 0 */

  ADC_ChannelConfTypeDef sConfig = {0};

  /* USER CODE BEGIN ADC1_Init 1 */

  /* USER CODE END ADC1_Init 1 */

  /** Configure the global features of the ADC (Clock, Resolution, Data Alignment and number of conversion)
  */
  hadc1.Instance = ADC1;
  hadc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV4;
  hadc1.Init.Resolution = ADC_RESOLUTION_12B;
  hadc1.Init.ScanConvMode = DISABLE;
  hadc1.Init.ContinuousConvMode = DISABLE;
  hadc1.Init.DiscontinuousConvMode = DISABLE;
  hadc1.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
  hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
  hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
  hadc1.Init.NbrOfConversion = 1;
  hadc1.Init.DMAContinuousRequests = DISABLE;
  hadc1.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
  if (HAL_ADC_Init(&hadc1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure for the selected ADC regular channel its corresponding rank in the sequencer and its sample time.
  */
  sConfig.Channel = ADC_CHANNEL_0;
  sConfig.Rank = 1;
  sConfig.SamplingTime = ADC_SAMPLETIME_84CYCLES;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN ADC1_Init 2 */

  /* USER CODE END ADC1_Init 2 */

}

/**
  * @brief USART1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART1_UART_Init(void)
{

  /* USER CODE BEGIN USART1_Init 0 */

  /* USER CODE END USART1_Init 0 */

  /* USER CODE BEGIN USART1_Init 1 */

  /* USER CODE END USART1_Init 1 */
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 115200;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */

  /* USER CODE END USART1_Init 2 */

}

/**
  * @brief USART2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART2_UART_Init(void)
{
  huart2.Instance = USART2;
  huart2.Init.BaudRate = 115200;
  huart2.Init.WordLength = UART_WORDLENGTH_8B;
  huart2.Init.StopBits = UART_STOPBITS_1;
  huart2.Init.Parity = UART_PARITY_NONE;
  huart2.Init.Mode = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart2) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOC, GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_2, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOB, GPIO_PIN_0, GPIO_PIN_RESET);

  /*Configure GPIO pins : PC0 PC1 PC2 */
  GPIO_InitStruct.Pin = GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_2;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pin : LD2_Pin */
  GPIO_InitStruct.Pin = LD2_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(LD2_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : PB0 */
  GPIO_InitStruct.Pin = GPIO_PIN_0;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_OD;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */
/* USART1 receives status updates asynchronously. The sender may transmit
   at any time; only ASCII digits '0' through '4' are accepted. */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        if (uart1_rx_byte >= (uint8_t)'0' &&
            uart1_rx_byte <= (uint8_t)'4')
        {
            received_status_code =
                (uint8_t)(uart1_rx_byte - (uint8_t)'0');

            /* Reset the 10-minute timeout. */
            last_remote_status_tick = HAL_GetTick();

            /* External input takes control immediately. */
            RGB_SetStatus(received_status_code);

            received_status_valid = 1U;
            received_status_pending = 1U;
        }

        HAL_UART_Receive_IT(&huart1, &uart1_rx_byte, 1U);
    }
}
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART1)
  {
    __HAL_UART_CLEAR_OREFLAG(&huart1);
    HAL_UART_Receive_IT(&huart1, &uart1_rx_byte, 1U);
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
