#include "ota_uart.h"

#include "ota_receiver.h"
#include "ota_protocol.h"
#include "bsp_usart.h"

#define OTA_INFO_FRAME_SIZE \
    (OTA_FRAME_HEADER_SIZE + \
     OTA_INFO_PAYLOAD_SIZE + \
     OTA_FRAME_CRC_SIZE)

static uint8_t s_ota_tx_frame[OTA_INFO_FRAME_SIZE];
		 
static UartId_t s_ota_uart_id = uart_typec;

//按线协议编码一个 32 位字段
static void OtaUart_WriteU32LE(
    uint8_t *data,
    uint32_t value)
{
    //按线协议的小端顺序写入，避免依赖结构体布局。
    data[0] = (uint8_t)(value & 0xFFU);
    data[1] = (uint8_t)((value >> 8U) & 0xFFU);
    data[2] = (uint8_t)((value >> 16U) & 0xFFU);
    data[3] = (uint8_t)((value >> 24U) & 0xFFU);
}

//发送不带载荷的应答帧
static bool OtaUart_SendResponse(uint8_t type,
                                 uint16_t seq)
{
	uint8_t frame[OTA_FRAME_MIN_SIZE];
	uint16_t crc;	
	
	frame[0] = OTA_FRAME_SOF_0;
	frame[1] = OTA_FRAME_SOF_1;
	
	frame[2] = type;
	
	frame[3] = (uint8_t)(seq & 0xffu);
	frame[4] = (uint8_t)((seq >> 8u) & 0xffu);
	
	//ACK 和 NACK 都没有载荷，CRC 只覆盖类型、序号和零长度。
	frame[5] = 0u;
	frame[6] = 0u;
	
	crc = Ota_CRC16_Calculate(
        &frame[2],
        5U);
	
	frame[7] = (uint8_t)(crc & 0xFFU);
  frame[8] = (uint8_t)((crc >> 8U) & 0xFFU);
	
	if (BSP_UART_Transmit_IT(
            s_ota_uart_id,
            frame,
            sizeof(frame)) != HAL_OK)
		return false;
						
    return true;
}



//选择 OTA 使用的串口
bool OtaUart_SetPort(OtaUartPort_t port)
{
    UartId_t new_id;

    //先将对外端口映射到 BSP 通道，重复选择当前端口时保持半帧状态。
    switch (port)
    {
    case OTA_UART_TYPEC:
        new_id = uart_typec;
        break;

    case OTA_UART_BLE:
        new_id = uart_ble;
        break;

    default:
        return false;
    }

    if (new_id == s_ota_uart_id)
    {
        return true;
    }

    s_ota_uart_id = new_id;

    /*
     * 丢弃这个通道之前残留的数据。
     */
    BSP_UART_FlushRx(
        s_ota_uart_id);

    /*
     * 丢弃之前接了一半的OTA帧。
     */
    OtaReceiver_Init();

    return true;
}

//读取当前 OTA 端口
OtaUartPort_t OtaUart_GetPort(void)
{
    //对外返回 OTA 端口枚举，隐藏 BSP 的串口编号。
    if (s_ota_uart_id == uart_ble)
    {
        return OTA_UART_BLE;
    }

    return OTA_UART_TYPEC;
}

//初始化当前串口的 OTA 接收状态
bool OtaUart_Init(void)
{
	//接收器从等待帧头开始工作。
	OtaReceiver_Init();

	return true;
}

//应答已执行的请求
bool OtaUart_SendAck(uint16_t seq)
{
	//将确认响应关联到请求帧序号。
	return OtaUart_SendResponse(
			OTA_RSP_ACK,
			seq);
}

//应答已识别但执行失败的请求
bool OtaUart_SendNack(uint16_t seq)
{
	//将失败响应关联到请求帧序号。
	return OtaUart_SendResponse(
			OTA_RSP_NACK,
			seq);
}

