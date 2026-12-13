#ifndef SERVICE_ENMU_H
#define SERVICE_ENMU_H

#include <stdint.h>
#include "game_id.h"
#include "service_input.h"

//菜单选择、动画和页面切换意图由 App 任务独占。
void MenuService_Init(void);
void MenuService_HandleInput(void);
void MenuService_Render(void);
uint8_t MenuService_ConsumeStart(GameId_t *game_id);
//设置入口独立于游戏，确认后返回一次。
uint8_t MenuService_ConsumeSettings(void);

#ifdef ARCADE_TEST
typedef struct {
    GameId_t selected;
    GameId_t visible;
    int32_t offset;
    int32_t velocity;
    uint8_t start_pending;
} MenuDebug;
void MenuService_Debug(MenuDebug *debug);
#endif

#endif
