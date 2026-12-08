/** @file io_sd_card.h @brief SD/TF 卡总线、卡槽、FATFS 及卡所有权管理接口。 */
#ifndef _IO_SD_CARD_H_
#define _IO_SD_CARD_H_

//------------------------------------说明------------------------------------
// esp32 sd卡驱动 (双卡槽分时复用)
// - 两张卡 (SD 槽 / TF 槽) 共用同一组 sdmmc / sdspi 数据线, 仅 CD(插入检测) 引脚不同。
// - TF 槽额外带 WP(写保护) 引脚; 两个槽的 CD/WP 引脚均可配置为 -1 (未使用)。
// - 同一时间只允许 1 张卡挂载使用; 检测到 2 张卡同时插入时, 驱动暂停一切挂载/读写,
//   直到仅剩 1 张卡时才恢复挂载。
// - 句柄改为组件内部持有, 外部不再接收/传递 io_sd_card_handle_t, 全部通过无参 API 访问。
// - 挂载点固定, 上层 (file_server 等) 通过 io_sd_card_get_mount_point() 获取。
//
// 使用方法:
//   1. 填充 io_sd_card_cfg_t (含两个槽的 CD/WP 引脚)
//   2. io_sd_card_init(&cfg)                 // 初始化总线 + 内部创建双槽控制结构
//   3. io_sd_card_listen_start()             // 启动监听任务 (自动挂载/卸载/切换)
//   4. ... 使用 POSIX 文件接口访问挂载点 ...
//   5. io_sd_card_listen_stop() / io_sd_card_deinit()

//------------------------------------引用------------------------------------
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "driver/sdmmc_host.h"
#include "driver/sdspi_host.h"
#include "io_sd_card_listen.h"

//------------------------------------宏定义------------------------------------
// 挂载点最大长度
#define IO_SD_CARD_MAX_MOUNT_POINT_LEN (32)

//------------------------------------枚举------------------------------------
// 通信模式
typedef enum
{
    IO_SD_CARD_MODE_SDSPI = 0, // sdspi模式 (1位)
    IO_SD_CARD_MODE_SDMMC,     // sdmmc模式 (1位/4位, 由 slot.sdmmc.width 决定)
    IO_SD_CARD_MODE_MAX,
} io_sd_card_mode_e;

// 卡槽编号
typedef enum
{
    IO_SD_SLOT_SD = 0, // SD 槽 (无 WP)
    IO_SD_SLOT_TF,     // TF 槽 (带 WP)
    IO_SD_SLOT_DOUBLE, // 双槽
    IO_SD_SLOT_MAX = IO_SD_SLOT_DOUBLE,
} io_sd_slot_e;

// 卡持有者 (同一时间只能有一个持有者占用卡)
typedef enum
{
    IO_SD_CARD_OWNER_NONE = 0, // 无 (未持有卡)
    IO_SD_CARD_OWNER_APP,      // 内部应用 (FATFS 挂载, file_server 等使用)
    IO_SD_CARD_OWNER_MSC,      // USB MSC (U盘模式, 卡句柄让给 esp_tinyusb)
    IO_SD_CARD_OWNER_MAX,
} io_sd_card_owner_e;

//------------------------------------结构体------------------------------------
// 单槽引脚配置 (CD/WP)
typedef struct
{
    int gpio_cd; // 插入检测引脚 (=GPIO_NUM_NC, 表示该槽未用/无法检测)
    int gpio_wp; // 写保护引脚 (=GPIO_NUM_NC, 表示无写保护)
} io_sd_slot_pins_t;

// 配置 (两个槽共用同一组数据线, 仅 CD/WP 不同)
typedef struct
{
    char mount_point[IO_SD_CARD_MAX_MOUNT_POINT_LEN]; // 挂载点 (文件服务器通过该前缀访问文件)
    io_sd_card_mode_e mode;                           // 通信模式
    sdmmc_host_t host;                                // 主机配置 (SDSPI_HOST_DEFAULT / SDMMC_HOST_DEFAULT)
    union
    {
        sdmmc_slot_config_t sdmmc;   // SDMMC 槽配置 (引脚/位宽/内部上拉, 直接配置 gpio_cd / gpio_wp 为 GPIO_NUM_NC, 使用 io_sd_slot_pins_t)
        sdspi_device_config_t sdspi; // SDSPI 设备配置 (host_id/gpio_cs, 直接配置 gpio_cd / gpio_wp 为 GPIO_NUM_NC, 使用 io_sd_slot_pins_t)
    } slot;
    spi_bus_config_t spi_bus;               // SPI 总线配置 (仅 SDSPI 模式使用)
    esp_vfs_fat_mount_config_t fs;          // 文件系统挂载配置 (max_files / format_if_mount_failed 等)
    io_sd_slot_e use_type;                  // 使用的卡槽类型
    io_sd_slot_pins_t pins[IO_SD_SLOT_MAX]; // 两个槽的 CD/WP 引脚
    io_sd_card_listen_cfg_t listen;         // 监听
} io_sd_card_cfg_t;

