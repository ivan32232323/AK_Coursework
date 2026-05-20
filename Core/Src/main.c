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

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
/* Тип даних для вибору режиму роботи диммера */
typedef enum
{
    MODE_BUTTON = 0, // Режим автоматичної зміни яскравості за таймером
    MODE_ADC // Режим керування яскравістю від потенціометра через ADC
} DimmerMode;

/* Тип даних для опису поточного стану системи */
typedef enum
{
    STATE_IDLE = 0, // Стан очікування
    STATE_INCREASE, // Стан збільшення яскравості
    STATE_DECREASE, // Стан зменшення яскравості
    STATE_MAX_BRIGHTNESS, // Досягнуто максимальної яскравості
    STATE_MIN_BRIGHTNESS, // Досягнуто мінімальної яскравості
    STATE_ADC_CONTROL // Яскравість керується значенням ADC
} DimmerState;

/* Тип даних для подій, які обробляє програма */
typedef enum
{
    EVENT_NONE = 0, // Подія відсутня
    EVENT_BUTTON_PRESSED, // Натиснута кнопка PA0
    EVENT_TIMER_TICK // Спрацювало переривання таймера TIM2
} DimmerEvent;
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
/* Максимальне значення PWM, оскільки Counter Period для TIM4 дорівнює 99 */
#define PWM_MAX_VALUE        99
/* Крок зміни яскравості у відсотках */
#define BRIGHTNESS_STEP      10
/* Час антидребезгу кнопки в мілісекундах */
#define BUTTON_DEBOUNCE_MS   200
/* Максимальне значення 12-бітного ADC */
#define ADC_MAX_VALUE        4095
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
ADC_HandleTypeDef hadc1;

TIM_HandleTypeDef htim2;
TIM_HandleTypeDef htim4;

/* USER CODE BEGIN PV */
/* Поточна яскравість світлодіода у відсотках: 0–100 */
volatile uint8_t brightness = 0;
/* Значення коефіцієнта заповнення PWM, яке записується у CCR таймера */
volatile uint8_t pwmDuty = 0;

/* Сире значення, зчитане з ADC з потенціометра */
volatile uint16_t adcRawValue = 0;

/* Поточний режим роботи системи: кнопковий або ADC */
volatile DimmerMode currentMode = MODE_BUTTON;
/* Поточний стан автомата станів */
volatile DimmerState currentState = STATE_IDLE;
/* Поточна подія, яку має обробити головний цикл */
volatile DimmerEvent currentEvent = EVENT_NONE;

/* Час останнього натискання кнопки для реалізації антидребезгу */
volatile uint32_t lastButtonTick = 0;
/* Напрям зміни яскравості у кнопковому режимі:
   1 — збільшення, 0 — зменшення */
volatile uint8_t directionUp = 1;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_TIM2_Init(void);
static void MX_TIM4_Init(void);
static void MX_ADC1_Init(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
/* Зчитування значення з потенціометра через ADC1 */
uint16_t ADC_ReadPotentiometer(void)
{
    uint16_t value = 0; // Змінна для збереження результату ADC

    /* Запуск перетворення ADC */
    HAL_ADC_Start(&hadc1);

    /* Очікування завершення перетворення */
    if (HAL_ADC_PollForConversion(&hadc1, 10) == HAL_OK)
    {
    	/* Отримання цифрового значення з ADC */
        value = HAL_ADC_GetValue(&hadc1);
    }

    /* Зупинка ADC після завершення зчитування */
    HAL_ADC_Stop(&hadc1);

    /* Повернення отриманого значення */
    return value;
}

/* Встановлення яскравості світлодіода через PWM */
void PWM_SetBrightness(uint8_t value)
{
	/* Захист від виходу за межу 100% */
    if (value > 100)
    {
        value = 100;
    }

    /* Збереження поточного значення яскравості */
    brightness = value;

    /* Якщо яскравість максимальна, встановлюємо максимальне значення PWM */
    if (brightness >= 100)
    {
        pwmDuty = PWM_MAX_VALUE;
    }
    else
    {
    	/* Перерахунок яскравості з відсотків у значення CCR таймера */
        pwmDuty = (brightness * PWM_MAX_VALUE) / 100;
    }

    /* Запис нового значення коефіцієнта заповнення у канал PWM */
    __HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_1, pwmDuty);
}

