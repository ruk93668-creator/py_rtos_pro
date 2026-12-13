#include "ble.h"
#include "bsp_gpio.h"

//初始化蓝牙模块工作状态
void BLE_Init(void)
{
    //上电初始化时让模块离开休眠。
    BLE_Wakeup();
}

//唤醒蓝牙模块
void BLE_Wakeup(void)
{
    //休眠控制脚拉低，选择模块唤醒状态。
    BSP_GPIO_WRITE(gpio_ble_sleep, 0);
}

//请求蓝牙模块休眠
void BLE_Sleep(void)
{
    //休眠控制脚拉高，请求模块进入低功耗状态。
    BSP_GPIO_WRITE(gpio_ble_sleep, 1);
}
