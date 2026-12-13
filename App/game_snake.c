#include "game_snake.h"
#include "game_util.h"
#include "service_input.h"
#include "service_display.h"
#include <string.h>

/* 16x3 board, relative rotary turns, 140ms/cell. Each cell uses one byte;
   the game uses only static storage. */
static struct {
    uint8_t cells[SNAKE_CAPACITY], length, food, dead, won;
    SnakeDirection direction;
    int8_t turns[2];
    uint8_t turn_count;
    uint16_t elapsed, score;
} s_snake;

static uint8_t Occupies(uint8_t cell, unsigned count)
{
    unsigned i;
    //仅检查调用者指定的有效节数，移动时可按需排除蛇尾。
    for (i = 0; i < count; ++i) if (s_snake.cells[i] == cell) return 1;
    return 0;
}
static void PlaceFood(void)
{
    unsigned cell;
    uint16_t rank;
    if (s_snake.length == SNAKE_CAPACITY)
{
    //蛇身占满棋盘时直接获胜，无需再放置食物。
    s_snake.won = 1; return;
}
    //从空格序列中随机选一个序号，最后只剩一格时也能命中。
    rank = GameUtil_Random((uint16_t)(SNAKE_CAPACITY - s_snake.length));
    for (cell = 0; cell < SNAKE_CAPACITY; ++cell) {
        if (Occupies((uint8_t)cell, s_snake.length)) continue;
        if (rank == 0) { s_snake.food = (uint8_t)cell; return; }
        --rank;
    }
}
static void Reset(void)
{
    //建立朝右的三节蛇和首个食物，清空上一局的转向队列。
    memset(&s_snake, 0, sizeof(s_snake));
    s_snake.length = 3;
    s_snake.cells[0] = 24; s_snake.cells[1] = 23; s_snake.cells[2] = 22;
    s_snake.direction = SNAKE_RIGHT;
    s_snake.food = 28;
}
static void Step(void)
{
    int x, y;
    uint8_t next, grows;
    unsigned i, checked;
    //每移动一格只消费一次转向，快速连转不会在原地掉头撞到颈部。
    if (s_snake.turn_count) {
        s_snake.direction = (SnakeDirection)(((int)s_snake.direction + s_snake.turns[0] + 4) % 4);
        s_snake.turns[0] = s_snake.turns[1];
        --s_snake.turn_count;
    }
    //把头部格号换成行列坐标，再按朝向计算下一格。
    x = s_snake.cells[0] % SNAKE_COLS;
    y = s_snake.cells[0] / SNAKE_COLS;
    if (s_snake.direction == SNAKE_RIGHT) ++x;
    else if (s_snake.direction == SNAKE_LEFT) --x;
    else if (s_snake.direction == SNAKE_DOWN) ++y;
    else --y;
    //下一格越过棋盘边界则结束本局，不移动蛇身。
    if (x < 0 || x >= (int)SNAKE_COLS || y < 0 || y >= (int)SNAKE_ROWS) {
        s_snake.dead = 1; return;
    }
    next = (uint8_t)(y * (int)SNAKE_COLS + x);
    grows = (uint8_t)(next == s_snake.food);
    checked = s_snake.length - (grows ? 0U : 1U);
    //本步不增长时蛇尾会腾空，进入旧尾格不算自撞。
    if (Occupies(next, checked)) { s_snake.dead = 1; return; }
    //从尾到头后移蛇节，避免覆盖尚未读取的位置。
    if (grows) ++s_snake.length;
    for (i = s_snake.length - 1U; i > 0; --i) s_snake.cells[i] = s_snake.cells[i - 1U];
    s_snake.cells[0] = next;
    if (grows)
{
    //吃到食物后计分，再放置下一份食物或判定获胜。
    ++s_snake.score; PlaceFood();
}
}
void GameSnake_Init(void)
{
    //为首次进入游戏建立棋盘。
    Reset();
}
void GameSnake_Enter(void)
{
    //重新进入菜单项时重置蛇身、分数和转向。
    Reset();
}
void GameSnake_Exit(void)
{
    //蛇身存储在静态数组中，再次进入时重新布置棋盘。
}
void GameSnake_Update(uint32_t dt_ms)
{
    InputEvent_t event;
    uint8_t restart = 0;
    //分开处理按键重开和旋钮转向，最多预存两次相对转向。
    while (InputService_GetEvent(&event)) {
        if (!event.pressed) continue;
        if (event.source == INPUT_SOURCE_BUTTON && event.code == INPUT_A) restart = 1;
        if (event.source == INPUT_SOURCE_ROTARY && s_snake.turn_count < 2U &&
            (event.code == INPUT_UP || event.code == INPUT_DOWN))
            s_snake.turns[s_snake.turn_count++] = event.code == INPUT_UP ? -1 : 1;
    }
    if (s_snake.dead || s_snake.won)
{
    //胜负已定时只接受重新开局，暂停移动计时。
    if (restart) Reset(); return;
}
    //限制长间隔的追赶量，等到移动周期满后再前进一格。
    if (dt_ms > 100U) dt_ms = 100U;
    s_snake.elapsed = (uint16_t)(s_snake.elapsed + dt_ms);
    if (s_snake.elapsed >= SNAKE_MOVE_MS) {
        s_snake.elapsed = (uint16_t)(s_snake.elapsed - SNAKE_MOVE_MS);
        Step();
    }
}

