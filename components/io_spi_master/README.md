# io_spi_master

## 功能
- SPI 主机 (SPI2/SPI3) 动态初始化, 幂等复用已被其他驱动初始化的总线
- 从机添加/删除、队列传输 (DMA) 与轮询传输
- D/C 引脚控制 (命令/数据线电平)
- 传输事务池管理、片选保持、dma 传输完成回调

## 如何使用
```c
#include "io_spi_master.h"

// 1. 初始化主机 (幂等, 可重复调用)
io_spi_master_host_init(SPI2_HOST, sclk, miso, mosi);

// 2. 添加从机
io_spi_dev_cfg_t cfg = {
    .host_id = SPI2_HOST,
    .cs_pin = GPIO_NUM_10,
    .dc_pin = GPIO_NUM_9,
    .clock_speed_hz = 40 * 1000 * 1000,
    .mode = IO_SPI_MODE_0,
};
io_spi_dev_handle_t dev = io_spi_master_add_slave(&cfg);

// 3. 收发数据
uint8_t cmd[1] = {0x9F};
uint8_t data[4] = {0};
io_spi_send_cmd(dev, cmd, sizeof(cmd));
io_spi_recv(dev, NULL, 0, data, sizeof(data));

// 4. 删除从机
io_spi_master_remove_slave(dev);
```

## 注意事项
- spi1 不可用, 仅支持 SPI2_HOST / SPI3_HOST
- 主机初始化幂等: 若总线已被其他驱动初始化, 则复用该总线
- 发送/接收缓冲区需为 DMA 可访问内存 (内部 RAM), 否则可能传输失败/数据损坏
- 队列传输完成回调在中断上下文执行, 需使用 ISR 安全操作 (如 xSemaphoreGiveFromISR)
- `io_spi_send()` 的 `is_large_data=true` 使用队列传输；需要等待完成时调用 `io_spi_wait_done()`，否则不要在传输完成前复用/修改 DMA buffer。
- 单次传输大小受内部事务池与最大传输字节数限制（当前实现上限 4 KiB）；长数据应分块发送。
- `io_spi_master_host_init()` 对已初始化总线进行复用，不会替其他驱动重新配置现有 SCLK/MISO/MOSI；确保共享总线的 pin 配置一致。

## 依赖
- ESP-IDF `esp_driver_spi`、`esp_driver_gpio` 组件。
- 无其他项目内部依赖，可直接作为独立组件导入。

## 导入 (idf_component.yml)
```yaml
dependencies:
  io_spi_master:
    git: https://github.com/i-stu-pid/esp_monorepo.git
    path: components/io_spi_master
```

## 移植
- 引脚通过 `io_spi_master_host_init` / `io_spi_dev_cfg_t` 显式传入，不再依赖板级宏。
- 若目标芯片 SPI 主机数量不同, 调整 `self.host` 数组长度 (spi_host_device_t 范围)。
