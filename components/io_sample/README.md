# io_sample

## 功能
公用多路采样组件 (去极值取均值)，可独立导入。
对一路或多路模拟量/传感器值连续采样，去掉最大最小值后取平均，得到更稳定的结果。

## 如何使用
```c
#include "io_sample.h"

static esp_err_t my_get(uint8_t index, uint16_t *p_val, void *usr_data)
{
    *p_val = adc_read(index);
    return ESP_OK;
}

io_sample_cfg_t cfg = {
    .total = 2,          // 2 路
    .skip_err = true,    // 读取出错即跳过该路后续采样
    .delay_ms = 10,      // 每次采样间隔 10ms
    .get_data = my_get,
    .usr_data = NULL,
};

io_sample_t h = io_sample_init(&cfg);
uint16_t v = io_sample_run(h, 0, 32);
io_sample_res_t res = io_sample_result(h);
// res[i].ret 为第 i 路均值, res[i].is_valid 为有效性
io_sample_deinit(h);
```

## 注意事项
- 采样次数 `times > 2` 时才去极值 (去掉最大最小值)，否则直接取平均。
- 一路采集中读取出错且 `skip_err=true` 时，该路后续不再采样。
- `io_sample_init` 参数无效或内存不足时返回 NULL；用完调用 `io_sample_deinit` 释放。
- `io_sample_run()` 是同步采样调用；采样次数、每次回调耗时和 `delay_ms` 会直接影响调用时长。不要从 ISR 调用。
- `target < total` 只采目标路，其他值采全部通道；`io_sample_result()` 返回内部只读结果数组，下一次采样会更新其内容。
- 回调失败的数据不应当作有效测量值；读取结果前检查对应 `is_valid`。

## 依赖
- 仅依赖标准库 + ESP-IDF FreeRTOS (`vTaskDelay`) 与 `esp_err.h`。

## 导入 (idf_component.yml)
```yaml
dependencies:
  io_sample:
    git: https://github.com/i-stu-pid/esp_monorepo.git
    path: components/io_sample
```

## 移植
- 采样间隔使用 `vTaskDelay`，其他 RTOS 需替换实现。
