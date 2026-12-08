/** @file io_sd_card_usb_msc.h @brief 将 SD 卡切换为 USB 大容量存储设备的接口。 */
//------------------------------------说明------------------------------------
// SD卡 U盘模式 (USB MSC) 驱动
// - 通过 esp_tinyusb ^3.0 把已挂载的 SD 卡暴露为 USB 大容量存储设备
// - 根据 io_sd_card_cfg_t.mode 自动分流:
//     SDMMC 槽 -> tinyusb_msc_new_storage_sdmmc()
//     SDSPI 槽 -> tinyusb_msc_new_storage_blockdev() (需 IDF >= 6.0.4)
// - 进入此模式时, 内部 file_server 等业务必须停止访问 SD 卡
// - 通过 Kconfig CONFIG_TINYUSB_MSC_ENABLED 开关控制是否编译

//------------------------------------引用------------------------------------
#pragma once
#include "esp_err.h"
#include "stdbool.h"
#include "io_sd_card.h"

#ifdef __cplusplus
extern "C"
{
#endif

    //------------------------------------函数------------------------------------
    // 启动 U盘模式 (把当前已挂载的 SD 卡通过 USB 暴露为大容量存储设备)
    // 前置: 必须已挂载 1 张卡 (io_sd_card_is_mounted() == true)
    // 流程: 卸载 VFS FATFS -> 安装 MSC 驱动 -> 创建存储实例 (归属 USB 主机)
    // return: =ESP_OK, 启动成功; =ESP_ERR_NOT_SUPPORTED, Kconfig 未开启;
    //         =ESP_ERR_INVALID_STATE, 未挂载 / 已在 U盘模式
    extern esp_err_t sd_card_usb_msc_start(void);

    // 停止 U盘模式
    // 流程: 删除存储实例 -> 卸载 MSC 驱动 -> 重新挂载 VFS FATFS 给应用
    // return: =ESP_OK, 停止成功 (或未启动)
    extern esp_err_t sd_card_usb_msc_stop(void);

    // 当前是否处于 U盘模式
    // return: =true, U盘模式运行中
    extern bool sd_card_usb_msc_is_running(void);

#ifdef __cplusplus
}
#endif
