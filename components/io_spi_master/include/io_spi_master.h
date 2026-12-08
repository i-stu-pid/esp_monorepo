/** @file io_spi_master.h @brief SPI 主机/设备管理、事务发送和 DMA 回调接口。 */
#ifndef _IO_SPI_MASTER_H_
#define _IO_SPI_MASTER_H_

//------------------------------------说明------------------------------------
// esp32 spi master 驱动 (主机 + 从机), 可独立导入组件
// 支持多主机 (SPI2/SPI3) 动态初始化、从机添加/删除、队列与轮询传输、D/C 引脚控制
// 传输事务由内部池管理, 通过 io_spi_flag_bitmap_e 控制 命令/数据、片选保持 等行为
//
// 使用方法:
//   1. io_spi_master_host_init(SPI2_HOST, sclk, miso, mosi); // 初始化主机 (幂等)
//   2. dev = io_spi_master_add_slave(&cfg);                   // 添加从机
//   3. io_spi_send_cmd(dev, cmd, cmd_size);                   // 发命令
//   4. io_spi_send_data_use_polling(dev, data, size);         // 发数据 (轮询)
//   5. io_spi_wait_done(dev);                                 // 等待队列传输完成
//   6. io_spi_master_remove_slave(dev);                       // 删除从机
//
// 注意事项:
// - spi1 不可用, 仅支持 SPI2_HOST / SPI3_HOST
// - 主机初始化幂等: 若总线已被其他驱动初始化, 则复用该总线
// - 发送/接收缓冲区需为 DMA 可访问内存 (内部 RAM), 否则可能传输失败/数据损坏

//------------------------------------引用------------------------------------
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/spi_master.h"

//------------------------------------枚举------------------------------------
// 总线模式
typedef enum
{
    IO_SPI_CPOL_L = 0, // CPOL = 0, SCLK空闲时为低电平
    IO_SPI_CPOL_H = 2, // CPOL = 1, SCLK空闲时为高电平
    IO_SPI_CPHA_0 = 0, // CPHA = 0, 有效边沿为第1个
    IO_SPI_CPHA_1 = 1, // CPHA = 1, 有效边沿为第2个

    // 组合
    IO_SPI_MODE_0 = IO_SPI_CPOL_L | IO_SPI_CPHA_0, // CPOL = 0, CPHA = 0, mode = 0
    IO_SPI_MODE_1 = IO_SPI_CPOL_L | IO_SPI_CPHA_1, // CPOL = 0, CPHA = 1, mode = 1
    IO_SPI_MODE_2 = IO_SPI_CPOL_H | IO_SPI_CPHA_0, // CPOL = 1, CPHA = 0, mode = 2
    IO_SPI_MODE_3 = IO_SPI_CPOL_H | IO_SPI_CPHA_1, // CPOL = 1, CPHA = 1, mode = 3
} io_spi_slave_mode_t;

// 配置
typedef enum
{
    IO_SPI_MASTER_TRANS_BYTE_MAX = 1024 * 4, // 最大传输数据量byte
    IO_SPI_MASTER_TRANS_POOL_CNT = 10,       // 传输事务池大小
    IO_SPI_SLAVE_QUEUE_SIZE = 10,            // 一次能够处理的数据队列深度
    IO_SPI_SLAVE_DATA_BITSWIDTH = 8,         // 数据位宽
} io_spi_master_cfg_e;

// 标记
typedef enum
{
    IO_SPI_FLAG_CMD = 0,                         // 命令
    IO_SPI_FLAG_DATA = (1UL << 0),               // 数据
    IO_SPI_FLAG_KEEP_CS_AFTER_TRANS = (1UL << 1),// 传输完成后保持片选有效
    IO_SPI_FLAG_WAIT_DONE_BEFORE_TRANS = (1UL << 2), // 等待之前的传输完成
    IO_SPI_FLAG_USE_QUEUE_TRANS = (1UL << 3),    // 使用队列传输
} io_spi_master_flag_bitmap_e;
#define io_spi_flag_is_cmd(flag) (((flag) & IO_SPI_FLAG_DATA) == 0)
#define io_spi_flag_is_keep_cs(flag) (((flag) & IO_SPI_FLAG_KEEP_CS_AFTER_TRANS) != 0)
#define io_spi_flag_is_wait_done(flag) (((flag) & IO_SPI_FLAG_WAIT_DONE_BEFORE_TRANS) != 0)
#define io_spi_flag_is_use_queue(flag) (((flag) & IO_SPI_FLAG_USE_QUEUE_TRANS) != 0)

// 事件
typedef enum
{
    IO_SPI_EVENT_PRE_TRANS = 0, // 准备开始传输
    IO_SPI_EVENT_TRANS_DONE,    // 传输完成
    IO_SPI_EVENT_TOTAL,
} io_spi_master_event_e;

//------------------------------------结构体------------------------------------
// 自定义
typedef struct
{
    uint8_t trans_done_cb_en : 1; // 传输完成回调
    uint8_t dc_pin_level : 1;     // dc引脚输出电平
} io_spi_trans_custom_t;

// 传输事务描述符
typedef struct
{
    spi_transaction_t base;       // 事务指针
    io_spi_trans_custom_t custom; // 自定义
} io_spi_trans_descriptor_t;

// 主机控制参数
typedef struct
{
    int pool_free_idx;                                                  // 传输事务池索引
    io_spi_trans_descriptor_t trans_pool[IO_SPI_MASTER_TRANS_POOL_CNT]; // 传输事务池
} io_spi_host_param_t;
// 控制句柄
typedef io_spi_host_param_t *io_spi_host_handle_t;

