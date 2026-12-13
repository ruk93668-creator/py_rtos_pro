#include "service_input.h"
#include "service_mpu_6050.h"
#include "service_config.h"
#include "key.h"
#include "py32f0xx_hal.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

#define INPUT_QUEUE_DEPTH 32U
static InputEvent_t s_queue[INPUT_QUEUE_DEPTH], s_frame[INPUT_QUEUE_DEPTH];
static uint8_t s_count, s_frame_count, s_frame_index;
static uint8_t s_live_state, s_frame_state, s_frame_presses;
static uint8_t s_raw, s_stable, s_long_sent, s_button_armed, s_rotary_state;
static uint32_t s_changed, s_pressed_at, s_rotary_until, s_dropped;

//将一个输入边沿加入实时队列。
static void Input_Push(InputCode_t code, uint8_t pressed, InputSource_t source)
{
    //调用方已持有输入临界区；队满时舍弃最早事件并累计丢失数。
    if (s_count == INPUT_QUEUE_DEPTH) {
        memmove(s_queue, s_queue + 1,
                (INPUT_QUEUE_DEPTH - 1U) * sizeof(s_queue[0]));
        --s_count;
        ++s_dropped;
    }
    s_queue[s_count].code = code;
    s_queue[s_count].pressed = pressed;
    s_queue[s_count].source = source;
    ++s_count;
}

//将瞬时动作转换为一对输入边沿。
static void Input_Pulse(InputCode_t code, InputSource_t source)
{
    //用相邻的按下和释放表示一次脉冲，不依赖下一轮轮询补发释放。
    Input_Push(code, 1U, source);
    Input_Push(code, 0U, source);
}

//初始化输入队列与消抖状态。
void InputService_Init(void)
{
    s_count = s_frame_count = s_frame_index = 0U;
    s_live_state = s_frame_state = s_frame_presses = 0U;
    //继承上电时的物理电平；若按键已按住，要等首次释放才接受点击。
    s_raw = s_stable = KEY_IsPressed() ? 1U : 0U;
    s_button_armed = (uint8_t)!s_stable;
    s_long_sent = s_rotary_state = 0U;
    s_changed = s_pressed_at = s_rotary_until = HAL_GetTick();
    s_dropped = 0U;
}

//将按键、编码器和手势转换为本轮输入。
void InputService_Process(void)
{
    uint32_t now = HAL_GetTick();
    uint8_t raw = KEY_IsPressed() ? 1U : 0U;
    uint8_t state = MotionService_GetState();
    int8_t turns = KEY_TakeRotation();
    uint8_t changed;
    unsigned i;
    MotionCode_t motion;

    taskENTER_CRITICAL();
    //原始电平持续稳定才更新按键状态，短按在释放时产生一次确认。
    if (raw != s_raw) { s_raw = raw; s_changed = now; }
    if (raw != s_stable && (uint32_t)(now - s_changed) >= SERVICE_BUTTON_DEBOUNCE_MS) {
        s_stable = raw;
        if (raw) { s_pressed_at = now; s_long_sent = 0U; }
        else {
            if (s_button_armed && !s_long_sent)
                Input_Pulse(INPUT_A, INPUT_SOURCE_BUTTON);
            s_button_armed = 1U;
        }
    }
    //长按只产生一次返回，并阻止随后释放时再产生短按确认。
    if (s_stable && s_button_armed && !s_long_sent &&
        (uint32_t)(now - s_pressed_at) >= SERVICE_BUTTON_BACK_MS) {
        Input_Pulse(INPUT_BACK, INPUT_SOURCE_BUTTON);
        s_long_sent = 1U;
    }
    //每个旋钮刻度产生一个方向脉冲，同时短暂保持该方向供连续控制读取。
    if (turns != 0) {
        s_rotary_state = (uint8_t)(1U << (turns > 0 ? INPUT_DOWN : INPUT_UP));
        s_rotary_until = now + SERVICE_ROTARY_HOLD_MS;
        while (turns > 0) {
            Input_Pulse(INPUT_DOWN, INPUT_SOURCE_ROTARY);
            --turns;
        }
        while (turns < 0) {
            Input_Pulse(INPUT_UP, INPUT_SOURCE_ROTARY);
            ++turns;
        }
    } else if ((int32_t)(now - s_rotary_until) >= 0) s_rotary_state = 0U;

    state |= s_rotary_state;
    //合并倾斜与旋钮的持续方向，按变化位发布边沿，避免旋钮脉冲重复入队。
    changed = state ^ s_live_state;
    for (i = 0U; i < 4U; ++i) {
        if ((changed & (1U << i)) && !(s_rotary_state & (1U << i)))
            Input_Push((InputCode_t)i, (uint8_t)((state >> i) & 1U),
                 INPUT_SOURCE_MOTION);
    }
    s_live_state = state;
    //跳跃和摇动属于一次性动作，分别映射为确认与暂停。
    while (MotionService_ConsumeEvent(&motion)) {
        if (motion == MOTION_JUMP) Input_Pulse(INPUT_A, INPUT_SOURCE_MOTION);
        if (motion == MOTION_SHAKE) Input_Pulse(INPUT_PAUSE, INPUT_SOURCE_MOTION);
    }
    taskEXIT_CRITICAL();
}