//编码并发送当前设备的双槽信息
bool OtaUart_SendInfo(uint16_t seq)
{
    OtaDeviceInfo_t info;
    uint8_t *payload;
    uint16_t crc;
	
	//信息帧使用模块静态缓冲区，发送忙时不能覆盖。
	if ( BSP_UART_GetTxStatus(s_ota_uart_id) == HAL_BUSY)
		return false;
	
	if (!Ota_GetDeviceInfo(&info))
		return false;
	
	s_ota_tx_frame[0] = OTA_FRAME_SOF_0;
	s_ota_tx_frame[1] = OTA_FRAME_SOF_1;

	s_ota_tx_frame[2] = OTA_RSP_INFO;

	s_ota_tx_frame[3] =
			(uint8_t)(seq & 0xFFU);

	s_ota_tx_frame[4] =
			(uint8_t)((seq >> 8U) & 0xFFU);

	s_ota_tx_frame[5] =
			(uint8_t)(OTA_INFO_PAYLOAD_SIZE & 0xFFU);

	s_ota_tx_frame[6] =
			(uint8_t)((OTA_INFO_PAYLOAD_SIZE >> 8U) & 0xFFU);	
	
	//按上位机约定的顺序编码当前槽、A 槽信息和 B 槽信息。
	payload =
			&s_ota_tx_frame[OTA_FRAME_HEADER_SIZE];
			
	OtaUart_WriteU32LE(
			&payload[0],
			info.current_slot);

	OtaUart_WriteU32LE(
			&payload[4],
			info.slot_a_state);

	OtaUart_WriteU32LE(
			&payload[8],
			info.slot_a_version);

	OtaUart_WriteU32LE(
			&payload[12],
			info.slot_a_size);

	OtaUart_WriteU32LE(
			&payload[16],
			info.slot_a_crc32);

	OtaUart_WriteU32LE(
			&payload[20],
			info.slot_a_boot_attempt);


	OtaUart_WriteU32LE(
			&payload[24],
			info.slot_b_state);

	OtaUart_WriteU32LE(
			&payload[28],
			info.slot_b_version);

	OtaUart_WriteU32LE(
			&payload[32],
			info.slot_b_size);

	OtaUart_WriteU32LE(
			&payload[36],
			info.slot_b_crc32);

	OtaUart_WriteU32LE(
			&payload[40],
			info.slot_b_boot_attempt);	
			
	//校验范围从类型起，覆盖整个 INFO 载荷。
	crc =
			Ota_CRC16_Calculate(
					&s_ota_tx_frame[2],
					(uint16_t)(
							5U +
							OTA_INFO_PAYLOAD_SIZE));	
	
	s_ota_tx_frame[
        OTA_FRAME_HEADER_SIZE +
        OTA_INFO_PAYLOAD_SIZE] =
            (uint8_t)(crc & 0xFFU);

	s_ota_tx_frame[
			OTA_FRAME_HEADER_SIZE +
			OTA_INFO_PAYLOAD_SIZE +
			1U] =
					(uint8_t)((crc >> 8U) & 0xFFU);
					
	if (BSP_UART_Transmit_IT(
            s_ota_uart_id,
            s_ota_tx_frame,
            OTA_INFO_FRAME_SIZE) != HAL_OK)
		return false;
	
	return true;
}

//将当前串口收到的字节交给组帧器并回复请求
void OtaUart_Process(void)
{
	uint8_t byte;
	uint16_t seq;
	OtaRxResult_t result;
	OtaResponseType_t response;

	//读空当前串口接收队列，组帧器决定何时已有完整请求。
	while (BSP_UART_ReadByte(
					 s_ota_uart_id,
					 &byte))
	{
		seq = 0xFFFFU;
		
		
	  result = 
				OtaReceiver_InputByte(byte, 
															&seq, 
															&response);

		//根据协议分发 ACK 或 INFO，只有能识别序号的错误帧才回应 NACK。
		if (result == OTA_RX_RESULT_OK)
		{
				if (response == OTA_RESPONSE_ACK)
					OtaUart_SendAck(seq);
				else if (response == OTA_RESPONSE_INFO)
					OtaUart_SendInfo(seq);
		}
		else if (result == OTA_RX_RESULT_ERROR)
		{
				if (seq != 0xFFFFU)
				{
						OtaUart_SendNack(seq);
				}
		}		
	}
}


