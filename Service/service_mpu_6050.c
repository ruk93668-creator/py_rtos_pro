#include "service_mpu_6050.h"
#include "service_config.h"
#include "mpu_6050.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

static SensorData_t s_data;
static uint8_t s_sensor_ready;
static uint32_t s_next_sample, s_retry_at;

//初始化采样状态和传感器。
void SensorService_Init(void)
{
    //调度器启动前初始化 MPU，可能阻塞的 I2C 操作留在临界区外。
    memset(&s_data, 0, sizeof(s_data));
    s_sensor_ready = (uint8_t)(MPU_INIT() == 0U);
    s_next_sample = HAL_GetTick();
    s_retry_at = s_next_sample + SERVICE_SENSOR_RETRY_MS;
}

//对连续的加速度样本做低通滤波。
static int16_t Sensor_FilterAccel(int16_t old_value, int16_t new_value)
{
    //每次只跟随新旧加速度差的四分之一，抑制倾斜方向的抖动。
    return (int16_t)((int32_t)old_value +
                    ((int32_t)new_value - old_value) / 4);
}

//按周期采样六轴，读取失败时进入重试。
void SensorService_Process(void)
{
    uint32_t now = HAL_GetTick();
    short ax = 0, ay = 0, az = 0, gx = 0, gy = 0, gz = 0;
    SensorData_t next;

    //初始化失败后按重试间隔探测传感器，恢复后本轮即可重新采样。
    if (!s_sensor_ready) {
        //未到重试期限就返回，避免离线时循环访问 I2C。
        if ((int32_t)(now - s_retry_at) < 0) return;
        s_sensor_ready = (uint8_t)(MPU_INIT() == 0U);
        now = HAL_GetTick();
        s_retry_at = now + SERVICE_SENSOR_RETRY_MS;
        s_next_sample = now;
        if (!s_sensor_ready) return;
    }
    //按采样周期读硬件，同一服务轮询可以比采样更频繁。
    if ((int32_t)(now - s_next_sample) < 0) return;

    //两组轴数据都成功才发布本次采样；失败后标记快照无效并延迟重试。
    if (MPU_Get_Accelerometer(&ax, &ay, &az) != 0U ||
        MPU_Get_Gyroscope(&gx, &gy, &gz) != 0U) {
        taskENTER_CRITICAL();
        s_data.valid = 0U;
        taskEXIT_CRITICAL();
        s_sensor_ready = 0U;
        s_retry_at = HAL_GetTick() + SERVICE_SENSOR_RETRY_MS;
        return;
    }
    now = HAL_GetTick();
    s_next_sample = now + SERVICE_SENSOR_PERIOD_MS;
    //仅采样任务写入，先在局部副本组装六轴数据，最后一次性发布。
    next.accel_x = ax; next.accel_y = ay; next.accel_z = az;
    next.gyro_x = gx; next.gyro_y = gy; next.gyro_z = gz;
    //仅用新鲜的上一帧平滑加速度，陀螺仪保留单次尖峰供跳跃与摇动检测。
    if (s_data.valid && (uint32_t)(now - s_data.timestamp_ms) <= SERVICE_SENSOR_STALE_MS) {
        next.accel_x = Sensor_FilterAccel(s_data.accel_x, ax);
        next.accel_y = Sensor_FilterAccel(s_data.accel_y, ay);
        next.accel_z = Sensor_FilterAccel(s_data.accel_z, az);
    }
    //读者在相同的短临界区内复制数据，能取得同一时间戳对应的完整六轴样本。
    next.timestamp_ms = now;
    next.valid = 1U;
    taskENTER_CRITICAL();
    s_data = next;
    taskEXIT_CRITICAL();
}

//返回最近一次有效的传感器快照。
uint8_t SensorService_Get(SensorData_t *data)
{
    //先复制同一采样时刻的快照，再在临界区外判断其是否过期。
    if (!data) return 0U;
    taskENTER_CRITICAL();
    *data = s_data;
    taskEXIT_CRITICAL();
    if (!data->valid || (uint32_t)(HAL_GetTick() - data->timestamp_ms) > SERVICE_SENSOR_STALE_MS) {
        data->valid = 0U;
        return 0U;
    }
    return 1U;
}

static uint8_t s_state, s_candidate, s_have_sample, s_calibrated;
static uint8_t s_jump_armed, s_shake_armed;
static int16_t s_base_x, s_base_y;
static uint32_t s_changed, s_timestamp, s_jump_at, s_shake_at;
static uint16_t s_events;

//计算单轴运动幅值。
static int32_t Motion_Magnitude(int32_t value)
{
    //轴数据先扩展为 32 位，再计算两种运动方向共用的幅值。
    return value < 0 ? -value : value;
}

//将单轴倾斜量转换为带回差的方向状态。
static uint8_t Motion_AxisState(int32_t value, uint8_t positive, uint8_t negative)
{
    //进入阈值高于保持阈值，倾斜幅度小幅波动时可维持原方向。
    if (value > SERVICE_TILT_ENTER_RAW) return positive;
    if (value < -SERVICE_TILT_ENTER_RAW) return negative;
    if (value > SERVICE_TILT_LEAVE_RAW) return s_state & positive;
    if (value < -SERVICE_TILT_LEAVE_RAW) return s_state & negative;
    return 0U;
}

