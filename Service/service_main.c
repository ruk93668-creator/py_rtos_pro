#include "service_main.h"
#include "service_input.h"
#include "service_mpu_6050.h"
#include "service_display.h"
#include "key.h"

//在调度器启动前初始化服务
void ServiceMain_Init(void)
{
    //先初始化按键，再准备依赖按键和传感器状态的服务。
    KEY_Init();
    InputService_Init();
    DisplayService_Init();
    SensorService_Init();
    MotionService_Init();
}

//推进本轮动作识别和输入处理
void ServiceMain_Process(void)
{
    //先更新动作识别结果，本轮输入处理随即将动作映射为按键事件。
    MotionService_Process();
    InputService_Process();
}