//------------------------------------全局变量------------------------------------

//------------------------------------默认配置------------------------------------
// SDSPI模式默认配置 (1位, 使用板级 SD_PIN_* / SD_SPI_HOST_ID)
#define IO_SD_CARD_SDSPI_CFG_DEFAULT()                \
    {                                                 \
        .mount_point = "/sd",                         \
        .mode = IO_SD_CARD_MODE_SDSPI,                \
        .host = SDSPI_HOST_DEFAULT(),                 \
        .slot.sdspi = {                               \
            .host_id = SPI3_HOST,                     \
            .gpio_cs = 5,                             \
            .gpio_cd = GPIO_NUM_NC,                   \
            .gpio_wp = GPIO_NUM_NC,                   \
            .gpio_int = GPIO_NUM_NC,                  \
            .gpio_wp_polarity = SDSPI_IO_ACTIVE_LOW,  \
            .duty_cycle_pos = 0,                      \
        },                                            \
        .spi_bus = {                                  \
            .mosi_io_num = 23,                        \
            .miso_io_num = 19,                        \
            .sclk_io_num = 18,                        \
            .quadwp_io_num = GPIO_NUM_NC,             \
            .quadhd_io_num = GPIO_NUM_NC,             \
            .max_transfer_sz = 4000,                  \
        },                                            \
        .fs = {                                       \
            .format_if_mount_failed = false,          \
            .max_files = CONFIG_IO_SD_CARD_MAX_FILES, \
            .allocation_unit_size = 0,                \
        },                                            \
        .use_type = IO_SD_SLOT_SD,                    \
        .pins[IO_SD_SLOT_SD] = {                      \
            .gpio_cd = 14,                            \
            .gpio_wp = GPIO_NUM_NC,                   \
        },                                            \
        .pins[IO_SD_SLOT_TF] = {                      \
            .gpio_cd = 48,                            \
            .gpio_wp = 47,                            \
        },                                            \
        .listen = {                                   \
            .priority = 3,                            \
        },                                            \
    }

// SDMMC 1位 模式默认配置 (CLK/CMD/D0, 使用板级 SD_PIN_*)
#define IO_SD_CARD_SDMMC_1_BIT_CFG_DEFAULT() {    \
    .mount_point = "/sd",                         \
    .mode = IO_SD_CARD_MODE_SDMMC,                \
    .host = SDMMC_HOST_DEFAULT(),                 \
    .slot.sdmmc = {                               \
        .clk = 39,                                \
        .cmd = 38,                                \
        .d0 = 40,                                 \
        .width = 1,                               \
        .flags = SDMMC_SLOT_FLAG_INTERNAL_PULLUP, \
        .gpio_cd = GPIO_NUM_NC,                   \
        .gpio_wp = GPIO_NUM_NC,                   \
    },                                            \
    .fs = {                                       \
        .format_if_mount_failed = false,          \
        .max_files = CONFIG_IO_SD_CARD_MAX_FILES, \
        .allocation_unit_size = 0,                \
    },                                            \
    .use_type = IO_SD_SLOT_SD,                    \
    .pins[IO_SD_SLOT_SD] = {                      \
        .gpio_cd = GPIO_NUM_NC,                   \
        .gpio_wp = GPIO_NUM_NC,                   \
    },                                            \
    .pins[IO_SD_SLOT_TF] = {                      \
        .gpio_cd = GPIO_NUM_NC,                   \
        .gpio_wp = GPIO_NUM_NC,                   \
    },                                            \
    .listen = {                                   \
        .priority = 3,                            \
    },                                            \
}

// SDMMC 4位 模式默认配置 (CLK/CMD/D0~D3, 使用板级 SD_PIN_*)
#define IO_SD_CARD_SDMMC_4_BIT_CFG_DEFAULT() {    \
    .mount_point = "/sd",                         \
    .mode = IO_SD_CARD_MODE_SDMMC,                \
    .host = SDMMC_HOST_DEFAULT(),                 \
    .slot.sdmmc = {                               \
        .clk = 39,                                \
        .cmd = 38,                                \
        .d0 = 9,                                  \
        .d1 = 10,                                 \
        .d2 = 11,                                 \
        .d3 = 12,                                 \
        .width = 4,                               \
        .flags = SDMMC_SLOT_FLAG_INTERNAL_PULLUP, \
        .gpio_cd = GPIO_NUM_NC,                   \
        .gpio_wp = GPIO_NUM_NC,                   \
    },                                            \
    .fs = {                                       \
        .format_if_mount_failed = false,          \
        .max_files = CONFIG_IO_SD_CARD_MAX_FILES, \
        .allocation_unit_size = 0,                \
    },                                            \
    .use_type = IO_SD_SLOT_SD,                    \
    .pins[IO_SD_SLOT_SD] = {                      \
        .gpio_cd = GPIO_NUM_NC,                   \
        .gpio_wp = GPIO_NUM_NC,                   \
    },                                            \
    .pins[IO_SD_SLOT_TF] = {                      \
        .gpio_cd = GPIO_NUM_NC,                   \
        .gpio_wp = GPIO_NUM_NC,                   \
    },                                            \
    .listen = {                                   \
        .priority = 3,                            \
    },                                            \
}

