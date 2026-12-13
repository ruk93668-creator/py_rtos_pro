#include "ota_receiver.h"
#include "ota_protocol.h"

#include <stdbool.h>

typedef enum
{
	OTA_RX_WAIT_SOF0 = 0,
	OTA_RX_WAIT_SOF1,
	OTA_RX_RECEIVING

} OtaRxState_t;

//接收状态由当前 OTA 串口使用，换端口时丢弃未收完的帧。
static OtaRxState_t s_rx_state;
static uint8_t s_frame_buffer[OTA_FRAME_MAX_SIZE];
static uint16_t s_frame_length;
static uint16_t s_expected_length;

//加载接收缓冲内的小端长度字段
static uint16_t Ota_ReadU16LE(const uint8_t *data)
{
    //长度字段以小端传输，在完整固定头到齐后读取。
    return ((uint16_t)data[0]) | ((uint16_t)data[1] << 8U);
}

//将组帧器复位到搜寻同步字状态
void OtaReceiver_Init(void)
{
    //丢弃旧帧长度，从下一次同步字开始重新组帧。
    s_rx_state = OTA_RX_WAIT_SOF0;
    s_frame_length = 0U;
    s_expected_length = 0U;
}

//接受单字节输入，完整帧到齐后报告执行结果
OtaRxResult_t OtaReceiver_InputByte(uint8_t byte, uint16_t *seq_out,
                                    OtaResponseType_t *response_out)
{
    uint16_t payload_length;
    bool parse_ok;

    //半帧无法确认请求序号，保持未知序号和默认响应。
    if (seq_out != NULL)
        *seq_out = 0xFFFFU;
    if (response_out != NULL)
        *response_out = OTA_RESPONSE_ACK;

    switch (s_rx_state)
    {
    case OTA_RX_WAIT_SOF0:
        //忽略前导噪声，直到出现同步字的第一个字节。
        if (byte == OTA_FRAME_SOF_0)
        {
            s_frame_buffer[0] = byte;
            s_frame_length = 1U;
            s_rx_state = OTA_RX_WAIT_SOF1;
        }
        return OTA_RX_RESULT_NONE;

    case OTA_RX_WAIT_SOF1:
        //重复的首字节仍可作为下一帧开头，其他失配则重新寻找同步字。
        if (byte == OTA_FRAME_SOF_1)
        {
            s_frame_buffer[1] = byte;
            s_frame_length = 2U;
            s_rx_state = OTA_RX_RECEIVING;
        }
        else if (byte != OTA_FRAME_SOF_0)
        {
            OtaReceiver_Init();
        }
        return OTA_RX_RESULT_NONE;

    case OTA_RX_RECEIVING:
        //保护静态接收缓冲区，只在固定头收齐后解码声明的载荷长度。
        if (s_frame_length >= OTA_FRAME_MAX_SIZE)
        {
            OtaReceiver_Init();
            return OTA_RX_RESULT_NONE;
        }
        s_frame_buffer[s_frame_length++] = byte;
        if (s_frame_length == OTA_FRAME_HEADER_SIZE)
        {
            payload_length = Ota_ReadU16LE(&s_frame_buffer[5]);
            if (payload_length > OTA_FRAME_MAX_PAYLOAD_SIZE)
            {
                OtaReceiver_Init();
                return OTA_RX_RESULT_ERROR;
            }
            s_expected_length = OTA_FRAME_HEADER_SIZE + payload_length + OTA_FRAME_CRC_SIZE;
            if (s_expected_length > OTA_FRAME_MAX_SIZE)
            {
                OtaReceiver_Init();
                return OTA_RX_RESULT_ERROR;
            }
        }

        //只有完整帧才交协议层校验及执行，成功和失败都要释放接收状态。
        if (s_expected_length == 0U || s_frame_length != s_expected_length)
            return OTA_RX_RESULT_NONE;
        parse_ok = Ota_ParseFrame(s_frame_buffer, s_frame_length, seq_out, response_out);
        OtaReceiver_Init();
        return parse_ok ? OTA_RX_RESULT_OK : OTA_RX_RESULT_ERROR;

    default:
        //状态无效时丢弃本字节，重新等待帧头。
        OtaReceiver_Init();
        return OTA_RX_RESULT_ERROR;
    }
}

//批量输入一段串口数据
void OtaReceiver_Input(const uint8_t *data, uint16_t length)
{
    uint16_t i;

    //批量输入复用逐字节状态机，允许一帧跨多个数据块到达。
    if (data == NULL)
        return;
    for (i = 0U; i < length; i++)
        OtaReceiver_InputByte(data[i], NULL, NULL);
}
