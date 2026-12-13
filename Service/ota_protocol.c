#include "ota_protocol.h"

#include "app_update.h"
#include "boot_config.h"
#include "boot_metadata.h"

#include <string.h>
static bool s_seq_active = false;
static uint16_t s_expected_seq = 0U;

//结束协议序号会话
static void Ota_ResetSequence(void)
{
    //终止会话后必须再收到 BEGIN，才能接受后续 DATA。
    s_seq_active = false;
    s_expected_seq = 0U;
}

//解码未对齐的小端 16 位字段
static uint16_t Ota_ReadU16LE(const uint8_t *data)
{
    //按线协议小端格式读取，允许字段所在地址未对齐。
    return ((uint16_t)data[0]) |
           ((uint16_t)data[1] << 8U);
}

//解码未对齐的小端 32 位字段
static uint32_t Ota_ReadU32LE(const uint8_t *data)
{
    //版本、长度和 CRC32 均按低字节在前的顺序传输。
    return ((uint32_t)data[0]) |
           ((uint32_t)data[1] << 8U) |
           ((uint32_t)data[2] << 16U) |
           ((uint32_t)data[3] << 24U);
}

//校验 BEGIN 载荷并启动写入
static bool Ota_HandleBegin(const uint8_t *payload,
                     uint16_t length)
{
	uint32_t version;
	uint32_t firmware_size;
	uint32_t firmware_crc32;
	
	if (payload == NULL)
		return false;
	//BEGIN 的版本、镜像长度和 CRC32 均为必填字段。
	if (length != OTA_BEGIN_PAYLOAD_SIZE)
		return false;
	
	version =
			Ota_ReadU32LE(&payload[0]);

	firmware_size =
			Ota_ReadU32LE(&payload[4]);

	firmware_crc32 =
			Ota_ReadU32LE(&payload[8]);	
	
	return App_UpdateBegin(
        version,
        firmware_size,
        firmware_crc32);
}

//解码 DATA 偏移和数据区
static bool Ota_HandleData(const uint8_t *payload,
                    uint16_t length)
{
	uint32_t offset;
  uint16_t data_length;
	
	if (payload == NULL)
		return false;
	//DATA 必须同时包含写入偏移和至少一个固件字节。
	if (length <= OTA_DATA_OFFSET_SIZE)
		return false;	
	
	if (length >
     (OTA_DATA_OFFSET_SIZE + OTA_DATA_MAX_SIZE))
        return false;
	offset =
        Ota_ReadU32LE(&payload[0]);
	data_length =
        length - OTA_DATA_OFFSET_SIZE;
	
	return App_UpdateWrite(
        offset,
        &payload[OTA_DATA_OFFSET_SIZE],
        data_length);
}

//完成本次镜像写入
static bool Ota_HandleEnd(const uint8_t *payload,
                   uint16_t length)
{
	(void)payload;
	
	if (length != 0U)
	{
		return false;
	}

	//空载荷 END 请求校验完整镜像并提交待启动状态。
	return App_UpdateFinish();
}

//终止本次镜像写入
static bool Ota_HandleAbort(const uint8_t *payload,
								 uint16_t length)
{
	(void)payload;
	
	if (length != 0U)
	{
		return false;
	}

	//空载荷 ABORT 请求结束当前写入会话。
	return App_UpdateAbort();
}

//生成当前槽和两个镜像的状态快照
bool Ota_GetDeviceInfo(OtaDeviceInfo_t *info)
{
	BootSlotMetadata_t meta_a;
	BootSlotMetadata_t meta_b;
	
	if ( info == NULL)
		return false;
	
	//先将查询结果清零，元数据读取失败的槽只标记为空。
	memset(info, 0, sizeof(OtaDeviceInfo_t));
	
	info->current_slot =
        (uint32_t)App_GetCurrentSlot();
	
	if (BootMeta_Read(BOOT_SLOT_A, &meta_a))
	{
		info->slot_a_state =
				meta_a.state;

		info->slot_a_version =
				meta_a.version;

		info->slot_a_size =
				meta_a.firmware_size;

		info->slot_a_crc32 =
				meta_a.firmware_crc32;

		info->slot_a_boot_attempt =
				meta_a.boot_attempt;
	}
	else
	{
		info->slot_a_state =
				SLOT_STATE_EMPTY;
	}
	
	//B 槽独立读取，A 槽元数据失效时仍可报告 B 槽。
	if (BootMeta_Read(BOOT_SLOT_B, &meta_b))
	{
		info->slot_b_state =
				meta_b.state;

		info->slot_b_version =
				meta_b.version;

		info->slot_b_size =
				meta_b.firmware_size;

		info->slot_b_crc32 =
				meta_b.firmware_crc32;

		info->slot_b_boot_attempt =
				meta_b.boot_attempt;
	}
	else
	{
		info->slot_b_state =
				SLOT_STATE_EMPTY;
	}

	return true;
}