/* Збільшення яскравості на заданий крок */
void Brightness_Increase(void)
{
	/* Якщо наступний крок перевищує або дорівнює 100%, встановлюємо максимум */
    if (brightness + BRIGHTNESS_STEP >= 100)
    {
        PWM_SetBrightness(100); // Встановлення 100% яскравості
        currentState = STATE_MAX_BRIGHTNESS; // Перехід у стан максимуму
        directionUp = 0; // Зміна напряму на зменшення
    }
    else
    {
        PWM_SetBrightness(brightness + BRIGHTNESS_STEP); // Збільшення яскравості
        currentState = STATE_INCREASE; // Стан збільшення
    }
}

/* Зменшення яскравості на заданий крок */
void Brightness_Decrease(void)
{
	/* Якщо наступний крок зменшення дає 0 або менше, встановлюємо мінімум */
    if (brightness <= BRIGHTNESS_STEP)
    {
        PWM_SetBrightness(0); // Встановлення 0% яскравості
        currentState = STATE_MIN_BRIGHTNESS; // Перехід у стан мінімуму
        directionUp = 1; // Зміна напряму на збільшення
    }
    else
    {
        PWM_SetBrightness(brightness - BRIGHTNESS_STEP); // Зменшення яскравості
        currentState = STATE_DECREASE; // Стан зменшення
    }
}

/* Оновлення яскравості за значенням потенціометра */
void ADC_UpdateBrightness(void)
{
	/* Зчитування сирого значення ADC */
    adcRawValue = ADC_ReadPotentiometer();

    /* Перерахунок значення ADC 0–4095 у яскравість 0–100% */
    uint8_t adcBrightness = (adcRawValue * 100) / ADC_MAX_VALUE;

    /* Встановлення яскравості відповідно до положення потенціометра */
    PWM_SetBrightness(adcBrightness);

    /* Фіксація стану керування через ADC */
    currentState = STATE_ADC_CONTROL;
}

/* Обробка натискання кнопки */
void Button_Process(void)
{
	/* Якщо був кнопковий режим, перемикаємося у режим ADC */
    if (currentMode == MODE_BUTTON)
    {
        currentMode = MODE_ADC;
        currentState = STATE_ADC_CONTROL;
    }
    else
    {
    	/* Якщо був режим ADC, повертаємося у кнопковий режим */
        currentMode = MODE_BUTTON;
        currentState = STATE_IDLE;
    }
}

/* Оновлення допоміжної LED-індикації станів */
void LEDs_Update(void)
{
	/* Спочатку вимикаємо всі допоміжні світлодіоди */
    HAL_GPIO_WritePin(GPIOD, GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15, GPIO_PIN_RESET);

    /* PD13 світиться, коли активний режим керування від ADC */
    if (currentMode == MODE_ADC)
    {
        HAL_GPIO_WritePin(GPIOD, GPIO_PIN_13, GPIO_PIN_SET);
    }
    /* PD14 світиться, коли досягнуто максимальної яскравості */
    else if (currentState == STATE_MAX_BRIGHTNESS)
    {
        HAL_GPIO_WritePin(GPIOD, GPIO_PIN_14, GPIO_PIN_SET);
    }
    /* PD15 світиться, коли досягнуто мінімальної яскравості */
    else if (currentState == STATE_MIN_BRIGHTNESS)
    {
        HAL_GPIO_WritePin(GPIOD, GPIO_PIN_15, GPIO_PIN_SET);
    }
}

/* Основна функція оновлення автомата станів */
void StateMachine_Update(void)
{
	/* Обробка події натискання кнопки */
    if (currentEvent == EVENT_BUTTON_PRESSED)
    {
        Button_Process(); // Перемикання режиму роботи
        currentEvent = EVENT_NONE; // Скидання події після обробки
    }

    /* Обробка періодичної події від таймера TIM2 */
    if (currentEvent == EVENT_TIMER_TICK)
    {
    	/* Якщо активний кнопковий режим, яскравість змінюється автоматично */
        if (currentMode == MODE_BUTTON)
        {
        	/* Якщо напрям вгору — збільшуємо яскравість */
            if (directionUp)
            {
                Brightness_Increase();
            }
            else
            {
            	/* Якщо напрям вниз — зменшуємо яскравість */
                Brightness_Decrease();
            }
        }
        else
        {
        	/* Якщо активний режим ADC, яскравість береться з потенціометра */
            ADC_UpdateBrightness();
        }

        /* Оновлення світлодіодної індикації поточного стану */
        LEDs_Update();

        /* Скидання події після обробки */
        currentEvent = EVENT_NONE;
    }
}

