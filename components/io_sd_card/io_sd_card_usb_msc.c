/** @file io_sd_card_usb_msc.c @brief 实现 SD 卡 USB MSC 模式及卡所有权切换。 */
//------------------------------------说明------------------------------------
// SD卡 U盘模式 (USB MSC) 驱动实现
// - 通过 esp_tinyusb ^3.0 把 SD 卡暴露为 USB 大容量存储设备。
// - 持有者切换: 进入时 io_sd_card_set_owner(MSC) 让出卡, 退出时交还 APP。
// - 卡通过 io_sd_card_acquire_card 在驱动层初始化 (不挂 FATFS), 因此
//   exFAT/NTFS 等 FATFS 无法挂载的大容量卡也能作为 U盘使用 (USB 暴露的是
//   原始块设备, 文件系统由电脑端解析)。
// - 根据 io_sd_card_cfg_t.mode 自动分流:
//     IO_SD_CARD_MODE_SDMMC -> tinyusb_msc_new_storage_sdmmc()
//     IO_SD_CARD_MODE_SDSPI -> tinyusb_msc_new_storage_blockdev() (需 IDF >= 6.0.4)
// - 通过 Kconfig CONFIG_TINYUSB_MSC_ENABLED 开关控制是否编译

//------------------------------------引用------------------------------------
#include "io_sd_card_usb_msc.h"
#include "io_sd_card.h"
#include "io_sd_card_priv.h"

#ifdef CONFIG_TINYUSB_MSC_ENABLED
#include "tinyusb_msc.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "sdmmc_cmd.h"
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 4)
#include "esp_blockdev.h"
#endif
#endif // CONFIG_TINYUSB_MSC_ENABLED

//------------------------------------宏定义------------------------------------
#define TAG "sd_card_usb_msc"

//------------------------------------结构体------------------------------------
#ifdef CONFIG_TINYUSB_MSC_ENABLED
// 模块内部状态
typedef struct
{
    bool running;                        // U盘模式是否运行中 (卡是否已暴露给 USB 主机)
    tinyusb_msc_storage_handle_t handle; // MSC 存储实例句柄
    sdmmc_card_t *card;                  // MSC 持有的卡 (由 acquire_card 获取)
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 4)
    esp_blockdev_handle_t blockdev; // SPI 槽用的 blockdev 句柄
#endif
} msc_self_t;
#endif // CONFIG_TINYUSB_MSC_ENABLED

//------------------------------------全局变量------------------------------------
#ifdef CONFIG_TINYUSB_MSC_ENABLED
static msc_self_t s_msc = {0};
#endif

//------------------------------------函数------------------------------------

#ifdef CONFIG_TINYUSB_MSC_ENABLED

// 公共: 填充 FATFS 配置
// 注: auto_mount_off=1 时 tinyusb 不会把卡重挂到 APP, 此配置仅用于安全兜底
//     (do_not_format 防止 tinyusb 在无法识别文件系统时格式化用户卡)。
static void fill_fatfs_config(tinyusb_msc_fatfs_config_t *dst,
                              const io_sd_card_cfg_t *src_cfg)
{
    dst->base_path = (char *)src_cfg->mount_point;
    dst->config = src_cfg->fs;
    dst->do_not_format = !src_cfg->fs.format_if_mount_failed;
}

// 公共: 创建 SDMMC 槽的 MSC 存储实例
// card: [in] 驱动层已初始化的 sdmmc_card_t 句柄
// cfg: [in] io_sd_card 配置
static esp_err_t create_sdmmc_storage(sdmmc_card_t *card, const io_sd_card_cfg_t *cfg)
{
    tinyusb_msc_storage_config_t st_cfg = {0};
    st_cfg.medium.card = card;
    fill_fatfs_config(&st_cfg.fat_fs, cfg);
    st_cfg.mount_point = TINYUSB_MSC_STORAGE_MOUNT_USB;
    return tinyusb_msc_new_storage_sdmmc(&st_cfg, &s_msc.handle);
}

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 4)
// 公共: 创建 SPI 槽的 MSC 存储实例 (通过 esp_blockdev)
// card: [in] 驱动层已初始化的 sdmmc_card_t 句柄 (SPI 模式下也是此类型)
// cfg: [in] io_sd_card 配置
static esp_err_t create_spi_storage(sdmmc_card_t *card, const io_sd_card_cfg_t *cfg)
{
    // 将已初始化的 sdmmc_card_t 包装为 blockdev
    esp_err_t ret = sdmmc_get_blockdev(card, &s_msc.blockdev);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "wrap blockdev fail: %s", esp_err_to_name(ret));
        return ret;
    }

    tinyusb_msc_storage_config_t st_cfg = {0};
    st_cfg.medium.blockdev = s_msc.blockdev;
    fill_fatfs_config(&st_cfg.fat_fs, cfg);
    st_cfg.mount_point = TINYUSB_MSC_STORAGE_MOUNT_USB;

    ret = tinyusb_msc_new_storage_blockdev(&st_cfg, &s_msc.handle);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "new_storage_blockdev fail: %s", esp_err_to_name(ret));
        s_msc.blockdev->ops->release(s_msc.blockdev);
        s_msc.blockdev = NULL;
    }
    return ret;
}
#endif // ESP_IDF_VERSION >= 6.0.4

#endif // CONFIG_TINYUSB_MSC_ENABLED

