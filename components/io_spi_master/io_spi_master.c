/** @file io_spi_master.c @brief 实现 SPI 主机/设备管理、队列及轮询传输。 */
//------------------------------------说明------------------------------------
// esp32 spi master 驱动 (可独立导入组件)
// 主机 (spi2/spi3) 初始化、从机添加/删除、队列/轮询传输、D/C 引脚控制
//
// 注意事项:
// - spi1 不可用, 仅支持 SPI2_HOST / SPI3_HOST
// - 主机初始化幂等: 总线已被其他驱动初始化时复用
// - 发送/接收缓冲区需为 DMA 可访问内存

//------------------------------------引用------------------------------------
#include "io_spi_master.h"

#include <stdlib.h>
#include <string.h>
#include <stddef.h>

#include "esp_log.h"
#include "driver/gpio.h"

#include "freertos/FreeRTOS.h"

//------------------------------------宏定义------------------------------------
#ifndef MAX
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#endif
#ifndef MIN
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#endif
#define io_spi_container_of(ptr, type, member) ((type *)((char *)(ptr) - offsetof(type, member)))

//------------------------------------全局变量------------------------------------
// 组件标记
static const char *TAG = "io_spi";
// 运行参数
static io_spi_master_param_t self = {0};

//------------------------------------声明------------------------------------
#define get_host_handle(dev) (self.host[(dev)->host_id])                                                 // 控制句柄
#define max_trans_bytes(dev) (dev->trans_byte_max)                                                       // 最大传输数据量
#define pool_free_idx(dev) (get_host_handle(dev)->pool_free_idx)                                         // 空闲位置
#define pool_item_handle(dev, idx) (io_spi_trans_descriptor_t *)&(get_host_handle(dev)->trans_pool[idx]) // 自定义传输描述符句柄
#define esp_trans_to_io_trans(spi_trans) io_spi_container_of((const spi_transaction_t *)(spi_trans), io_spi_trans_descriptor_t, base)

//------------------------------------函数------------------------------------
// 主机初始化 (幂等; 若总线已被其他驱动初始化则复用, 避免与其他驱动冲突)
esp_err_t io_spi_master_host_init(spi_host_device_t host_id, int sclk_pin, int miso_pin, int mosi_pin)
{
    if (self.host[host_id])
    {
        ESP_LOGI(TAG, "SPI%d_HOST already init", host_id + 1);
        return ESP_OK;
    }

    ESP_LOGI(TAG, "SPI%d_HOST init", host_id + 1);
    io_spi_host_param_t *p_host = calloc(1, sizeof(io_spi_host_param_t));
    if (!p_host)
    {
        return ESP_ERR_NO_MEM;
    }
    self.host[host_id] = p_host;

    // 配置
    spi_bus_config_t bus_cfg = {0};
    bus_cfg.sclk_io_num = sclk_pin;
    bus_cfg.miso_io_num = miso_pin;
    bus_cfg.mosi_io_num = mosi_pin;
    bus_cfg.quadwp_io_num = -1;
    bus_cfg.quadhd_io_num = -1;
    bus_cfg.max_transfer_sz = IO_SPI_MASTER_TRANS_BYTE_MAX; // 最大传输数据量byte
    esp_err_t err = spi_bus_initialize(host_id, &bus_cfg, SPI_DMA_CH_AUTO);
    if (err == ESP_ERR_INVALID_STATE)
    {
        // 总线已被其他驱动初始化, io_spi_master 仅在其上添加设备
        ESP_LOGW(TAG, "SPI%d_HOST already initialized by other driver, reuse", host_id + 1);
    }
    else if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "SPI%d_HOST init fail (%s)", host_id + 1, esp_err_to_name(err));
        self.host[host_id] = NULL;
        free(p_host);
        return err;
    }
    p_host->pool_free_idx = 0;
    return ESP_OK;
}

