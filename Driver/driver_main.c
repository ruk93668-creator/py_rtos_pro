#include "driver_main.h"
#include "bsp_iic.h"
#include "mpu_6050.h"
#include "oled.h"

void Driver_MainInit(void)
{
    //旧聚合入口按传感器、显示屏的顺序初始化，当前 Keil 目标未登记此文件。
    MPU6050_Init();
    OLED_Init();
}

void Driver_MainProcess(void)
{
    //这个旧轮询入口先推进上次遗留的总线事务。
    BSP_IIC_Process();

    //让各设备状态机处理已完成的事务，并准备下一次操作。
    MPU6050_Process();
    OLED_Process();

    //再次推进总线，让本轮新排入的操作有机会开始。
    BSP_IIC_Process();
}
