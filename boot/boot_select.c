#include "boot_select.h"


//在两个候选镜像中选择启动槽
BootSlot_t Boot_SelectSlot(bool slot_a_valid,
                           uint32_t slot_a_version,
                           bool slot_b_valid,
                           uint32_t slot_b_version)
{
    //单槽可启动时无需比较版本；两槽都无效则留在 Bootloader。
    if (!slot_a_valid)
        return slot_b_valid ? BOOT_SLOT_B : BOOT_SLOT_NONE;
    if (!slot_b_valid)
        return BOOT_SLOT_A;

    //两个镜像均可启动时选择较新版本，同版本优先 A。
    return slot_a_version >= slot_b_version ? BOOT_SLOT_A : BOOT_SLOT_B;
}

//判断元数据状态是否可参与启动选择
bool Boot_IsStateBootable(uint32_t state)
{
    //已确认镜像和等待试启动的镜像可参与选槽。
    return state == (uint32_t)SLOT_STATE_CONFIRMED ||
           state == (uint32_t)SLOT_STATE_PENDING;
}
