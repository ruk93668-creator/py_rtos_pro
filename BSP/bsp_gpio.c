#include "bsp_gpio.h"

//注册表
static const BspGpioConfig_t gpiosconfig[gpio_num] = {
    [gpioa] = {
			.port = GPIOA,
      .pin = GPIO_PIN_3,
    },
    [gpios] = {
			.port = GPIOA,
      .pin = GPIO_PIN_4,
    },
		[gpiob] = {
			.port = GPIOA,
      .pin = GPIO_PIN_5,
    },
		[gpio_ble_sleep] =
		{
    .port = GPIOB,
    .pin  = GPIO_PIN_0
		},
};


//初始化旋钮、按键、BLE 休眠脚和中断
HAL_StatusTypeDef BSP_GPIO_INIT(void){
	
  __HAL_RCC_GPIOA_CLK_ENABLE();     	
	/*****************************gpioa**********************************/ 
  GPIO_InitTypeDef  GPIOA_InitStruct = {0};
	
  //旋钮 A、B 相均使用双边沿中断，按压键由任务读取输入电平。
  GPIOA_InitStruct.Pin = gpiosconfig[gpioa].pin;
  GPIOA_InitStruct.Mode = GPIO_MODE_IT_RISING_FALLING;            
  GPIOA_InitStruct.Pull = GPIO_PULLUP;                    /* Enable pull-up */
  GPIOA_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;          /* GPIO speed */
  /* GPIO initialization */
  HAL_GPIO_Init(gpiosconfig[gpioa].port, &GPIOA_InitStruct); 	
	
	/***************************gpios******************************************************************
	GPIO_MODE_IT_FALLING
	GPIO_PULLUP
	*/ 
  GPIO_InitTypeDef  GPIOS_InitStruct = {0};

  GPIOS_InitStruct.Pin = gpiosconfig[gpios].pin;
  GPIOS_InitStruct.Mode = GPIO_MODE_INPUT;            
  GPIOS_InitStruct.Pull = GPIO_PULLUP;                    /* Enable pull-up */
  GPIOS_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;          /* GPIO speed */
  /* GPIO initialization */
  HAL_GPIO_Init(gpiosconfig[gpios].port, &GPIOS_InitStruct); 
	
	/*****************************gpios**********************************/ 
  GPIO_InitTypeDef  GPIOB_InitStruct = {0};

  GPIOB_InitStruct.Pin = gpiosconfig[gpiob].pin;
  GPIOB_InitStruct.Mode = GPIO_MODE_IT_RISING_FALLING;            
  GPIOB_InitStruct.Pull = GPIO_PULLUP;                    /* Enable pull-up */
  GPIOB_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;          /* GPIO speed */
  /* GPIO initialization */
  HAL_GPIO_Init(gpiosconfig[gpiob].port, &GPIOB_InitStruct); 	
	
	/*****************************gpio_ble_sleep**********************************/ 	
	__HAL_RCC_GPIOB_CLK_ENABLE();
	GPIO_InitTypeDef  GPIO_ble_InitStruct = {0};
	//BLE 休眠脚使用推挽输出，初始拉低。
	GPIO_ble_InitStruct.Pin   = GPIO_PIN_0;
	GPIO_ble_InitStruct.Mode  = GPIO_MODE_OUTPUT_PP;
	GPIO_ble_InitStruct.Pull  = GPIO_NOPULL;
	GPIO_ble_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;

	HAL_GPIO_Init(GPIOB, &GPIO_ble_InitStruct);
	
	HAL_GPIO_WritePin(GPIOB, GPIO_PIN_0, GPIO_PIN_RESET);
	/**************** NVIC ****************/

	/* PA3 → EXTI3 → EXTI2_3_IRQn */
	HAL_NVIC_SetPriority(EXTI2_3_IRQn, 2, 0);
	HAL_NVIC_EnableIRQ(EXTI2_3_IRQn);

	/* PA4、PA5 → EXTI4/5 → 共用 EXTI4_15_IRQn */
	HAL_NVIC_SetPriority(EXTI4_15_IRQn, 2, 0);
	HAL_NVIC_EnableIRQ(EXTI4_15_IRQn);
	
	return HAL_OK;
}

//读取逻辑 GPIO 对应的板级引脚
bool BSP_GPIO_READ(GpioId_t gpio){
	//按逻辑编号查表，返回该引脚的实际输入电平。
	return HAL_GPIO_ReadPin(gpiosconfig[gpio].port, gpiosconfig[gpio].pin);
}

//设置逻辑 GPIO 对应的输出电平
void BSP_GPIO_WRITE(GpioId_t gpio, bool state){
	//从映射表取得端口和引脚，电平含义由设备驱动解释。
	HAL_GPIO_WritePin(gpiosconfig[gpio].port, gpiosconfig[gpio].pin, (GPIO_PinState)state);
}
