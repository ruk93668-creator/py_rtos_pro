#include "service_enmu.h"
#include "service_display.h"
#include "service_config.h"
#include "menu_icons.h"
#include "py32f0xx_hal.h"

static const char *const s_names[GAME_ID_COUNT] = {
    "DINO", "SNAKE", "PLANE", "RACING", "FLAPPY", "SHOOTER", "FISHING"
};
#define MENU_ITEM_SETTINGS ((uint8_t)GAME_ID_COUNT)
#define MENU_ITEM_COUNT    ((uint8_t)(GAME_ID_COUNT + 1U))

static uint8_t s_selected_item;
static uint8_t s_start_pending;
static uint8_t s_settings_pending;
static uint32_t s_move_ready_ms, s_start_ready_ms, s_animation_ms;
static int32_t s_offset, s_velocity;
static uint8_t s_remainder_ms;

#define MENU_MOVE_STEP_MS 10U
#define MENU_SPACING_Q8   (64 * 256)
#define MENU_MAX_OFFSET_Q8 (96 * 256)
#define MENU_SPRING_DIVISOR 32
#define MENU_DRAG 12

//计算菜单位移或速度的幅值。
static int32_t MenuAbs(int32_t value)
{
    //位移和速度使用有符号定点数，距离和停稳判定只关心幅值。
    return value < 0 ? -value : value;
}

//取得轮播菜单中的相邻项目。
static uint8_t MenuNeighbour(int slot)
{
    int item = (int)s_selected_item + slot;
    //从当前选择沿相对槽位移动，越过首尾时回到另一端。
    while (item < 0) item += MENU_ITEM_COUNT;
    while (item >= MENU_ITEM_COUNT) item -= MENU_ITEM_COUNT;
    return (uint8_t)item;
}

//求当前靠近显示中心的菜单项。
static uint8_t MenuVisibleItem(void)
{
    //按半个图标间距取整，决定滑动过程中离屏幕中心最近的项目。
    int slot = (int)((MenuAbs(s_offset) + MENU_SPACING_Q8 / 2) / MENU_SPACING_Q8);
    return MenuNeighbour(s_offset < 0 ? slot : -slot);
}

//根据经过时间推进图标回弹。
static void MenuAnimate(uint32_t now_ms)
{
    uint32_t elapsed = now_ms - s_animation_ms;
    s_animation_ms = now_ms;
    //限制长时间停顿后的追赶步数，再加回上帧不足一步的时间。
    if (elapsed > 100U) elapsed = 100U;
    elapsed += s_remainder_ms;
    for (; elapsed >= MENU_MOVE_STEP_MS; elapsed -= MENU_MOVE_STEP_MS) {
        //用固定时间步长更新回弹速度和位移，足够接近静止时归零。
        s_velocity += (-s_offset - MENU_DRAG * s_velocity) / MENU_SPRING_DIVISOR;
        s_offset += s_velocity;
        if (MenuAbs(s_offset) < 128 && MenuAbs(s_velocity) < 32)
            s_offset = s_velocity = 0;
    }
    s_remainder_ms = (uint8_t)elapsed;
}

//在指定水平中心绘制游戏图标。
static void MenuDrawIcon(GameId_t id, int16_t center, uint8_t pose)
{
    int x = center - MENU_ICON_WIDTH / 2;
    int first = x < 0 ? -x : 0;
    int last = x + MENU_ICON_WIDTH > 128 ? 128 - x : MENU_ICON_WIDTH;
    int row, column;
    //先裁出屏幕内可见列，再仅绘制该范围内位图置位的像素。
    if (first >= last) return;
    for (row = 0; row < MENU_ICON_HEIGHT; ++row) {
        uint32_t bits = s_menu_icons[id][pose][row];
        for (column = first; column < last; ++column)
            if (bits & (1UL << (31 - column)))
                DisplayService_Pixel((int16_t)(x + column), (int16_t)(8 + row));
    }
}

//绘制独立的设置入口图标。
static void MenuDrawSettingsIcon(int16_t center)
{
    int16_t left = (int16_t)(center - 15);
    //用显示服务的基本图元绘制设置图标，无需占用游戏注册编号。
    DisplayService_Rect(left, 10, 30, 12);
    DisplayService_Rect((int16_t)(center - 5), 13, 10, 6);
    DisplayService_Line((int16_t)(center - 10), 16,
                        (int16_t)(center + 10), 16);
}

//按菜单项目类型选择对应图标。
static void MenuDrawItem(uint8_t item, int16_t center, uint8_t pose)
{
    //设置页使用静态图形，游戏项按当前姿态选择图标帧。
    if (item == MENU_ITEM_SETTINGS) {
        (void)pose;
        MenuDrawSettingsIcon(center);
    } else if (item < (uint8_t)GAME_ID_COUNT) {
        MenuDrawIcon((GameId_t)item, center, pose);
    }
}