//清空姿态基准和手势状态。
void MotionService_Init(void)
{
    s_state = s_candidate = s_have_sample = s_calibrated = 0U;
    //首次有效样本将建立水平基准，同时允许检测新的跳跃和摇动。
    s_base_x = s_base_y = 0;
    s_jump_armed = s_shake_armed = 1U;
    s_changed = s_timestamp = 0U;
    s_jump_at = s_shake_at = HAL_GetTick();
    s_events = 0U;
}

//将新样本转换为持续方向与一次性手势。
void MotionService_Process(void)
{
    SensorData_t data;
    uint32_t now = HAL_GetTick();
    uint8_t candidate, entered;
    int32_t accel_x, accel_y;
    //样本失效时撤销方向与待消费手势，恢复后重新校准基准。
    if (!SensorService_Get(&data)) {
        s_state = s_candidate = s_have_sample = s_calibrated = 0U;
        s_events = 0U;
        s_jump_armed = s_shake_armed = 1U;
        s_jump_at = s_shake_at = now;
        return;
    }
    //每个采样时间戳只处理一次，避免一个峰值触发多次。
    if (s_have_sample && data.timestamp_ms == s_timestamp) return;
    s_have_sample = 1U;
    s_timestamp = data.timestamp_ms;
    if (!s_calibrated) {
        //以恢复后的第一帧为中立位置，本帧仅校准。
        s_base_x = data.accel_x;
        s_base_y = data.accel_y;
        s_calibrated = 1U;
        s_changed = now;
        return;
    }
    //减去安装基准，再按本板方向配置转换两个轴。
    accel_x = (int32_t)data.accel_x - s_base_x;
    accel_y = (int32_t)data.accel_y - s_base_y;
#if SERVICE_MOTION_INVERT_X
    accel_x = -accel_x;
#endif
#if SERVICE_MOTION_INVERT_Y
    accel_y = -accel_y;
#endif
    //两个轴独立判向；候选方向持续稳定后，才为新进入的方向产生事件。
    candidate = Motion_AxisState(accel_x, MOTION_STATE_RIGHT, MOTION_STATE_LEFT) |
                Motion_AxisState(accel_y, MOTION_STATE_DOWN, MOTION_STATE_UP);
    if (candidate != s_candidate) { s_candidate = candidate; s_changed = now; }
    if ((uint32_t)(now - s_changed) >= SERVICE_TILT_STABLE_MS && s_state != candidate) {
        //只发布此前未按住的方向，下蹲与向下共用同一次进入。
        entered = candidate & (uint8_t)~s_state;
        s_state = candidate;
        if (entered & MOTION_STATE_UP) s_events |= 1U << MOTION_UP;
        if (entered & MOTION_STATE_DOWN) s_events |= (1U << MOTION_DOWN) | (1U << MOTION_CROUCH);
        if (entered & MOTION_STATE_LEFT) s_events |= 1U << MOTION_LEFT;
        if (entered & MOTION_STATE_RIGHT) s_events |= 1U << MOTION_RIGHT;
    }
    //跳跃同时看角速度和竖向加速度，恢复静止且冷却结束后才能再次触发。
    if (s_jump_armed && Motion_Magnitude(data.gyro_x) > SERVICE_JUMP_GYRO_RAW &&
        Motion_Magnitude(data.accel_z) < 12500 && (int32_t)(now - s_jump_at) >= 0) {
        s_events |= 1U << MOTION_JUMP;
        s_jump_armed = 0U;
        s_jump_at = now + SERVICE_JUMP_COOLDOWN_MS;
    } else if (Motion_Magnitude(data.gyro_x) < SERVICE_GYRO_REARM_RAW && Motion_Magnitude(data.accel_z) > 13500)
        s_jump_armed = 1U;
    //摇动使用独立的 Z 轴阈值和冷却时间，不占用跳跃状态。
    if (s_shake_armed && Motion_Magnitude(data.gyro_z) > SERVICE_SHAKE_GYRO_RAW &&
        (int32_t)(now - s_shake_at) >= 0) {
        s_events |= 1U << MOTION_SHAKE;
        s_shake_armed = 0U;
        s_shake_at = now + SERVICE_SHAKE_COOLDOWN_MS;
    } else if (Motion_Magnitude(data.gyro_z) < SERVICE_GYRO_REARM_RAW) s_shake_armed = 1U;
}

//从待处理手势中取出一个事件。
uint8_t MotionService_ConsumeEvent(MotionCode_t *event)
{
    unsigned i;
    if (!event) return 0U;
    //从编号最小的待处理手势开始，每次只取出并清除一个事件位。
    for (i = 1U; i <= MOTION_SHAKE; ++i) {
        if (s_events & (1U << i)) {
            s_events &= (uint16_t)~(1U << i);
            *event = (MotionCode_t)i;
            return 1U;
        }
    }
    return 0U;
}

//读取当前稳定的倾斜方向。
uint8_t MotionService_GetState(void)
{
    //返回已经过稳定时间判定的持续方向位，边沿事件单独消费。
    return s_state;
}
