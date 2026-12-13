# 模块职责与函数注释约定

## 固件

| 入口 | 负责的工作 |
| --- | --- |
| `core/Src/main.c` | 依次初始化 HAL、时钟、BSP、服务、应用及 OTA 串口，建立四个 FreeRTOS 任务并启动调度。 |
| `App/` | 每帧获取输入快照，决定菜单、设置或游戏模式。游戏管理器通过注册表进入、更新、绘制及退出当前游戏。 |
| `Service/` | 处理输入、动作识别、菜单、显示节拍与 OTA 协议。显示服务批准新帧后，调用方才能清屏和绘制。 |
| `Driver/`、`BSP/` | 驱动提供按键、传感器、OLED 和 OTA 串口适配。BSP 管理板级 GPIO、I²C、USART 和中断收发。 |
| `boot/` | 应用使用更新接口写非运行槽。Bootloader 校验元数据、向量和 CRC，选择镜像并记录试启动。 |

**输入服务与菜单。** `service_input.c` 持有按键、旋钮和动作事件队列，应用每帧获取快照。菜单模块 `service_enmu.c` 消费事件并绘制当前项目。只需输入接口的服务直接包含 `service_input.h`。

**任务边界。** 应用任务每 10 ms 推进一帧，运行达到 3 秒后尝试确认当前槽。输入任务每 5 ms 更新动作和按键。传感器任务每 20 ms 更新采样快照。OTA 任务排空所选端口的输入后延时约 1 ms。跨任务读取先复制共享状态，较慢的绘图、串口和 I²C 事务放在临界区外。

**OTA 路径。** `OtaUart_Process` 从串口取字节并发送响应。`OtaReceiver_InputByte` 识别同步字、检查大小并收齐一帧。`Ota_ParseFrame` 核对线格式和 CRC，私有命令处理函数维护升级序号。`App_Update*` 处理非运行槽的擦写、校验和会话状态。修改其中一层时保留长度、字节序、CRC 覆盖范围、ACK 序号和 Metadata 布局。

## 上位机

根目录的 `roxy_ota_send.py` 提供命令行入口。`shangweiji/roxy_ota/` 下，`core/` 处理设备查询、协议和传输，`firmware/` 处理固件包，`gui/` 负责界面与后台任务。GUI 通过工作线程交付进度、结果和错误，在主线程更新控件。改变固件协议时，要对照两端的帧序、字段和离线测试。

## 函数内部注释

- 新写或修改的自有函数，在函数体内用简短中文说明关键步骤。C 使用 `//`，Python 使用 `#`。函数头概括用途，函数体说明每个关键阶段的目的。
- 长函数按执行顺序注释前置检查、状态选择、数据处理、提交以及失败后的处置。复杂分支内说明触发条件、状态归属和重试时哪些数据仍有效。
- 说明顺序影响的结果。例如 CRC 失败时写入接口不可执行，写入失败时要保留期望序号。对共享缓冲区注明生产者、消费者或可访问时间。
- 同一组字段或一次事务可共用一条注释。保留现有源文件编码；本仓库同时存在 GBK 与 UTF-8，带中文的 UTF-8 C 源文件在需要 MSVC 自动识别时使用 UTF-8 BOM。

```c
//后续命令只接受当前期望的序号，失败时保留序号供重试。
if (!s_seq_active || seq != s_expected_seq)
    return false;
if (!Ota_HandleFrame(type, payload, payload_length))
    return false;

//END 与 ABORT 关闭序号窗口，成功的 DATA 推进至下一包。
if (type == OTA_CMD_END || type == OTA_CMD_ABORT)
    Ota_ResetSequence();
else
    s_expected_seq++;
```

## 验证入口

在仓库根目录运行 `Tools/run_tests.ps1` 检查真实 App/Service、OTA 组帧、会话序号与启动选槽。测试用桩代替串口和 Flash。`Tools/check_upper_armcc.ps1` 独立编译 App/Service。最终链接使用 `MDK-ARM/yxj.uvprojx` 的 `Application_A`、`Application_B`、`Bootloader` 三个目标。实板验收另行验证串口升级、掉电回滚及 BLE 通信。