// 传输前回调 (用于处理 D/C 引脚)
// spi_trans: [in] 传输事务
static void pre_trans_handle(spi_transaction_t *spi_trans)
{
    io_spi_dev_handle_t dev = (io_spi_dev_handle_t)(spi_trans->user);
    io_spi_trans_descriptor_t *io_trans = esp_trans_to_io_trans(spi_trans);
    // D/C引脚电平
    if (dev->dc_pin >= 0)
    {
        gpio_set_level(dev->dc_pin, io_trans->custom.dc_pin_level);
    }
}

// 传输结束时的回调
// spi_trans: [in] 传输事务
// 注意: 队列传输 (dma) 时, 本回调在中断上下文执行; 轮询传输时在任务上下文执行。
//       因此 dma_done_cb 必须使用 isr 安全的操作。
static void post_trans_handle(spi_transaction_t *spi_trans)
{
    io_spi_dev_handle_t dev = (io_spi_dev_handle_t)(spi_trans->user);
    io_spi_trans_descriptor_t *io_trans = esp_trans_to_io_trans(spi_trans);
    // 队列传输 最后一包 回调
    if (io_trans->custom.trans_done_cb_en && dev->dma_done_cb.func)
    {
        dev->dma_done_cb.func(dev, dev->dma_done_cb.udata);
    }
}

// 添加从机
io_spi_dev_handle_t io_spi_master_add_slave(const io_spi_dev_cfg_t *p_cfg)
{
    // 申请 (必须初始化为0)
    io_spi_dev_handle_t dev = calloc(1, sizeof(io_spi_dev_param_t));
    if (!dev)
    {
        return NULL;
    }

    // 内部配置
    dev->cs_pin = p_cfg->cs_pin;
    dev->dc_pin = p_cfg->dc_pin;
    dev->flags.dc_cmd_level = p_cfg->flags.dc_cmd_level;
    dev->flags.dc_data_level = p_cfg->flags.dc_data_level;
    dev->host_id = p_cfg->host_id;

    // 主机需已初始化
    if (!get_host_handle(dev))
    {
        ESP_LOGE(TAG, "SPI%d_HOST not init", dev->host_id + 1);
        free(dev);
        return NULL;
    }
    ESP_LOGI(TAG, "add to SPI%d_HOST", dev->host_id + 1);

    // 设备接口配置
    spi_device_interface_config_t hal_cfg = {
        .flags = SPI_DEVICE_HALFDUPLEX,              // 先发送数据，再接收数据，而不是同时进行
        .clock_speed_hz = p_cfg->clock_speed_hz,     // Clock
        .mode = p_cfg->mode,                         // SPI mode
        .spics_io_num = p_cfg->cs_pin,               // CS pin
        .queue_size = IO_SPI_SLAVE_QUEUE_SIZE,       // 队列深度
        .pre_cb = pre_trans_handle,                  // 传输开始前的回调 (用于处理 D/C 数据/命令 线)
        .post_cb = post_trans_handle,                // 传输结束时的回调
        .cs_ena_pretrans = p_cfg->cs_ena_pretrans,   // CS 建立时间
        .cs_ena_posttrans = p_cfg->cs_ena_posttrans, // CS 保持时间
    };
    esp_err_t err = spi_bus_add_device(p_cfg->host_id, &hal_cfg, &(dev->spi));
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "add device fail (%s)", esp_err_to_name(err));
        free(dev);
        return NULL;
    }

    size_t max_trans_bytes = 0;
    err = spi_bus_get_max_transaction_len((spi_host_device_t)(p_cfg->host_id), &max_trans_bytes);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "get max trans len fail (%s)", esp_err_to_name(err));
        spi_bus_remove_device(dev->spi);
        free(dev);
        return NULL;
    }
    ESP_LOGI(TAG, "dev max trans %.2f kb", (float)max_trans_bytes / 1024.0f);
    dev->trans_byte_max = MIN(max_trans_bytes, IO_SPI_MASTER_TRANS_BYTE_MAX);

    return dev;
}

