#include "service_display.h"
#include "service_config.h"
#include "oled.h"

static uint32_t s_presented_at;
static uint8_t s_have_frame, s_drawing;

//初始化显示设备，允许应用立即绘制第一帧。
void DisplayService_Init(void)
{
    //首帧没有前一次提交时刻，后续帧才需要限速。
    OLED_Init();
    s_presented_at = 0U;
    s_have_frame = s_drawing = 0U;
}

//为应用打开一帧，成功后才可更新绘图缓冲区。
uint8_t DisplayService_BeginFrame(void)
{
    //上一帧正在绘制或距上次提交过近时，保留已有内容。
    if (s_drawing || (s_have_frame &&
        (uint32_t)(HAL_GetTick() - s_presented_at) < SERVICE_DISPLAY_PERIOD_MS))
        return 0U;

    //取得绘图权后清空旧图，让本帧从空白缓冲区开始。
    s_drawing = 1U;
    OLED_Clear();
    return 1U;
}

//同步刷新当前帧，释放应用持有的绘图状态。
void DisplayService_Present(void)
{
    //只有 BeginFrame 成功后才接受提交。
    if (!s_drawing)
        return;

    //以刷新开始时刻限速，驱动返回后才允许绘制下一帧。
    s_presented_at = HAL_GetTick();
    OLED_Refresh();
    s_drawing = 0U;
    s_have_frame = 1U;
}

//在当前帧点亮一个像素。
void DisplayService_Pixel(int16_t x, int16_t y)
{
    //坐标沿用 OLED 缓冲区坐标系，越界裁剪由驱动处理。
    OLED_DrawPixel(x, y, 1U);
}

//绘制两点之间的线段。
void DisplayService_Line(int16_t x0, int16_t y0, int16_t x1, int16_t y1)
{
    //向当前缓冲区描线，整帧完成后由 Present 统一刷新。
    OLED_DrawLine(x0, y0, x1, y1, 1U);
}

//绘制矩形边框。
void DisplayService_Rect(int16_t x, int16_t y, int16_t width, int16_t height)
{
    //宽和高按像素计，矩形内部保留已有图形。
    OLED_DrawRect(x, y, width, height, 1U);
}

//填充矩形区域。
void DisplayService_FillRect(int16_t x, int16_t y, int16_t width, int16_t height)
{
    //用点亮色覆盖区域内的像素，调用者无需逐行绘制。
    OLED_FillRect(x, y, width, height, 1U);
}

//在当前帧绘制字符串。
void DisplayService_Text(int16_t x, int16_t y, const char *text)
{
    //字形选择和像素排列交给 OLED 驱动。
    OLED_DrawString(x, y, text, 1U);
}

//按指定宽度显示十进制数，不足的高位补零。
void DisplayService_Number(int16_t x, int16_t y, uint16_t value, uint8_t digits)
{
    char text[6];
    uint8_t index;

    //为字符串结束符预留一字节，最多显示五位。
    if (digits > 5U)
        digits = 5U;
    text[digits] = '\0';

    //从右向左取低位，显示宽度不足时沿用低位数字。
    for (index = digits; index > 0U; --index)
    {
        text[index - 1U] = (char)('0' + value % 10U);
        value = (uint16_t)(value / 10U);
    }
    DisplayService_Text(x, y, text);
}