static void DrawSnakeSegment(int16_t x, int16_t y, unsigned index)
{
    static const uint16_t body[7] = {
        0x1CU,0x3EU,0x7FU,0x6BU,0x7FU,0x3EU,0x1CU
    };
    static const uint16_t tail[7] = {
        0x08U,0x1CU,0x3EU,0x3EU,0x1CU,0x08U,0x00U
    };
    static const uint16_t head[4][7] = {
        /* right: two eye holes and a pointed nose */
        {0x18U,0x3CU,0x6EU,0x7FU,0x6EU,0x3CU,0x18U},
        /* down */
        {0x18U,0x3CU,0x66U,0x7EU,0x7EU,0x7EU,0x3CU},
        /* left */
        {0x18U,0x3CU,0x3BU,0x7FU,0x3BU,0x3CU,0x18U},
        /* up */
        {0x3CU,0x7EU,0x7EU,0x7EU,0x66U,0x3CU,0x18U}
    };
    const uint16_t *sprite = body;

    //头部按方向选图，尾节和中间身体使用各自的图案。
    if (index == 0U) sprite = head[s_snake.direction];
    else if (index + 1U == s_snake.length) sprite = tail;
    GameUtil_DrawSprite((int16_t)(x + 1), (int16_t)(y + 1), sprite, 7U, 7U);
}

static void DrawFood(int16_t x, int16_t y)
{
    static const uint16_t apple[7] = {
        0x10U,0x18U,0x3CU,0x7EU,0x7EU,0x3CU,0x18U
    };
    //绘制食物图案，调用者已将棋盘格换算为屏幕坐标。
    GameUtil_DrawSprite(x, y, apple, 7U, 7U);
}

void GameSnake_Render(void)
{
    unsigned i;
    int16_t x, y;
    //先取得缓冲并更新分数，显示服务忙时跳过本帧。
    if (!DisplayService_BeginFrame()) return;
    DisplayService_Text(0, 0, "SNAKE");
    DisplayService_Number(96, 0, s_snake.score, 5);
    if (s_snake.dead || s_snake.won) {
        DisplayService_Text(34, 11, s_snake.won ? "YOU WIN!" : "GAME OVER");
        DisplayService_Text(28, 23, "A RESTART");
    } else {
        //把蛇身格号映射到标题栏下方的像素格，随后绘制食物。
        for (i = 0; i < s_snake.length; ++i) {
            x = (int16_t)((s_snake.cells[i] % SNAKE_COLS) * 8U);
            y = (int16_t)(8U + (s_snake.cells[i] / SNAKE_COLS) * 8U);
            DrawSnakeSegment(x, y, i);
        }
        DrawFood((int16_t)((s_snake.food % SNAKE_COLS) * 8U + 1U),
                 (int16_t)(9U + (s_snake.food / SNAKE_COLS) * 8U));
    }
    //整张棋盘或结算提示绘制完成后提交。
    DisplayService_Present();
}
#ifdef ARCADE_TEST
void GameSnake_Debug(SnakeDebug *out)
{
    //给测试复制蛇身与状态快照，避免直接修改游戏私有数组。
    memcpy(out->cells, s_snake.cells, sizeof(out->cells));
    out->length = s_snake.length; out->direction = s_snake.direction;
    out->food = s_snake.food; out->score = s_snake.score;
    out->dead = s_snake.dead; out->won = s_snake.won; out->queued = s_snake.turn_count;
}
void GameSnake_TestSetup(const uint8_t *cells, uint8_t length, SnakeDirection direction, uint8_t food)
{
    //先复位，再用合法长度的测试布局覆盖默认棋盘。
    Reset();
    if (!length || length > SNAKE_CAPACITY) return;
    memcpy(s_snake.cells, cells, length);
    s_snake.length = length; s_snake.direction = direction; s_snake.food = food;
}
void GameSnake_TestPlaceFood(void)
{
    //测试可在布置蛇身后单独触发食物放置。
    PlaceFood();
}
#endif