//将更新命令分派给对应实现
bool Ota_HandleFrame(uint8_t type,
                     const uint8_t *payload,
                     uint16_t length)
{
	//将写入类命令分发给对应操作，其他命令交由调用方判断。
	switch (type)
	{
	case OTA_CMD_BEGIN:
		return Ota_HandleBegin(
				payload,
				length);

	case OTA_CMD_DATA:
		return Ota_HandleData(
				payload,
				length);

	case OTA_CMD_END:
		return Ota_HandleEnd(
				payload,
				length);

	case OTA_CMD_ABORT:
		return Ota_HandleAbort(
				payload,
				length);
	default:
		return false;
	}
}


//计算 TYPE 到 PAYLOAD 最后一个字节的 CRC16。
uint16_t Ota_CRC16_Calculate(const uint8_t *data, uint16_t length)
{
    uint16_t crc = 0xFFFFU;
    uint16_t i;
    uint8_t bit;

    //逐字节从高位推进 CRC，生成多项式与上位机一致。
    for (i = 0U; i < length; i++)
    {
        crc ^= ((uint16_t)data[i] << 8U);
        for (bit = 0U; bit < 8U; bit++)
        {
            if ((crc & 0x8000U) != 0U)
                crc = (uint16_t)((crc << 1U) ^ 0x1021U);
            else
                crc <<= 1U;
        }
    }
    return crc;
}

//执行已通过长度与 CRC 校验的命令，只有执行成功才推进会话序号。
static bool Ota_DispatchCommand(uint8_t type, uint16_t seq,
                                const uint8_t *payload, uint16_t payload_length,
                                OtaResponseType_t *response_out)
{
    //设备查询独立于升级会话，使用序号零并返回两槽信息。
    if (type == OTA_CMD_QUERY_INFO)
    {
        if (seq != 0U || payload_length != 0U)
            return false;
        if (response_out != NULL)
            *response_out = OTA_RESPONSE_INFO;
        return true;
    }

    //BEGIN 单独从序号零开始，成功后再接收第一包 DATA。
    if (type == OTA_CMD_BEGIN)
    {
        if (seq != 0U || !Ota_HandleFrame(type, payload, payload_length))
            return false;
        s_seq_active = true;
        s_expected_seq = 1U;
        return true;
    }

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
    return true;
}

//检查帧头、长度和 CRC，返回请求处理结果
bool Ota_ParseFrame(const uint8_t *frame, uint16_t frame_length,
                    uint16_t *seq_out, OtaResponseType_t *response_out)
{
    uint16_t seq;
    uint16_t payload_length;
    uint32_t expected_length;
    uint16_t received_crc;
    uint16_t calculated_crc;

    //固定头尚未通过检查时，调用方用 0xFFFF 识别未知序号。
    if (response_out != NULL)
        *response_out = OTA_RESPONSE_ACK;
    if (seq_out != NULL)
        *seq_out = 0xFFFFU;
    if (frame == NULL || frame_length < OTA_FRAME_MIN_SIZE)
        return false;
    if (frame[0] != OTA_FRAME_SOF_0 || frame[1] != OTA_FRAME_SOF_1)
        return false;

    //先交付可识别的请求序号，再检查长度，以便调用方回复对应的 NACK。
    seq = Ota_ReadU16LE(&frame[3]);
    if (seq_out != NULL)
        *seq_out = seq;
    payload_length = Ota_ReadU16LE(&frame[5]);
    if (payload_length > OTA_FRAME_MAX_PAYLOAD_SIZE)
        return false;
    expected_length = OTA_FRAME_HEADER_SIZE + payload_length + OTA_FRAME_CRC_SIZE;
    if (frame_length != expected_length)
        return false;

    //长度已足以访问帧尾，CRC 不包含同步字和末尾的 CRC 字段。
    received_crc = Ota_ReadU16LE(&frame[OTA_FRAME_HEADER_SIZE + payload_length]);
    calculated_crc = Ota_CRC16_Calculate(&frame[2], (uint16_t)(5U + payload_length));
    if (received_crc != calculated_crc)
        return false;

    //帧格式完整后，交给会话层决定是否允许执行命令。
    return Ota_DispatchCommand(frame[2], seq, &frame[OTA_FRAME_HEADER_SIZE],
                               payload_length, response_out);
}
