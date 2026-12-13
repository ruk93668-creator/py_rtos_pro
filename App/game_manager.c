#include "game_manager.h"
#include "game_dino.h"
#include "game_snake.h"
#include "game_arcade.h"
#include "service_input.h"
#include "service_display.h"

typedef struct
{
    GameId_t id;
    GameOps_t ops;
} GameRegistration_t;

static const GameRegistration_t s_games[GAME_ID_COUNT] =
{
    {GAME_ID_DINO, {GameDino_Init, GameDino_Enter, GameDino_Update, GameDino_Render, GameDino_Exit}},
    {GAME_ID_SNAKE, {GameSnake_Init, GameSnake_Enter, GameSnake_Update, GameSnake_Render, GameSnake_Exit}},
    {GAME_ID_PLANE, {GamePlane_Init, GamePlane_Enter, GamePlane_Update, GamePlane_Render, GamePlane_Exit}},
    {GAME_ID_RACING, {GameRacing_Init, GameRacing_Enter, GameRacing_Update, GameRacing_Render, GameRacing_Exit}},
    {GAME_ID_FLAPPY, {GameFlappy_Init, GameFlappy_Enter, GameFlappy_Update, GameFlappy_Render, GameFlappy_Exit}},
    {GAME_ID_SHOOTER, {GameShooter_Init, GameShooter_Enter, GameShooter_Update, GameShooter_Render, GameShooter_Exit}},
    {GAME_ID_FISHING, {GameFishing_Init, GameFishing_Enter, GameFishing_Update, GameFishing_Render, GameFishing_Exit}}
};

static GameId_t s_current_id;
static uint8_t s_running;
static uint8_t s_exit_pending;
static uint8_t s_paused;

//初始化游戏注册表中的实例
void GameManager_Init(void)
{
    uint8_t index;

    //初始化所有注册游戏，等待菜单选中后再调用相应的 Enter。
    s_current_id = GAME_ID_DINO;
    s_running = 0U;
    s_exit_pending = 0U;
    s_paused = 0U;
    for (index = 0U; index < GAME_ID_COUNT; index++)
    {
        s_games[index].ops.Init();
    }
}

//切换并进入指定游戏
uint8_t GameManager_Start(GameId_t game_id)
{
    //先校验注册表索引，再退出当前游戏，以免非法请求打断运行。
    if ((unsigned)game_id >= GAME_ID_COUNT)
    {
        return 0U;
    }
    if (s_running != 0U)
    {
        s_games[s_current_id].ops.Exit();
    }
    s_current_id = game_id;
    //进入新游戏前清掉菜单输入，避免启动按键触发游戏动作。
    InputService_ClearFrame();
    s_paused = 0;
    s_games[s_current_id].ops.Enter();
    s_running = 1U;
    s_exit_pending = 0U;
    return 1U;
}

//处理返回、暂停及当前游戏逻辑
void GameManager_Update(uint32_t dt_ms)
{
    //空闲时跳过更新；返回键优先于暂停和游戏逻辑。
    if (s_running == 0U)
    {
        return;
    }
    if (InputService_ConsumeBack() != 0U)
    {
        s_games[s_current_id].ops.Exit();
        s_running = 0U;
        s_exit_pending = 1U;
        return;
    }
    //暂停时保留游戏状态，仅在恢复后推进时间。
    if (InputService_ConsumePress(INPUT_PAUSE)) s_paused ^= 1U;
    if (!s_paused) s_games[s_current_id].ops.Update(dt_ms);
}

//绘制当前游戏或暂停页
void GameManager_Render(void)
{
    if (s_running != 0U)
    {
        //暂停界面由管理器绘制，正常画面交给当前游戏。
        if (s_paused) {
            if (!DisplayService_BeginFrame()) return;
            DisplayService_Text(40, 5, "PAUSED");
            DisplayService_Text(4, 18, "SHAKE TO RESUME");
            DisplayService_Present();
            return;
        }
        s_games[s_current_id].ops.Render();
    }
}

//查询是否仍处于游戏模式
uint8_t GameManager_IsRunning(void)
{
    //菜单根据此状态决定继续绘制游戏还是返回菜单。
    return s_running;
}

//获取并消费退出通知
uint8_t GameManager_ConsumeExit(void)
{
    uint8_t value;

    //取出并清除退出通知，保证调用者只消费一次。
    value = s_exit_pending;
    s_exit_pending = 0U;
    return value;
}