// 删除从机
void io_spi_master_remove_slave(io_spi_dev_handle_t dev)
{
    if (dev)
    {
        // 移除
        if (dev->spi)
        {
            spi_bus_remove_device(dev->spi);
            dev->spi = NULL;
        }
        // 释放
        free(dev);
    }
}

// 注册 dma 传输完成回调
void io_spi_master_set_dma_done_cb(io_spi_dev_handle_t dev, io_spi_master_cb_func_t cb, void *udata)
{
    dev->dma_done_cb.func = cb;
    dev->dma_done_cb.udata = udata;
}

// 等待传输完成
// dev: [in] 设备句柄
// return: =ESP_OK, 执行成功
static esp_err_t wait_trans_done(io_spi_dev_handle_t dev)
{
    ESP_LOGD(TAG, "wait trans (cnt %d)", pool_free_idx(dev));
    esp_err_t ret;
    spi_transaction_t *spi_trans = NULL;
    uint8_t used_max = pool_free_idx(dev);
    for (uint8_t i = 0; i < used_max; i++)
    {
        ret = spi_device_get_trans_result(dev->spi, &spi_trans, portMAX_DELAY);
        if (ret != ESP_OK)
        {
            ESP_LOGE(TAG, "recycle spi transactions failed (%s)", esp_err_to_name(ret));
            return ret;
        }
        pool_free_idx(dev)--;
    }
    ESP_LOGD(TAG, "wait done pass");
    pool_free_idx(dev) = 0;
    return ESP_OK;
}

// 获取空闲的传输事务描述符
// dev: [in] 设备句柄
// wait_done_first: [in] =true, 先等待已排队事务完成
// return: 空闲传输事务描述符; =NULL, 无可用
static io_spi_trans_descriptor_t *get_free_trans_from_pool(io_spi_dev_handle_t dev, bool wait_done_first)
{
    esp_err_t ret;
    spi_transaction_t *spi_trans = NULL;
    io_spi_trans_descriptor_t *io_trans = NULL;
    // 等待全部事务完成
    if (wait_done_first)
    {
        ret = wait_trans_done(dev);
        if (ret != ESP_OK)
        {
            return NULL;
        }
    }
    // 取用空闲
    if (pool_free_idx(dev) < IO_SPI_MASTER_TRANS_POOL_CNT)
    {
        io_trans = pool_item_handle(dev, pool_free_idx(dev));
    }
    // 已用完, 回收一个
    else
    {
        ret = spi_device_get_trans_result(dev->spi, &spi_trans, portMAX_DELAY);
        if (ret != ESP_OK)
        {
            ESP_LOGE(TAG, "recycle spi transactions failed when full (%s)", esp_err_to_name(ret));
            return NULL;
        }
        io_trans = esp_trans_to_io_trans(spi_trans);
        pool_free_idx(dev)--;
    }
    // 重置
    memset(io_trans, 0, sizeof(io_spi_trans_descriptor_t));
    return io_trans;
}

