#include "bsp_gpio.h"
#include "bsp_iic.h"
#include "bsp_init.h"
#include "bsp_usart.h"

/*-------------------------------------------------------
 * 返回值:
 * 0 成功
 * 1 失败
 *------------------------------------------------------*/
uint8_t bsp_init(void)
{
	 //先配置 GPIO 和两路 I2C，任一失败即停止后续初始化。
	 if ( BSP_GPIO_INIT() != HAL_OK)
		 return 1;	
	 if ( BSP_I2C1_INIT() != HAL_OK)
		 return 1;
	 if ( BSP_I2C2_INIT() != HAL_OK)
		 return 1;
	 //总线准备好后建立 BLE 和 Type-C 两条通信路径。
	 if (BSP_UART0_INIT() != HAL_OK)
        return 1;
	 if (BSP_UART1_INIT() != HAL_OK)
        return 1;
	 return 0;
}