/* Callback-функція переривання від зовнішньої лінії EXTI */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
	/* Перевірка, що переривання прийшло саме від кнопки PA0 */
    if (GPIO_Pin == GPIO_PIN_0)
    {
    	/* Отримання поточного часу системи в мілісекундах */
        uint32_t now = HAL_GetTick();

        /* Перевірка антидребезгу кнопки */
        if (now - lastButtonTick >= BUTTON_DEBOUNCE_MS)
        {
            lastButtonTick = now; // Запам’ятовування часу натискання
            currentEvent = EVENT_BUTTON_PRESSED; // Формування події кнопки
        }
    }
}

/* Callback-функція періодичного переривання таймера */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
	/* Перевірка, що переривання прийшло саме від TIM2 */
    if (htim->Instance == TIM2)
    {
        currentEvent = EVENT_TIMER_TICK; // Формування події таймера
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
  MX_TIM2_Init();
  MX_TIM4_Init();
  MX_ADC1_Init();
  /* USER CODE BEGIN 2 */
  /* Запуск PWM-сигналу на TIM4 Channel 1 */
  HAL_TIM_PWM_Start(&htim4, TIM_CHANNEL_1);
  /* Запуск базового таймера TIM2 у режимі переривань */
  HAL_TIM_Base_Start_IT(&htim2);

  /* Початкове встановлення яскравості 0% */
  PWM_SetBrightness(0);
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
	/* У головному циклі постійно виконується обробка подій і станів */
	StateMachine_Update();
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
  RCC_OscInitStruct.PLL.PLLN = 84;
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
  hadc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV8;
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
  sConfig.Channel = ADC_CHANNEL_1;
  sConfig.Rank = 1;
  sConfig.SamplingTime = ADC_SAMPLETIME_15CYCLES;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN ADC1_Init 2 */

  /* USER CODE END ADC1_Init 2 */

}

/**
  * @brief TIM2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM2_Init(void)
{

  /* USER CODE BEGIN TIM2_Init 0 */

  /* USER CODE END TIM2_Init 0 */

  TIM_ClockConfigTypeDef sClockSourceConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  /* USER CODE BEGIN TIM2_Init 1 */

  /* USER CODE END TIM2_Init 1 */
  htim2.Instance = TIM2;
  htim2.Init.Prescaler = 8399;
  htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim2.Init.Period = 9999;
  htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim2) != HAL_OK)
  {
    Error_Handler();
  }
  sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim2, &sClockSourceConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim2, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM2_Init 2 */

  /* USER CODE END TIM2_Init 2 */

}

/**
  * @brief TIM4 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM4_Init(void)
{

  /* USER CODE BEGIN TIM4_Init 0 */

  /* USER CODE END TIM4_Init 0 */

  TIM_ClockConfigTypeDef sClockSourceConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};
  TIM_OC_InitTypeDef sConfigOC = {0};

  /* USER CODE BEGIN TIM4_Init 1 */

  /* USER CODE END TIM4_Init 1 */
  htim4.Instance = TIM4;
  htim4.Init.Prescaler = 83;
  htim4.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim4.Init.Period = 99;
  htim4.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim4.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim4) != HAL_OK)
  {
    Error_Handler();
  }
  sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim4, &sClockSourceConfig) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_TIM_PWM_Init(&htim4) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim4, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sConfigOC.OCMode = TIM_OCMODE_PWM1;
  sConfigOC.Pulse = 0;
  sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
  sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
  if (HAL_TIM_PWM_ConfigChannel(&htim4, &sConfigOC, TIM_CHANNEL_1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM4_Init 2 */

  /* USER CODE END TIM4_Init 2 */
  HAL_TIM_MspPostInit(&htim4);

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
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOD, GPIO_PIN_13|GPIO_PIN_14|GPIO_PIN_15, GPIO_PIN_RESET);

  /*Configure GPIO pin : PA0 */
  GPIO_InitStruct.Pin = GPIO_PIN_0;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pins : PD13 PD14 PD15 */
  GPIO_InitStruct.Pin = GPIO_PIN_13|GPIO_PIN_14|GPIO_PIN_15;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /* EXTI interrupt init*/
  HAL_NVIC_SetPriority(EXTI0_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(EXTI0_IRQn);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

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
