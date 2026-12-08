/** @file io_sd_card.c @brief 实现 SD 总线初始化、双槽卡检测和 FATFS 管理。 */
//------------------------------------说明------------------------------------
// esp32 sd卡驱动 (双卡槽分时复用 + 持有者切换)
// - 内部持有双槽控制结构 (s_self), 外部不再拿到句柄。
// - 同一时间只挂载 1 张卡; 两张卡同时插入时进入冲突态, 暂停一切挂载/读写。
// - TF 槽带 WP, 写保护状态供上层 (file_server) 拦截写操作。
// - 持有者模型: 卡同一时间只属于一个持有者
//     OWNER_APP -> FATFS 挂载, file_server 等内部业务使用
//     OWNER_MSC -> USB MSC (U盘模式), 卡句柄让给 esp_tinyusb
//   切换通过 io_sd_card_set_owner + acquire_card / release_card 完成。
//
// 注意事项:
// - exFAT 通过修改 IDF 框架开启：`components/fatfs/src/ffconf.h` 中 `FF_FS_EXFAT=1`。
//   - ⚠️ 升级/重装 ESP-IDF 后需重新修改此文件。
// - 中文文件名：`CONFIG_FATFS_CODEPAGE_936=y`（GBK）。

//------------------------------------引用------------------------------------
#include "io_sd_card.h"
#include "io_sd_card_priv.h"
#include "driver/spi_master.h" // spi_bus_initialize / spi_bus_free / SPI_DMA_CH_AUTO
#include "freertos/semphr.h"   // 互斥锁

//------------------------------------宏定义------------------------------------

//------------------------------------结构体------------------------------------
// 单槽运行态
typedef struct
{
    sdmmc_card_t *card; // 卡句柄 (已挂载时有效)
    bool mounted;       // 该槽是否已挂载
} slot_runtime_t;

// 组件内部状态 (单例)
typedef struct
{
    io_sd_card_cfg_t cfg;                // 配置
    slot_runtime_t slot[IO_SD_SLOT_MAX]; // 两槽运行态
    int8_t active_slot;                  // 当前挂载的槽 (= -1, 未挂载)
    io_sd_card_owner_e owner;            // 当前卡持有者
    bool inited;                         // 是否已初始化
    SemaphoreHandle_t mutex;             // 保护 mount/unmount/owner 切换的互斥锁
} self_t;

//------------------------------------全局变量------------------------------------
// 组件标记
static const char *TAG = "io_sd_card";

// 组件单例 (内部持有, 外部不感知)
static self_t s_self;

//------------------------------------声明------------------------------------
static esp_err_t slot_mount(io_sd_slot_e slot);
static esp_err_t slot_unmount(io_sd_slot_e slot);
static void host_deinit(const sdmmc_host_t *host);
static esp_err_t card_init_driver(sdmmc_card_t **out_card);
static esp_err_t card_deinit_driver(sdmmc_card_t *card);

