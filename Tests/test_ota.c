#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "app_update.h"
#include "boot_select.h"
#include "ota_receiver.h"

static unsigned int s_writes;
static bool s_write_ok;

bool App_UpdateBegin(uint32_t version, uint32_t size, uint32_t crc)
{
    //测试帧故意使用不同的小端字段，检查 BEGIN 的解码顺序。
    return version == 1U && size == 2U && crc == 3U;
}

bool App_UpdateWrite(uint32_t offset, const uint8_t *data, uint32_t length)
{
    //用返回值模拟写入失败，确认协议层保留相同序号供重试。
    assert(offset == 256U && length == 2U && data[0] == 0xABU && data[1] == 0xCDU);
    ++s_writes;
    return s_write_ok;
}

bool App_UpdateFinish(void)
{
    //假定整镜像校验成功，以检查 END 是否关闭序号窗口。
    return true;
}

bool App_UpdateAbort(void)
{
    //本组测试只验证 ABORT 结束协议会话的效果。
    return true;
}

static OtaRxResult_t SendFrame(uint8_t type, uint16_t seq, const uint8_t *payload,
                               uint16_t length, bool damage, OtaResponseType_t *response)
{
    uint8_t frame[OTA_FRAME_MAX_SIZE] = {OTA_FRAME_SOF_0, OTA_FRAME_SOF_1};
    uint16_t i, crc, reported_seq = 0xFFFFU;
    OtaRxResult_t result = OTA_RX_RESULT_NONE;

    //构造线上字节序；按需破坏 CRC，保证坏帧也能关联到请求序号。
    frame[2] = type;
    frame[3] = (uint8_t)seq;
    frame[4] = (uint8_t)(seq >> 8U);
    frame[5] = (uint8_t)length;
    frame[6] = (uint8_t)(length >> 8U);
    if (length != 0U)
        memcpy(&frame[OTA_FRAME_HEADER_SIZE], payload, length);
    crc = Ota_CRC16_Calculate(&frame[2], (uint16_t)(5U + length));
    frame[7U + length] = (uint8_t)(damage ? crc ^ 1U : crc);
    frame[8U + length] = (uint8_t)(crc >> 8U);

    //按串口实际交付粒度发送，尾字节之前不应发出响应。
    for (i = 0U; i < OTA_FRAME_MIN_SIZE + length; ++i)
    {
        assert(result == OTA_RX_RESULT_NONE);
        result = OtaReceiver_InputByte(frame[i], &reported_seq, response);
    }
    assert(reported_seq == seq);
    return result;
}

void TestOtaStateMachine(void)
{
    const uint8_t begin[] = {1U, 0U, 0U, 0U, 2U, 0U, 0U, 0U, 3U, 0U, 0U, 0U};
    const uint8_t data[] = {0U, 1U, 0U, 0U, 0xABU, 0xCDU};
    const uint8_t too_long[] = {0xAAU, 0x55U, OTA_CMD_DATA, 3U, 0U, 5U, 1U};
    OtaResponseType_t response;
    uint16_t seq;
    unsigned int i;

    //验证槽不可用、单槽可用、两槽版本比较和同版本优先级。
    assert(Boot_SelectSlot(false, 5U, false, 9U) == BOOT_SLOT_NONE);
    assert(Boot_SelectSlot(true, 5U, false, 9U) == BOOT_SLOT_A);
    assert(Boot_SelectSlot(false, 9U, true, 5U) == BOOT_SLOT_B);
    assert(Boot_SelectSlot(true, 9U, true, 9U) == BOOT_SLOT_A);
    assert(Boot_SelectSlot(true, 8U, true, 9U) == BOOT_SLOT_B);
    assert(Boot_SelectSlot(true, 9U, true, 8U) == BOOT_SLOT_A);
    assert(Boot_IsStateBootable(SLOT_STATE_CONFIRMED) && Boot_IsStateBootable(SLOT_STATE_PENDING));
    assert(!Boot_IsStateBootable(SLOT_STATE_BAD) && !Boot_IsStateBootable(SLOT_STATE_DOWNLOADING));

    //独立标准向量验证 CRC，再检查超长声明、噪声和重复同步字后的恢复。
    assert(Ota_CRC16_Calculate((const uint8_t *)"123456789", 9U) == 0x29B1U);
    OtaReceiver_Init();
    for (i = 0U; i < sizeof(too_long) - 1U; ++i)
        assert(OtaReceiver_InputByte(too_long[i], NULL, NULL) == OTA_RX_RESULT_NONE);
    assert(OtaReceiver_InputByte(too_long[i], &seq, &response) == OTA_RX_RESULT_ERROR && seq == 0xFFFFU);
    assert(OtaReceiver_InputByte(0x11U, NULL, NULL) == OTA_RX_RESULT_NONE);
    assert(OtaReceiver_InputByte(0xAAU, NULL, NULL) == OTA_RX_RESULT_NONE);
    assert(SendFrame(OTA_CMD_QUERY_INFO, 0U, NULL, 0U, false, &response) == OTA_RX_RESULT_OK);
    assert(response == OTA_RESPONSE_INFO);

    //会话外写入、错误序号和坏 CRC 都必须在调用写入接口之前被拒绝。
    assert(SendFrame(OTA_CMD_DATA, 1U, data, sizeof(data), false, &response) == OTA_RX_RESULT_ERROR);
    assert(SendFrame(OTA_CMD_BEGIN, 0U, begin, sizeof(begin), false, &response) == OTA_RX_RESULT_OK);
    assert(response == OTA_RESPONSE_ACK);
    assert(SendFrame(OTA_CMD_DATA, 2U, data, sizeof(data), false, &response) == OTA_RX_RESULT_ERROR);
    assert(SendFrame(OTA_CMD_DATA, 1U, data, sizeof(data), true, &response) == OTA_RX_RESULT_ERROR);
    assert(s_writes == 0U);

    //写入失败后可以按原序号重试；INFO 不改变状态，成功 DATA 的重复帧应被拒绝。
    assert(SendFrame(OTA_CMD_DATA, 1U, data, sizeof(data), false, &response) == OTA_RX_RESULT_ERROR);
    assert(SendFrame(OTA_CMD_QUERY_INFO, 0U, NULL, 0U, false, &response) == OTA_RX_RESULT_OK);
    s_write_ok = true;
    assert(SendFrame(OTA_CMD_DATA, 1U, data, sizeof(data), false, &response) == OTA_RX_RESULT_OK);
    assert(SendFrame(OTA_CMD_DATA, 1U, data, sizeof(data), false, &response) == OTA_RX_RESULT_ERROR);
    assert(s_writes == 2U);

    //END 和 ABORT 均关闭会话，重新 BEGIN 后从序号一开始。
    assert(SendFrame(OTA_CMD_END, 2U, NULL, 0U, false, &response) == OTA_RX_RESULT_OK);
    assert(SendFrame(OTA_CMD_END, 3U, NULL, 0U, false, &response) == OTA_RX_RESULT_ERROR);
    assert(SendFrame(OTA_CMD_BEGIN, 0U, begin, sizeof(begin), false, &response) == OTA_RX_RESULT_OK);
    assert(SendFrame(OTA_CMD_ABORT, 1U, NULL, 0U, false, &response) == OTA_RX_RESULT_OK);
    assert(SendFrame(OTA_CMD_DATA, 2U, data, sizeof(data), false, &response) == OTA_RX_RESULT_ERROR);
    puts("PASS OTA byte stream, sequence retries, session teardown and A/B selection");
}
