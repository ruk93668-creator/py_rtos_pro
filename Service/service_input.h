#ifndef SERVICE_INPUT_H
#define SERVICE_INPUT_H

#include <stdint.h>

typedef enum {
    INPUT_UP = 0, INPUT_DOWN, INPUT_LEFT, INPUT_RIGHT,
    INPUT_A, INPUT_B, INPUT_PAUSE, INPUT_BACK, INPUT_COUNT,
    INPUT_NONE = 0xFF
} InputCode_t;

//保留输入来源，游戏可区分单次旋钮刻度与持续倾斜方向。
typedef enum {
    INPUT_SOURCE_BUTTON = 0,
    INPUT_SOURCE_ROTARY,
    INPUT_SOURCE_MOTION
} InputSource_t;

typedef struct {
    InputCode_t code;
    uint8_t pressed;
    InputSource_t source;
} InputEvent_t;

//调度器启动前初始化，之后仅由 Service 任务采集输入。
void InputService_Init(void);
void InputService_Process(void);
//每个应用帧由 App 任务取得一致快照，再查询状态或消费事件。
void InputService_BeginFrame(void);
void InputService_ClearFrame(void);
uint8_t InputService_ConsumePress(InputCode_t code);
uint32_t InputService_GetDroppedCount(void);
uint8_t InputService_GetEvent(InputEvent_t *event);
uint8_t InputService_IsDown(InputCode_t code);
uint8_t InputService_IsRotaryDown(InputCode_t code);
uint8_t InputService_ConsumeBack(void);

#endif