//------------------------------------函数------------------------------------
// 初始化 (配置通信总线, 内部创建双槽控制结构; 不挂载文件系统)
esp_err_t io_sd_card_init(const io_sd_card_cfg_t *cfg)
{
    ESP_LOGI(TAG, "init");

    if (!cfg || (cfg->mode >= IO_SD_CARD_MODE_MAX) || (cfg->mount_point[0] == '\0'))
    {
        ESP_LOGE(TAG, "invalid cfg");
        return ESP_ERR_INVALID_ARG;
    }
    if (s_self.inited)
    {
        ESP_LOGW(TAG, "already inited");
        return ESP_ERR_INVALID_STATE;
    }

    // SDSPI 模式: 初始化 SPI 总线 (SDMMC 模式无需额外初始化)
    if (cfg->mode == IO_SD_CARD_MODE_SDSPI)
    {
        if (cfg->slot.sdspi.host_id >= SPI_HOST_MAX)
        {
            ESP_LOGE(TAG, "spi host invalid");
            return ESP_ERR_INVALID_ARG;
        }
        esp_err_t ret = spi_bus_initialize(cfg->slot.sdspi.host_id, &cfg->spi_bus, SPI_DMA_CH_AUTO);
        if (ret != ESP_OK)
        {
            ESP_LOGE(TAG, "spi_bus_initialize fail: %s", esp_err_to_name(ret));
            return ret;
        }
    }

    // 内部持有配置
    memset(&s_self, 0, sizeof(s_self));
    memcpy(&s_self.cfg, cfg, sizeof(io_sd_card_cfg_t));
    s_self.active_slot = -1;
    s_self.owner = IO_SD_CARD_OWNER_APP;

    // 互斥锁 (递归: set_owner 内部会调用 slot_unmount, 与公共接口共用同一把锁)
    s_self.mutex = xSemaphoreCreateRecursiveMutex();
    if (!s_self.mutex)
    {
        ESP_LOGE(TAG, "create mutex fail");
        if (cfg->mode == IO_SD_CARD_MODE_SDSPI)
        {
            spi_bus_free(cfg->slot.sdspi.host_id);
        }
        return ESP_ERR_NO_MEM;
    }

    s_self.inited = true;
    ESP_LOGI(TAG, "sd cd=%d, tf cd=%d, tf wp=%d",
             cfg->pins[IO_SD_SLOT_SD].gpio_cd, cfg->pins[IO_SD_SLOT_TF].gpio_cd,
             cfg->pins[IO_SD_SLOT_TF].gpio_wp);
    return ESP_OK;
}

// 反初始化
esp_err_t io_sd_card_deinit(void)
{
    if (!s_self.inited)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_self.active_slot >= 0)
    {
        ESP_LOGE(TAG, "still mounted, unmount first");
        return ESP_ERR_INVALID_STATE;
    }
    // SDSPI 模式: 释放 SPI 总线
    if (s_self.cfg.mode == IO_SD_CARD_MODE_SDSPI)
    {
        spi_bus_free(s_self.cfg.slot.sdspi.host_id);
    }
    if (s_self.mutex)
    {
        vSemaphoreDelete(s_self.mutex);
        s_self.mutex = NULL;
    }
    s_self.inited = false;
    return ESP_OK;
}

// 挂载指定槽 (内部, 调用方需持有锁)
// slot: [in] 目标槽
// return: =ESP_OK, 执行成功
static esp_err_t slot_mount(io_sd_slot_e slot)
{
    if (slot >= IO_SD_SLOT_MAX)
    {
        return ESP_ERR_INVALID_ARG;
    }
    slot_runtime_t *rt = &s_self.slot[slot];
    if (rt->mounted)
    {
        return ESP_OK;
    }

    sdmmc_card_t *card = NULL;
    esp_err_t ret = ESP_FAIL;
    const io_sd_card_cfg_t *cfg = &s_self.cfg;

    if (cfg->mode == IO_SD_CARD_MODE_SDSPI)
    {
        ESP_LOGI(TAG, "mount slot=%d mode=sdspi", slot);
        ret = esp_vfs_fat_sdspi_mount(cfg->mount_point, &cfg->host, &cfg->slot.sdspi, &cfg->fs, &card);
    }
    else
    {
        ESP_LOGI(TAG, "mount slot=%d mode=sdmmc (%d-bit)", slot, cfg->slot.sdmmc.width);
        ret = esp_vfs_fat_sdmmc_mount(cfg->mount_point, &cfg->host, &cfg->slot.sdmmc, &cfg->fs, &card);
    }
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "mount %s fail: %s", cfg->mount_point, esp_err_to_name(ret));
        return ret;
    }

    rt->card = card;
    rt->mounted = true;
    s_self.active_slot = slot;

    // 打印卡信息
    sdmmc_card_print_info(stdout, card);

    uint64_t total_bytes = 0;
    uint64_t free_bytes = 0;
    if (io_sd_card_get_space(&total_bytes, &free_bytes) == ESP_OK)
    {
        ESP_LOGI(TAG, "%s mount ok: total=%.2fGB free=%.2fGB", cfg->mount_point, BYTE_TO_GB(total_bytes), BYTE_TO_GB(free_bytes));
    }
    return ESP_OK;
}

