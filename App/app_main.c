#include "app_main.h"
#include "app_settings.h"
#include "game_manager.h"
#include "service_enmu.h"

typedef enum
{
    APP_MODE_MENU = 0,
    APP_MODE_GAME,
    APP_MODE_SETTINGS
} AppMode_t;

static AppMode_t s_mode;

//初始化菜单、设置和游戏运行状态
void AppMain_Init(void)
{
    //启动时准备菜单、设置页和游戏实例，第一帧从菜单开始。
    MenuService_Init();
    AppSettings_Init();
    GameManager_Init();
    s_mode = APP_MODE_MENU;
}

//消费一帧输入并驱动当前界面
void AppMain_Process(uint32_t dt_ms)
{
    GameId_t game_id;
    //本轮只取一次输入快照，切换界面后仍使用同一帧的输入。
    InputService_BeginFrame();

    if (s_mode == APP_MODE_MENU)
    {
        MenuService_HandleInput();
        //菜单优先处理设置请求，进入设置页时立即绘制首帧。
        if (MenuService_ConsumeSettings() != 0U)
        {
            AppSettings_ClearDone();
            s_mode = APP_MODE_SETTINGS;
            AppSettings_Render();
        }
        else if (MenuService_ConsumeStart(&game_id) != 0U)
        {
            //只有游戏成功进入运行态才切换界面。
            if (GameManager_Start(game_id) != 0U)
            {
                s_mode = APP_MODE_GAME;
                GameManager_Render();
            }
        }
        else
        {
            MenuService_Render();
        }
    }
    else if (s_mode == APP_MODE_SETTINGS)
    {
        //设置页消费当前帧输入，退出后立即重绘菜单。
        AppSettings_Process();
        if (AppSettings_IsDone() != 0U)
        {
            AppSettings_ClearDone();
            s_mode = APP_MODE_MENU;
            MenuService_Render();
        }
        else
        {
            AppSettings_Render();
        }
    }
    else
    {
        //先推进游戏状态，再根据退出结果选择本帧绘制的界面。
        GameManager_Update(dt_ms);
        if (GameManager_IsRunning() == 0U)
        {
            s_mode = APP_MODE_MENU;
            MenuService_Render();
        }
        else
        {
            GameManager_Render();
        }
    }
}