// 发送数据
// dev: [in] SPI设备句柄
// data: [in] 要发送的数据
// data_size: [in] 数据长度
// flag: [in] 标记 (io_spi_flag_bitmap_e)
// return: =ESP_OK, 执行成功; 其他, 失败
static esp_err_t send_data(io_spi_dev_handle_t dev, const uint8_t *data, uint32_t data_size, uint8_t flag)
{
    ESP_LOGD(TAG, "send size %lu flag %x", (unsigned long)data_size, flag);
    esp_err_t ret;
    uint32_t chunk_size;
    io_spi_trans_descriptor_t *io_trans = NULL;
    // 解析标记
    const bool is_cmd = io_spi_flag_is_cmd(flag);
    const bool keep_cs_after_trans = io_spi_flag_is_keep_cs(flag);
    bool wait_done_before_trans = io_spi_flag_is_wait_done(flag);
    const bool use_queue_trans = io_spi_flag_is_use_queue(flag);
    // 发送
    while (data_size > 0)
    {
        // 传输事务描述
        io_trans = get_free_trans_from_pool(dev, wait_done_before_trans);
        if (!io_trans)
        {
            return ESP_FAIL;
        }
        wait_done_before_trans = false;
        // 分包
        chunk_size = data_size;
        if (chunk_size > max_trans_bytes(dev)) // 限制在总线支持的最大值内
        {
            chunk_size = max_trans_bytes(dev);
            io_trans->base.flags |= SPI_TRANS_CS_KEEP_ACTIVE;
        }
        else if (keep_cs_after_trans) // 还有后续操作, 传输完成后保持片选有效
        {
            io_trans->base.flags |= SPI_TRANS_CS_KEEP_ACTIVE;
        }
        else // 无后续操作, 最后一包, 标记回调
        {
            io_trans->base.flags &= ~SPI_TRANS_CS_KEEP_ACTIVE; // 完成后释放片选
            if (use_queue_trans)
            {
                io_trans->custom.trans_done_cb_en = true; // 单次完成 (最后一包)
            }
        }
        ESP_LOGD(TAG, "chunk_size %lu", (unsigned long)chunk_size);
        // 标记
        io_trans->custom.dc_pin_level = is_cmd ? dev->flags.dc_cmd_level : dev->flags.dc_data_level; // dc引脚电平
        // 配置
        io_trans->base.user = dev;                                        // 控制句柄
        io_trans->base.tx_buffer = data;                                  // 发送缓冲区
        io_trans->base.length = chunk_size * IO_SPI_SLAVE_DATA_BITSWIDTH; // 长度
        // 发送
        if (use_queue_trans) // 队列 (不等待完成)
        {
            ret = spi_device_queue_trans(dev->spi, &(io_trans->base), portMAX_DELAY);
            pool_free_idx(dev)++; // 传输事务描述
        }
        else // 轮询 (等待完成)
        {
            ret = spi_device_polling_transmit(dev->spi, &(io_trans->base));
        }
        if (ret != ESP_OK) // 结果处理
        {
            ESP_LOGE(TAG, "send failed (%s) (use queue %d)", esp_err_to_name(ret), use_queue_trans);
            return ret;
        }
        // 下一分包
        data = (const uint8_t *)data + chunk_size;
        data_size -= chunk_size;
        ESP_LOGD(TAG, "remain %lu", (unsigned long)data_size);
    }
    ESP_LOGD(TAG, "send done");
    return ESP_OK;
}

// 发送数据
esp_err_t io_spi_send(io_spi_dev_handle_t dev, const uint8_t *cmd, uint32_t cmd_size, const uint8_t *data, uint32_t data_size, bool is_large_data)
{
    ESP_LOGD(TAG, "send cmd %lu data %lu", (unsigned long)cmd_size, (unsigned long)data_size);
    esp_err_t result = ESP_FAIL;
    uint8_t flag;
    // 占用总线
    esp_err_t ret = spi_device_acquire_bus(dev->spi, portMAX_DELAY);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "acquire spi bus failed (%s)", esp_err_to_name(ret));
        return ESP_FAIL;
    }
    bool is_cmd_valid = (cmd && cmd_size) ? true : false;
    bool is_data_valid = (data && data_size) ? true : false;
    // 命令
    if (is_cmd_valid)
    {
        flag = IO_SPI_FLAG_CMD                                          // 命令
               | IO_SPI_FLAG_WAIT_DONE_BEFORE_TRANS                     // 等待
               | (is_data_valid ? IO_SPI_FLAG_KEEP_CS_AFTER_TRANS : 0); // cs
        ret = send_data(dev, cmd, cmd_size, flag);
        if (ret != ESP_OK)
        {
            goto FUNC_END;
        }
    }
    // 数据
    if (is_data_valid)
    {
        flag = IO_SPI_FLAG_DATA                                          // 数据
               | (is_cmd_valid ? 0 : IO_SPI_FLAG_WAIT_DONE_BEFORE_TRANS) // 等待
               | (is_large_data ? IO_SPI_FLAG_USE_QUEUE_TRANS : 0);      // 队列
        ret = send_data(dev, data, data_size, flag);
        if (ret != ESP_OK)
        {
            goto FUNC_END;
        }
    }
    // 结果处理
    result = ESP_OK;
