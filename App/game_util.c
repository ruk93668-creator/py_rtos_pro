#include "game_util.h"
#include "service_display.h"

static uint16_t s_random = 0x4D3AU;

//查询本帧游戏输入
uint8_t GameUtil_WasPressed(InputCode_t code)
{
    //消费本帧的按下沿，防止一次按键在多个模拟步中重复触发。
    return InputService_ConsumePress(code);
}

//生成指定范围内的游戏随机数
uint16_t GameUtil_Random(uint16_t limit)
{
    //空区间直接返回，避免取模时除以零。
    if (limit == 0U)
    {
        return 0U;
    }
    //推进固定初值的伪随机序列，再映射到调用方的半开区间。
    s_random = (uint16_t)((s_random << 1) ^ ((s_random & 0x8000U) != 0U ? 0x1021U : 0U));
    return (uint16_t)(s_random % limit);
}

//限制单帧可推进的时间
uint16_t GameUtil_ClampDt(uint32_t dt_ms)
{
    //限制单次游戏更新的时间跨度，控制掉帧后的追赶步数。
    if (dt_ms > 50U)
    {
        return 50U;
    }
    return (uint16_t)dt_ms;
}

//将单色点阵绘制到当前显示帧
void GameUtil_DrawSprite(int16_t x, int16_t y, const uint16_t *rows,
                         uint8_t width, uint8_t height)
{
    uint8_t row, col;

    //每行用 16 位掩码表示，先检查精灵尺寸以保证位移有效。
    if (rows == (const uint16_t *)0 || width == 0U || width > 16U ||
        height == 0U || height > 16U)
    {
        return;
    }
    //从高位到低位展开每一行，只绘制已置位的像素。
    for (row = 0U; row < height; ++row)
    {
        for (col = 0U; col < width; ++col)
        {
            if ((rows[row] & (uint16_t)(1U << (width - 1U - col))) != 0U)
            {
                DisplayService_Pixel((int16_t)(x + col), (int16_t)(y + row));
            }
        }
    }
}