// 卸载指定槽 (内部, 调用方需持有锁)
// slot: [in] 目标槽
// return: =ESP_OK, 执行成功
static esp_err_t slot_unmount(io_sd_slot_e slot)
{
    if (slot >= IO_SD_SLOT_MAX)
    {
        return ESP_ERR_INVALID_ARG;
    }
    slot_runtime_t *rt = &s_self.slot[slot];
    if (!rt->mounted)
    {
        return ESP_OK;
    }

    // 注意: IDF v6.x 的 esp_vfs_fat_sdcard_unmount 内部已
    //   - 反注册 FATFS + 释放宿主 (call_host_deinit)
    //   - free(card)
    // 因此这里不得再手动 deinit 宿主, 也不得在调用后再使用 card。
    esp_err_t ret = esp_vfs_fat_sdcard_unmount(s_self.cfg.mount_point, rt->card);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "unmount slot=%d fail: %s", slot, esp_err_to_name(ret));
        return ret;
    }

    rt->card = NULL;
    rt->mounted = false;
    if (s_self.active_slot == slot)
    {
        s_self.active_slot = -1;
    }
    return ESP_OK;
}

// 挂载当前唯一插入的卡 (内部自动选择卡槽)
esp_err_t io_sd_card_mount(void)
{
    if (!s_self.inited)
    {
        return ESP_ERR_INVALID_STATE;
    }
    if (xSemaphoreTakeRecursive(s_self.mutex, portMAX_DELAY) != pdTRUE)
    {
        return ESP_ERR_TIMEOUT;
    }

    // MSC 持有期间禁止内部挂载
    if (s_self.owner == IO_SD_CARD_OWNER_MSC)
    {
        xSemaphoreGiveRecursive(s_self.mutex);
        ESP_LOGW(TAG, "mount skip: card owned by MSC");
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t ret = ESP_OK;
    if (s_self.active_slot < 0)
    {
        if (io_sd_card_is_multi_card())
        {
            ESP_LOGW(TAG, "multi card inserted, skip mount");
            ret = ESP_ERR_INVALID_STATE;
        }
        else
        {
            ret = ESP_ERR_INVALID_STATE;
            for (int s = 0; s < IO_SD_SLOT_MAX; s++)
            {
                if (io_sd_slot_is_inserted((io_sd_slot_e)s))
                {
                    ret = slot_mount((io_sd_slot_e)s);
                    break;
                }
            }
        }
    }

    xSemaphoreGiveRecursive(s_self.mutex);
    return ret;
}

// 卸载当前已挂载的卡
esp_err_t io_sd_card_unmount(void)
{
    if (!s_self.inited)
    {
        return ESP_ERR_INVALID_STATE;
    }
    if (xSemaphoreTakeRecursive(s_self.mutex, portMAX_DELAY) != pdTRUE)
    {
        return ESP_ERR_TIMEOUT;
    }

    esp_err_t ret = ESP_OK;
    if (s_self.active_slot >= 0)
    {
        ret = slot_unmount((io_sd_slot_e)s_self.active_slot);
    }

    xSemaphoreGiveRecursive(s_self.mutex);
    return ret;
}

// 是否已挂载
bool io_sd_card_is_mounted(void)
{
    return s_self.inited && (s_self.active_slot >= 0);
}

// 获取挂载点
const char *io_sd_card_get_mount_point(void)
{
    return s_self.inited ? s_self.cfg.mount_point : NULL;
}

// 获取总/剩余空间
esp_err_t io_sd_card_get_space(uint64_t *p_total_bytes, uint64_t *p_free_bytes)
{
    if (!s_self.inited || (s_self.active_slot < 0) || !p_total_bytes || !p_free_bytes)
    {
        return ESP_ERR_INVALID_ARG;
    }
    return esp_vfs_fat_info(s_self.cfg.mount_point, p_total_bytes, p_free_bytes);
}

// 当前是否有卡 (任一槽插入)
bool io_sd_card_is_inserted(void)
{
    return io_sd_card_inserted_count() > 0;
}

// 当前插入的卡数量
uint8_t io_sd_card_inserted_count(void)
{
    uint8_t cnt = 0;
    for (int s = 0; s < IO_SD_SLOT_MAX; s++)
    {
        if (io_sd_slot_is_inserted((io_sd_slot_e)s))
        {
            cnt++;
        }
    }
    return cnt;
}

// 当前是否多卡冲突
bool io_sd_card_is_multi_card(void)
{
    return io_sd_card_inserted_count() >= 2;
}

// 当前挂载的槽
int io_sd_card_current_slot(void)
{
    return s_self.active_slot;
}

// 当前是否写保护
bool io_sd_card_is_write_protected(void)
{
    if (!s_self.inited || s_self.active_slot < 0)
    {
        return false;
    }
    return io_sd_slot_is_write_protected((io_sd_slot_e)s_self.active_slot);
}

// 槽位是否有卡 (CD 低电平有效; CD 未配置时恒返回 true)
bool io_sd_slot_is_inserted(io_sd_slot_e slot)
{
    if (slot >= IO_SD_SLOT_MAX)
    {
        return false;
    }
    if ((s_self.cfg.use_type != IO_SD_SLOT_DOUBLE) && (s_self.cfg.use_type != slot))
    {
        return false;
    }
    int pin = s_self.cfg.pins[slot].gpio_cd;
    if (pin == GPIO_NUM_NC)
    {
        return true;
    }
    int level = gpio_get_level(pin);
    ESP_LOGD(TAG, "slot=%d cd=%d level=%d", slot, pin, level);
    return level == 0; // CD 低电平有效
}

// 槽位是否写保护 (TF 槽 WP 高电平保护; WP 未配置时恒返回 false)
bool io_sd_slot_is_write_protected(io_sd_slot_e slot)
{
    if (slot >= IO_SD_SLOT_MAX)
    {
        return false;
    }
    if ((s_self.cfg.use_type != IO_SD_SLOT_DOUBLE) && (s_self.cfg.use_type != slot))
    {
        return false;
    }
    int pin = s_self.cfg.pins[slot].gpio_wp;
    if (pin == GPIO_NUM_NC)
    {
        return false;
    }
    int level = gpio_get_level(pin);
    ESP_LOGD(TAG, "slot=%d wp=%d level=%d", slot, pin, level);
    return level == 1; // 写保护有效电平: 高电平
}

// 获取内部配置 (供监听任务回读优先级等)
const io_sd_card_cfg_t *io_sd_card_get_cfg(void)
{
    return s_self.inited ? &s_self.cfg : NULL;
}

// 获取当前已挂载卡的 sdmmc_card_t 句柄 (仅内部 APP 模式有效)
sdmmc_card_t *io_sd_card_get_card(void)
{
    if (!s_self.inited || s_self.owner != IO_SD_CARD_OWNER_APP || s_self.active_slot < 0)
    {
        return NULL;
    }
    return s_self.slot[s_self.active_slot].card;
}

// 获取当前卡持有者
io_sd_card_owner_e io_sd_card_get_owner(void)
{
    return s_self.inited ? s_self.owner : IO_SD_CARD_OWNER_NONE;
}

// 切换卡持有者
esp_err_t io_sd_card_set_owner(io_sd_card_owner_e owner)
{
    if (!s_self.inited || (owner >= IO_SD_CARD_OWNER_MAX))
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (xSemaphoreTakeRecursive(s_self.mutex, portMAX_DELAY) != pdTRUE)
    {
        return ESP_ERR_TIMEOUT;
    }

    esp_err_t ret = ESP_OK;
    if (owner != s_self.owner)
    {
        // 离开内部 APP (FATFS) 模式时, 卸载文件系统 (释放宿主 + 卡)
        if ((s_self.owner == IO_SD_CARD_OWNER_APP) && (s_self.active_slot >= 0))
        {
            ret = slot_unmount((io_sd_slot_e)s_self.active_slot);
        }
        if (ret == ESP_OK)
        {
            s_self.owner = owner;
        }
    }

    xSemaphoreGiveRecursive(s_self.mutex);
    return ret;
}

// 释放宿主 (适配 SDMMC / SDSPI 两种 host 的 deinit 差异)
static void host_deinit(const sdmmc_host_t *host)
{
    if (!host)
    {
        return;
    }
    if (host->flags & SDMMC_HOST_FLAG_DEINIT_ARG)
    {
        host->deinit_p(host->slot);
    }
    else
    {
        host->deinit();
    }
}

// 驱动层初始化卡 (不挂 FATFS), 供外部持有者 (MSC) 使用 (内部, 调用方需持有锁)
static esp_err_t card_init_driver(sdmmc_card_t **out_card)
{
    const io_sd_card_cfg_t *cfg = &s_self.cfg;

    sdmmc_card_t *card = (sdmmc_card_t *)malloc(sizeof(sdmmc_card_t));
    if (!card)
    {
        return ESP_ERR_NO_MEM;
    }
    memset(card, 0, sizeof(sdmmc_card_t));

    sdmmc_host_t host = cfg->host; // 拷贝一份 (SDSPI 需回填 slot 为设备句柄)
    esp_err_t ret = ESP_FAIL;

    // 主机初始化 (SDMMC: sdmmc_host_init; SDSPI: sdspi_host_init)
    ret = host.init();
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "card_init host.init fail: %s", esp_err_to_name(ret));
        goto fail_free;
    }

    if (cfg->mode == IO_SD_CARD_MODE_SDSPI)
    {
        // SDSPI: 附加 SPI 设备, 得到设备句柄并回填 host.slot
        sdspi_dev_handle_t dev_handle = 0;
        ret = sdspi_host_init_device(&cfg->slot.sdspi, &dev_handle);
        if (ret != ESP_OK)
        {
            ESP_LOGE(TAG, "card_init sdspi_host_init_device fail: %s", esp_err_to_name(ret));
            goto fail_host;
        }
        host.slot = dev_handle;
    }
    else
    {
        // SDMMC: 初始化槽
        ret = sdmmc_host_init_slot(host.slot, &cfg->slot.sdmmc);
        if (ret != ESP_OK)
        {
            ESP_LOGE(TAG, "card_init sdmmc_host_init_slot fail: %s", esp_err_to_name(ret));
            goto fail_host;
        }
    }

    // 探测并初始化卡
    ret = sdmmc_card_init(&host, card);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "card_init sdmmc_card_init fail: %s", esp_err_to_name(ret));
        goto fail_host;
    }

    *out_card = card;
    return ESP_OK;