// 启动 U盘模式
esp_err_t sd_card_usb_msc_start(void)
{
#ifdef CONFIG_TINYUSB_MSC_ENABLED
    if (s_msc.running)
    {
        return ESP_OK;
    }
    // 前置: 必须有且仅有一张卡 (不要求 FATFS 已挂载, exFAT/NTFS 大卡同样可用)
    if (io_sd_card_is_multi_card() || !io_sd_card_is_inserted())
    {
        ESP_LOGE(TAG, "start fail: no card / multi card");
        return ESP_ERR_INVALID_STATE;
    }

    // 1) 让出卡给 MSC: 若内部 FATFS 已挂载则卸载, 并声明 MSC 持有
    //    (监听任务据此不再自动挂载)
    esp_err_t ret = io_sd_card_set_owner(IO_SD_CARD_OWNER_MSC);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "set_owner(MSC) fail: %s", esp_err_to_name(ret));
        return ret;
    }

    // 2) 安装 USB 设备驱动 (USB PHY + 任务), 让设备在 USB 总线上枚举
    tinyusb_config_t tusb_cfg = TINYUSB_DEFAULT_CONFIG();
    ret = tinyusb_driver_install(&tusb_cfg);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "tinyusb_driver_install fail: %s", esp_err_to_name(ret));
        goto err_owner;
    }

    // 3) 安装 MSC 类驱动
    tinyusb_msc_driver_config_t drv_cfg = {0};
    drv_cfg.user_flags.auto_mount_off = 1; // 卡由 io_sd_card 持有, 禁止 tinyusb 自动重挂到 APP
    ret = tinyusb_msc_install_driver(&drv_cfg);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "msc_install_driver fail: %s", esp_err_to_name(ret));
        goto err_tusb;
    }

    // 4) 驱动层初始化一张新卡 (不挂 FATFS), 供 MSC 使用
    sdmmc_card_t *card = NULL;
    ret = io_sd_card_acquire_card(&card);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "acquire_card fail: %s", esp_err_to_name(ret));
        goto err_msc;
    }

    // 5) 根据 mode 分流创建存储实例 (映射为 LUN)
    const io_sd_card_cfg_t *cfg = io_sd_card_get_cfg();
    if (cfg && cfg->mode == IO_SD_CARD_MODE_SDSPI)
    {
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 4)
        ret = create_spi_storage(card, cfg);
#else
        ESP_LOGE(TAG, "SDSPI mode requires IDF >= 6.0.4 for blockdev support");
        ret = ESP_ERR_NOT_SUPPORTED;
#endif
    }
    else
    {
        ret = create_sdmmc_storage(card, cfg);
    }

    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "create storage fail: %s", esp_err_to_name(ret));
        io_sd_card_release_card(card);
        goto err_msc;
    }

    s_msc.card = card;
    s_msc.running = true;
    ESP_LOGI(TAG, "usb msc start ok: %s (mode=%d)", cfg ? cfg->mount_point : "?", cfg ? cfg->mode : -1);
    return ESP_OK;

err_msc:
    tinyusb_msc_uninstall_driver();
err_tusb:
    tinyusb_driver_uninstall();
err_owner:
    // 交还卡给内部应用 (监听任务会重新挂载 FATFS)
    io_sd_card_set_owner(IO_SD_CARD_OWNER_APP);
    return ret;

#else
    ESP_LOGE(TAG, "usb msc not enabled (CONFIG_TINYUSB_MSC_ENABLED=n)");
    return ESP_ERR_NOT_SUPPORTED;
#endif // CONFIG_TINYUSB_MSC_ENABLED
}

// 停止 U盘模式
esp_err_t sd_card_usb_msc_stop(void)
{
#ifdef CONFIG_TINYUSB_MSC_ENABLED
    if (!s_msc.running)
    {
        return ESP_OK;
    }

    // 1) 删除 MSC 存储实例 (移除 LUN, 内部不释放卡, 卡仍归 io_sd_card)
    if (s_msc.handle)
    {
        tinyusb_msc_delete_storage(s_msc.handle);
        s_msc.handle = NULL;
    }

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 4)
    // 2) 释放 blockdev 包装 (仅 SPI 槽使用)
    if (s_msc.blockdev)
    {
        s_msc.blockdev->ops->release(s_msc.blockdev);
        s_msc.blockdev = NULL;
    }
#endif

    // 3) 卸载 MSC 类驱动
    tinyusb_msc_uninstall_driver();

    // 4) 卸载 TinyUSB 设备驱动 (停止任务 + 释放 USB PHY)
    tinyusb_driver_uninstall();

    // 5) 释放卡 (宿主 deinit + free)
    if (s_msc.card)
    {
        io_sd_card_release_card(s_msc.card);
        s_msc.card = NULL;
    }

    s_msc.running = false;

    // 6) 交还卡给内部应用, 监听任务会重新挂载 FATFS
    io_sd_card_set_owner(IO_SD_CARD_OWNER_APP);
    ESP_LOGI(TAG, "usb msc stop, card returned to app");
    return ESP_OK;
#else
    return ESP_OK;
#endif // CONFIG_TINYUSB_MSC_ENABLED
}

// 当前是否处于 U盘模式
bool sd_card_usb_msc_is_running(void)
{
#ifdef CONFIG_TINYUSB_MSC_ENABLED
    return s_msc.running;
#else
    return false;
#endif
}