//建立菜单初始选择与动画状态。
void MenuService_Init(void)
{
    //从默认游戏开始，短暂屏蔽确认键，避免进入菜单时沿用上一页输入。
    s_selected_item = (uint8_t)GAME_ID_DINO;
    s_start_pending = 0U;
    s_settings_pending = 0U;
    s_move_ready_ms = HAL_GetTick();
    s_start_ready_ms = s_move_ready_ms + SERVICE_MENU_START_GUARD_MS;
    s_animation_ms = s_move_ready_ms;
    s_offset = s_velocity = 0;
    s_remainder_ms = 0U;
}

//消费本帧的滚动和确认事件。
void MenuService_HandleInput(void)
{
    InputEvent_t event;
    uint32_t now = HAL_GetTick();
    MenuAnimate(now);
    while (InputService_GetEvent(&event)) {
        //只响应按下边沿，已有确认请求时等待应用取走。
        if (!event.pressed || s_start_pending || s_settings_pending) continue;
        if ((event.code == INPUT_UP || event.code == INPUT_DOWN) &&
            (int32_t)(now - s_move_ready_ms) < 0) continue;
        if (event.code == INPUT_UP || event.code == INPUT_DOWN) {
            //限制连续滚动的位移；图标仍在回弹时也可以接受下一次有效方向输入。
            int direction = event.code == INPUT_DOWN ? 1 : -1;
            int32_t next_offset = s_offset + direction * MENU_SPACING_Q8;
            if (MenuAbs(next_offset) > MENU_MAX_OFFSET_Q8) continue;
            s_selected_item = MenuNeighbour(direction);
            s_offset = next_offset;
            s_move_ready_ms = now + SERVICE_MENU_DAMPING_MS;
        } else if (event.code == INPUT_A) {
            //进入菜单的保护时间结束后，分别登记设置页或游戏启动意图。
            if ((int32_t)(now - s_start_ready_ms) >= 0) {
                if (s_selected_item == MENU_ITEM_SETTINGS)
                    s_settings_pending = 1U;
                else
                    s_start_pending = 1U;
            }
            break;
        }
    }
}

//绘制并提交当前可见的菜单帧。
void MenuService_Render(void)
{
    int slot;
    int16_t offset_px;
    uint8_t pose;
    uint8_t visible;
    uint32_t now = HAL_GetTick();
    MenuAnimate(now);
    //先推进动画，显示服务允许刷新时才重新绘制整帧。
    if (!DisplayService_BeginFrame()) return;
    offset_px = (int16_t)(s_offset / 256);
    pose = (uint8_t)((now / MENU_ICON_FRAME_MS) & 1U);
    //按定点位移绘制中心项及两侧邻项，使轮播在首尾连续。
    for (slot = -2; slot <= 2; ++slot)
        MenuDrawItem(MenuNeighbour(slot),
                     (int16_t)(64 + slot * 64 + offset_px), pose);
    //标签和页码跟随屏幕中央实际可见项，再统一提交显示。
    visible = MenuVisibleItem();
    if (visible == MENU_ITEM_SETTINGS)
        DisplayService_Text(2, 25, "SETTINGS");
    else
        DisplayService_Text(2, 25, s_names[visible]);
    DisplayService_Number(110, 0, (uint16_t)(visible + 1U), 1U);
    DisplayService_Text(116, 0, "-8");
    DisplayService_Present();
}

//取得已确认的游戏启动请求。
uint8_t MenuService_ConsumeStart(GameId_t *game_id)
{
    //只有动画已停稳且当前项为游戏时才取走启动请求。
    if (!game_id || !s_start_pending || s_offset || s_velocity ||
        s_selected_item >= (uint8_t)GAME_ID_COUNT) return 0U;
    *game_id = (GameId_t)s_selected_item;
    s_start_pending = 0U;
    return 1U;
}

//取得已确认的设置页请求。
uint8_t MenuService_ConsumeSettings(void)
{
    //保留设置请求直到图标对齐，避免切页打断滚动动画。
    if (!s_settings_pending || s_offset || s_velocity ||
        s_selected_item != MENU_ITEM_SETTINGS) return 0U;
    s_settings_pending = 0U;
    return 1U;
}

#ifdef ARCADE_TEST
//为测试提供一份菜单状态快照。
void MenuService_Debug(MenuDebug *debug)
{
    //截取选择、屏幕中心项和回弹状态，便于主机测试判定动画结果。
    if (!debug) return;
    debug->selected = (GameId_t)s_selected_item;
    debug->visible = (GameId_t)MenuVisibleItem();
    debug->offset = s_offset;
    debug->velocity = s_velocity;
    debug->start_pending = s_start_pending;
}
#endif