//------------------------------------函数------------------------------------
// 初始化 (配置通信总线, 内部创建双槽控制结构; 不挂载文件系统)
// cfg: [in] 配置 (含两槽 CD/WP 引脚)
// return: =ESP_OK, 执行成功
extern esp_err_t io_sd_card_init(const io_sd_card_cfg_t *cfg);

// 反初始化 (需先停止监听并卸载)
// return: =ESP_OK, 执行成功
extern esp_err_t io_sd_card_deinit(void);

// 挂载当前唯一插入的卡 (内部自动选择卡槽)
// return: =ESP_OK, 执行成功; =ESP_ERR_INVALID_STATE, 多张卡同时插入或无卡
extern esp_err_t io_sd_card_mount(void);

// 卸载当前已挂载的卡
// return: =ESP_OK, 执行成功
extern esp_err_t io_sd_card_unmount(void);

// 是否已挂载 (有任意一张卡挂载)
// return: =true, 已挂载
extern bool io_sd_card_is_mounted(void);

// 获取挂载点
// return: 挂载点字串; =NULL, 未初始化
extern const char *io_sd_card_get_mount_point(void);

// 获取总/剩余空间
// p_total_bytes: [out] 文件系统总空间
// p_free_bytes: [out] 剩余空间
// return: =ESP_OK, 执行成功
extern esp_err_t io_sd_card_get_space(uint64_t *p_total_bytes, uint64_t *p_free_bytes);

// 是否有卡 (任一槽位检测到插入)
// return: =true, 至少有 1 张卡插入
extern bool io_sd_card_is_inserted(void);

// 当前插入的卡数量 (用于判断是否多卡冲突)
// return: =0/1/2, 插入的卡槽数量
extern uint8_t io_sd_card_inserted_count(void);

// 当前是否为多卡冲突状态 (2 张卡同时插入, 应暂停一切操作)
// return: =true, 多卡冲突
extern bool io_sd_card_is_multi_card(void);

// 当前挂载的是哪个槽 (未挂载返回 -1)
// return: =io_sd_slot_e, 当前挂载槽; =-1, 未挂载
extern int io_sd_card_current_slot(void);

// 是否写保护 (已挂载的卡所在槽配置了 WP 且 WP 有效)
// return: =true, 写保护
extern bool io_sd_card_is_write_protected(void);

// 槽位是否有卡 (通过该槽 CD 引脚; CD 未配置时恒返回 true)
// slot: [in] 槽位
// return: =true, 该槽有卡 (CD 低电平有效)
extern bool io_sd_slot_is_inserted(io_sd_slot_e slot);

// 槽位是否写保护 (通过该槽 WP 引脚; WP 未配置时恒返回 false)
// slot: [in] 槽位
// return: =true, 该槽写保护
extern bool io_sd_slot_is_write_protected(io_sd_slot_e slot);

// 获取内部配置 (供监听任务回读优先级等, 不对外暴露句柄)
// return: 配置指针; =NULL, 未初始化
extern const io_sd_card_cfg_t *io_sd_card_get_cfg(void);

// 获取当前已挂载卡的 sdmmc_card_t 句柄 (供 MSC 等外部模块使用)
// return: card 句柄; =NULL, 未挂载
extern sdmmc_card_t *io_sd_card_get_card(void);

// 获取当前卡持有者
// return: =io_sd_card_owner_e, 当前持有者
extern io_sd_card_owner_e io_sd_card_get_owner(void);

// 切换卡持有者 (内部处理 FATFS 挂载/卸载转换)
// owner: [in] 目标持有者
// - 切换到 MSC/NONE: 若内部 FATFS 已挂载, 先卸载 (释放宿主 + 卡)
// - 切换到 APP: 仅更新标志, 由监听任务重新挂载 FATFS
// return: =ESP_OK, 执行成功
extern esp_err_t io_sd_card_set_owner(io_sd_card_owner_e owner);

// 获取一张驱动层已初始化的卡 (不挂载 FATFS), 供外部持有者 (如 MSC) 使用
// out_card: [out] 卡句柄 (需用 io_sd_card_release_card 释放)
// return: =ESP_OK, 执行成功; =ESP_ERR_INVALID_STATE, 内部 FATFS 仍挂载 (需先 set_owner(MSC))
extern esp_err_t io_sd_card_acquire_card(sdmmc_card_t **out_card);

// 释放由 io_sd_card_acquire_card 获取的卡 (释放宿主 + 卡)
// card: [in] 卡句柄
// return: =ESP_OK, 执行成功
extern esp_err_t io_sd_card_release_card(sdmmc_card_t *card);

#endif //_IO_SD_CARD_H_
