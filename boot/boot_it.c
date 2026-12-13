#include "py32f0xx_hal.h"

//提供 Bootloader 的系统节拍
void SysTick_Handler(void)
{
    //在 Bootloader 中向 HAL 提供毫秒计时基准。
    HAL_IncTick();
}