fail_host:
    host_deinit(&host);
fail_free:
    free(card);
    return ret;
}

// 驱动层释放卡 (内部, 调用方需持有锁)
static esp_err_t card_deinit_driver(sdmmc_card_t *card)
{
    if (!card)
    {
        return ESP_ERR_INVALID_ARG;
    }
    host_deinit(&card->host);
    free(card);
    return ESP_OK;
}

// 获取一张驱动层已初始化的卡 (供 MSC 使用)
esp_err_t io_sd_card_acquire_card(sdmmc_card_t **out_card)
{
    if (!out_card)
    {
        return ESP_ERR_INVALID_ARG;
    }
    *out_card = NULL;
    if (!s_self.inited)
    {
        return ESP_ERR_INVALID_STATE;
    }
    if (xSemaphoreTakeRecursive(s_self.mutex, portMAX_DELAY) != pdTRUE)
    {
        return ESP_ERR_TIMEOUT;
    }

    esp_err_t ret;
    if (s_self.active_slot >= 0)
    {
        // 内部 FATFS 仍挂载, 说明调用方未先 set_owner(MSC) 卸载
        ESP_LOGE(TAG, "acquire_card fail: FATFS still mounted, call set_owner(MSC) first");
        ret = ESP_ERR_INVALID_STATE;
    }
    else
    {
        ret = card_init_driver(out_card);
    }

    xSemaphoreGiveRecursive(s_self.mutex);
    return ret;
}

// 释放由 acquire_card 获取的卡
esp_err_t io_sd_card_release_card(sdmmc_card_t *card)
{
    if (!card)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_self.inited)
    {
        return ESP_ERR_INVALID_STATE;
    }
    if (xSemaphoreTakeRecursive(s_self.mutex, portMAX_DELAY) != pdTRUE)
    {
        return ESP_ERR_TIMEOUT;
    }

    esp_err_t ret = card_deinit_driver(card);

    xSemaphoreGiveRecursive(s_self.mutex);
    return ret;
}
