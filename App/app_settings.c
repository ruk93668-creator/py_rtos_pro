#include "app_settings.h"

#include "ota_uart.h"
#include "ble.h"
#include "boot_metadata.h"
#include "service_display.h"
#include "service_input.h"

static AppUartPort_t s_uart_port;
static uint8_t s_done;

void AppSettings_Init(void)
{
    //上电使用 Type-C 作为 OTA 端口，并清除上次退出设置页的标志。
    s_uart_port = APP_UART_TYPEC;

    (void)OtaUart_SetPort(OTA_UART_TYPEC);
    s_done = 0U;
}

void AppSettings_SetUart(AppUartPort_t port)
{
    if (port == APP_UART_TYPEC)
    {
        //驱动成功切换到 Type-C 后，才休眠蓝牙模块并更新显示状态。
        if (OtaUart_SetPort(OTA_UART_TYPEC))
        {
            BLE_Sleep();
            s_uart_port = APP_UART_TYPEC;
        }
    }
    else if (port == APP_UART_BLE)
    {
        //先唤醒蓝牙模块，确认串口切换成功后再记录 BLE 选择。
        BLE_Wakeup();
        if (OtaUart_SetPort(OTA_UART_BLE))
        {
            s_uart_port = APP_UART_BLE;
        }
    }
}

AppUartPort_t AppSettings_GetUart(void)
{
    //返回设置页记录的端口，供其他模块查询当前选择。
    return s_uart_port;
}

uint8_t AppSettings_GetUartFlag(void)
{
    //按协议约定的单字节标志提供端口选择。
    return (uint8_t)s_uart_port;
}

uint8_t AppSettings_GetCurrentVersion(uint32_t *version)
{
    BootSlotMetadata_t metadata;
    BootSlot_t slot;

    //调用方必须提供版本输出位置。
    if (version == (uint32_t *)0)
        return 0U;

    //从实际运行槽的元数据读取版本，读取失败时给出明确的无效结果。
    slot = App_GetCurrentSlot();
    if (slot == BOOT_SLOT_NONE || !BootMeta_Read(slot, &metadata)) {
        *version = 0U;
        return 0U;
    }

    *version = metadata.version;
    return 1U;
}

void AppSettings_Process(void)
{
    InputEvent_t event;

    //只处理按下事件，忽略按键释放，避免一次操作发生两次切换。
    while (InputService_GetEvent(&event)) {
        if (!event.pressed)
            continue;

        //方向键选择通信通道，确认或返回键结束本次设置。
        if (event.code == INPUT_UP) {
            AppSettings_SetUart(APP_UART_TYPEC);
        } else if (event.code == INPUT_DOWN) {
            AppSettings_SetUart(APP_UART_BLE);
        } else if (event.code == INPUT_A ||
                   event.code == INPUT_B ||
                   event.code == INPUT_BACK) {
            s_done = 1U;
            break;
        }
    }
}

void AppSettings_Render(void)
{
    uint32_t version;
    const char *port_name = (s_uart_port == APP_UART_TYPEC) ?
                            "TYPEC" : "BLE";

    //拿到绘图缓冲后才写本帧，显示驱动忙时等待下一轮。
    if (!DisplayService_BeginFrame())
        return;

    DisplayService_Text(0, 0, "SETTINGS-ciallo");
    DisplayService_Text(0, 8, "UART:");
    DisplayService_Text(36, 8, port_name);

    //展示当前通道标志，获取不到运行槽版本时保留错误提示。
    DisplayService_Text(0, 16, "FLAG:");
    DisplayService_Number(36, 16, (uint16_t)s_uart_port, 1U);
    DisplayService_Text(54, 16, "VER:");
    if (AppSettings_GetCurrentVersion(&version))
        DisplayService_Number(78, 16, (uint16_t)(version % 100000U), 5U);
    else
        DisplayService_Text(78, 16, "ERR");

    DisplayService_Text(0, 24, "A=OK B=BACK");
    //整页绘制完成后一次提交。
    DisplayService_Present();
}

uint8_t AppSettings_IsDone(void)
{
    //将退出请求交给上层菜单处理。
    return s_done;
}

void AppSettings_ClearDone(void)
{
    //上层确认退出后消费这个一次性标志。
    s_done = 0U;
}