// 运行参数
typedef struct
{
    io_spi_host_handle_t host[SPI_HOST_MAX]; // 控制句柄
} io_spi_master_param_t;

// 设备配置
typedef struct
{
    spi_host_device_t host_id; // SPI总线号 (spi_host_device_t: SPI2_HOST 或 SPI3_HOST)
    int cs_pin;                // 片选引脚
    int dc_pin;                // D/C引脚 (可选, =-1, 不使用)
    int clock_speed_hz;        // 时钟频率 (Hz)
    uint8_t cs_ena_pretrans;   // CS 建立时间 (传输前 CS 提前多少周期有效)
    uint8_t cs_ena_posttrans;  // CS 保持时间 (传输后 CS 延迟多少周期释放)
    struct
    {
        uint8_t dc_cmd_level;  // D/C引脚 命令选择有效电平
        uint8_t dc_data_level; // D/C引脚 数据选择有效电平
    } flags;
    io_spi_slave_mode_t mode; // 模式 (io_spi_slave_mode_t)
} io_spi_dev_cfg_t;

// 回调函数
// dev: [in] 设备句柄 (io_spi_dev_handle_t)
// udata: [in] 用户数据
typedef void (*io_spi_master_cb_func_t)(void *dev, void *udata);

// 回调
typedef struct
{
    io_spi_master_cb_func_t func;
    void *udata;
} io_spi_master_cb_cfg_t;

// 设备控制参数
typedef struct
{
    int cs_pin; // 片选引脚
    int dc_pin; // D/C引脚 (可选, =-1, 不使用)
    struct
    {
        uint8_t dc_cmd_level;  // D/C引脚 命令选择有效电平
        uint8_t dc_data_level; // D/C引脚 数据选择有效电平
    } flags;
    uint8_t host_id;                    // 主机索引
    size_t trans_byte_max;              // 最大传输数据量byte
    spi_device_handle_t spi;            // SPI设备句柄
    io_spi_master_cb_cfg_t dma_done_cb; // dma传输完成回调
} io_spi_dev_param_t;
// 设备控制句柄
typedef io_spi_dev_param_t *io_spi_dev_handle_t;

//------------------------------------函数------------------------------------
// 初始化单个主机 (幂等; 总线已被其他驱动初始化时复用)
// host_id: [in] spi主机id
// sclk_pin: [in] 时钟脚
// miso_pin: [in] 主入从出 (= -1, 不使用)
// mosi_pin: [in] 主出从入
// return: =ESP_OK, 成功; 其他, 失败
extern esp_err_t io_spi_master_host_init(spi_host_device_t host_id, int sclk_pin, int miso_pin, int mosi_pin);

// 添加从机 (初始化 spi 设备并绑定到总线)
// p_cfg: [in] 设备配置 (引脚/频率/模式等)
// return: 设备句柄 (io_spi_dev_handle_t; 需 io_spi_master_remove_slave 释放); =NULL, 失败
extern io_spi_dev_handle_t io_spi_master_add_slave(const io_spi_dev_cfg_t *p_cfg);

// 删除从机 (从总线移除设备并释放句柄)
// dev: [in] 设备句柄
extern void io_spi_master_remove_slave(io_spi_dev_handle_t dev);

// 注册 dma 传输完成回调 (最后一包传输完成时触发)
// dev: [in] 设备句柄
// cb: [in] 回调函数 (=NULL, 取消回调)
// usr_data: [in] 回传用户参数
extern void io_spi_master_set_dma_done_cb(io_spi_dev_handle_t dev, io_spi_master_cb_func_t cb, void *usr_data);

// 发送数据
// dev: [in] SPI设备句柄
// cmd: [in] 要发送的命令
// cmd_size: [in] 命令长度
// data: [in] 要发送的数据
// data_size: [in] 数据长度
// is_large_data: [in] 是否为大数据 (=true, 大数据, 队列方式发送; =false, 轮询方式发送)
// return: =ESP_OK, 成功; 其他, 失败
// 注意: data 指向的缓冲区必须是 dma 可访问内存 (MALLOC_CAP_DMA, 或内部 RAM), 否则可能发送失败/数据损坏。
extern esp_err_t io_spi_send(io_spi_dev_handle_t dev, const uint8_t *cmd, uint32_t cmd_size, const uint8_t *data, uint32_t data_size, bool is_large_data);
#define io_spi_send_cmd(dev, cmd, cmd_size) io_spi_send(dev, cmd, cmd_size, NULL, 0, false)
#define io_spi_send_data_use_polling(dev, data, data_size) io_spi_send(dev, NULL, 0, data, data_size, false)
#define io_spi_send_data_use_queue(dev, data, data_size) io_spi_send(dev, NULL, 0, data, data_size, true)

// 接收数据
// dev: [in] SPI设备句柄
// cmd: [in] 命令
// cmd_size: [in] 命令长度
// data: [out] 接收到的数据
// data_size: [in] 要接收的数据长度
// return: =ESP_OK, 成功; 其他, 失败
// 注意: data 指向的缓冲区必须是 dma 可访问内存。
extern esp_err_t io_spi_recv(io_spi_dev_handle_t dev, const uint8_t *cmd, uint32_t cmd_size, uint8_t *data, uint32_t data_size);

// 等待所有已排队传输完成 (并触发最后一包的完成回调)
// dev: [in] 设备句柄
// return: =ESP_OK, 执行成功
extern esp_err_t io_spi_wait_done(io_spi_dev_handle_t dev);

#endif //_IO_SPI_MASTER_H_