//为应用取得一份可独立消费的输入帧。
void InputService_BeginFrame(void)
{
    unsigned i;
    taskENTER_CRITICAL();
    //在同一临界区内移交本帧队列与方向状态，然后让生产者继续收集输入。
    memcpy(s_frame, s_queue, s_count * sizeof(s_queue[0]));
    s_frame_count = s_count;
    s_count = 0U;
    s_frame_index = 0U;
    s_frame_state = s_live_state;
    taskEXIT_CRITICAL();
    s_frame_presses = 0U;
    //按下事件汇总到本帧位图，消费者可以按键码单独取走。
    for (i = 0U; i < s_frame_count; ++i)
        if (s_frame[i].pressed) s_frame_presses |= (uint8_t)(1U << s_frame[i].code);
}

//清空当前帧的待处理输入。
void InputService_ClearFrame(void)
{
    //丢弃当前帧尚未消费的边沿，保留实时输入队列。
    s_frame_count = s_frame_index = s_frame_presses = 0U;
}

//读取本帧的下一个输入事件。
uint8_t InputService_GetEvent(InputEvent_t *event)
{
    //按采集顺序逐个交付本帧事件，读完后返回空。
    if (!event || s_frame_index == s_frame_count) return 0U;
    *event = s_frame[s_frame_index++];
    return 1U;
}

//查询本帧是否保持指定方向。
uint8_t InputService_IsDown(InputCode_t code)
{
    //只查询帧开始时拍下的方向位，并在移位前检查键码范围。
    return (uint8_t)((unsigned)code < INPUT_COUNT &&
                    (s_frame_state & (1U << code)) != 0U);
}

//查询由旋钮产生的持续方向。
uint8_t InputService_IsRotaryDown(InputCode_t code)
{
    uint8_t value;
    if ((unsigned)code >= INPUT_COUNT) return 0U;
    taskENTER_CRITICAL();
    //在临界区读取旋钮的实时保持位，供调用者区别旋钮和倾斜输入。
    value = (uint8_t)((s_rotary_state & (1U << code)) != 0U);
    taskEXIT_CRITICAL();
    return value;
}

//消费指定键码的按下标志。
uint8_t InputService_ConsumePress(InputCode_t code)
{
    uint8_t found;
    if ((unsigned)code >= INPUT_COUNT) return 0U;
    //同一键码的按下标志每帧至多消费一次。
    found = (uint8_t)((s_frame_presses & (1U << code)) != 0U);
    s_frame_presses &= (uint8_t)~(1U << code);
    return found;
}

//消费本帧的返回动作。
uint8_t InputService_ConsumeBack(void)
{
    //两个键都代表返回，均须消费，避免其中之一残留到本帧的后续逻辑。
    uint8_t back = InputService_ConsumePress(INPUT_BACK);
    return back | InputService_ConsumePress(INPUT_B);
}

//读取队满丢弃的输入事件总数。
uint32_t InputService_GetDroppedCount(void)
{
    uint32_t dropped;
    taskENTER_CRITICAL();
    //在更新队列使用的同一临界区读取累计丢失数。
    dropped = s_dropped;
    taskEXIT_CRITICAL();
    return dropped;
}
