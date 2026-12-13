#include "boot_crc.h"

//计算 Flash 指定区域的镜像 CRC32
uint32_t Boot_CRC32_Calculate(uint32_t address,
                              uint32_t size)
{
	uint32_t crc, i, bit;
	
	volatile const uint8_t *data;
	
	//从全一初值开始，按 Flash 原始字节顺序计算镜像 CRC32。
	crc = 0xFFFFFFFFU;
	
	data = (volatile const uint8_t*)address;
	
	for( i = 0u;i < size;i++)
	{
		crc ^= data[i];
		//每字节按低位优先推进八次，末尾统一取反。
		for(bit = 0u;bit < 8u;bit++)
		{
			if ( (crc & 1u) != 0u)
			{
				crc = (crc >> 1u) ^ 0xEDB88320U;
			}else{
				crc >>= 1u;
			}
		}
	}
	return crc ^ 0xFFFFFFFFU;
}

//验证镜像 CRC32 是否与元数据一致
bool Boot_CRC32_Verify(uint32_t address,
                       uint32_t size,
                       uint32_t expected_crc) 
{
	uint32_t actual_crc;
	
	//使用元数据给出的镜像长度计算，再与发布时的 CRC32 比对。
	actual_crc = Boot_CRC32_Calculate(
							 address, size);
	return (actual_crc == expected_crc);
}