FUNC_END:
    // 释放总线
    spi_device_release_bus(dev->spi);
    return result;
}

// 接收数据
// dev: [in] SPI设备句柄
// data: [out] 接收到的数据
// data_size: [in] 要接收的数据长度
// return: =ESP_OK, 执行成功; 其他, 失败
static esp_err_t recv_data(io_spi_dev_handle_t dev, uint8_t *data, uint32_t data_size)
{
    ESP_LOGD(TAG, "recv data (need %lu)", (unsigned long)data_size);

    // 传输事务描述
    bool wait_done = true;
    io_spi_trans_descriptor_t *io_trans = get_free_trans_from_pool(dev, wait_done);
    if (!io_trans)
    {
        return ESP_FAIL;
    }

    // 配置
    io_trans->base.user = dev;                                         // 控制句柄
    io_trans->base.tx_buffer = NULL;                                   // 发送缓冲区
    io_trans->base.length = 0;                                         // 发送长度 (bits)
    io_trans->base.rx_buffer = data;                                   // 接收缓冲区
    io_trans->base.rxlength = data_size * IO_SPI_SLAVE_DATA_BITSWIDTH; // 接收长度 (bits)
    io_trans->base.flags &= ~SPI_TRANS_CS_KEEP_ACTIVE;                 // 传输完成后释放片选

    // 标记
    io_trans->custom.dc_pin_level = dev->flags.dc_data_level; // dc引脚输出电平

    // 轮询发送
    esp_err_t ret = spi_device_polling_transmit(dev->spi, &(io_trans->base));
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "recv data failed (%s)", esp_err_to_name(ret));
        return ret;
    }
    ESP_LOGD(TAG, "recv data done");
    return ESP_OK;
}

// 接收数据
esp_err_t io_spi_recv(io_spi_dev_handle_t dev, const uint8_t *cmd, uint32_t cmd_size, uint8_t *data, uint32_t data_size)
{
    ESP_LOGD(TAG, "recv cmd %lu data %lu", (unsigned long)cmd_size, (unsigned long)data_size);
    esp_err_t result = ESP_FAIL;
    // 占用总线
    esp_err_t ret = spi_device_acquire_bus(dev->spi, portMAX_DELAY);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "acquire spi bus failed (%s)", esp_err_to_name(ret));
        return ESP_FAIL;
    }
    bool is_cmd_valid = (cmd && cmd_size) ? true : false;
    bool is_data_valid = (data && data_size) ? true : false;
    // 命令
    if (is_cmd_valid)
    {
        uint8_t flag = IO_SPI_FLAG_CMD                                          // 命令
                       | IO_SPI_FLAG_WAIT_DONE_BEFORE_TRANS                     // 等待
                       | (is_data_valid ? IO_SPI_FLAG_KEEP_CS_AFTER_TRANS : 0); // cs
        ret = send_data(dev, cmd, cmd_size, flag);
        if (ret != ESP_OK)
        {
            goto FUNC_END;
        }
    }
    // 数据
    if (is_data_valid)
    {
        ret = recv_data(dev, data, data_size);
        if (ret != ESP_OK)
        {
            ESP_LOGE(TAG, "recv data failed");
            goto FUNC_END;
        }
    }
    // 结果处理
    result = ESP_OK;
FUNC_END:
    // 释放总线
    spi_device_release_bus(dev->spi);
    return result;
}

// 等待所有已排队传输完成 (并触发最后一包的完成回调)
esp_err_t io_spi_wait_done(io_spi_dev_handle_t dev)
{
    return wait_trans_done(dev);
}
