# io_adc

## 功能
esp32 adc 驱动组件，可独立导入。只适用于 adc 单元1，所有通道统一位宽和衰减，便于校准方案处理。通过引脚号自动映射到 adc 单元/通道，并按需创建校准方案，支持原始值采样与原始值转电压 (mv)。

## 如何使用
```c
#include "io_adc.h"

esp_err_t err = io_adc_init(ADC_PIN, 3300);        // 配置 adc 通道 (放在需要用到的组件初始化)
if (err != ESP_OK) { /* 处理失败 */ }

int raw = 0;
io_adc_get_raw(ADC_PIN, &raw);                      // 采样原始值
uint16_t vol = io_adc_raw_to_vol(ADC_PIN, raw);     // 原始值转电压 (mv)
```

## 注意事项
- 只支持 adc 单元1（单元2 会与 wifi 模块冲突）。
- 位宽固定为 12 位，衰减根据各通道需要测量的最大电压 `max_vol_mv` 自动适配。
- 所有通道统一位宽和衰减（衰减只增不减）；若某次 `io_adc_init()` 传入更大的 `max_vol_mv`，会自动调大衰减并重配已配置通道。

## 依赖
- ESP-IDF `esp_adc` 驱动（oneshot + calibration）；组件 manifest 声明 ESP-IDF >= 5.4。
- 无其他项目内部依赖，可直接作为独立组件导入。

## 配置 (Kconfig)
- `CONFIG_IO_ADC_VREF_MV`：ADC 参考电压 (mv)，默认 1100，仅用于无校准方案时的线性换算回退。

## 导入 (idf_component.yml)
在需要使用该组件的项目的 `idf_component.yml` 中通过 git 引入（多组件仓库用 `git` + `path` 指定子目录）：

```yaml
dependencies:
  io_adc:
    git: https://github.com/i-stu-pid/esp_monorepo.git
    path: components/io_adc   # 组件在 monorepo 中的子目录
```

## 移植
- 更换芯片/引脚时，确认 adc 单元与通道映射关系，保持使用单元1。
- 不同通道需要测量的最大电压不同时，在各通道 `io_adc_init()` 时分别传入对应的 `max_vol_mv`。
- 应在读取前对每个目标引脚调用 `io_adc_init()`，并检查初始化/采样错误；`io_adc_raw_to_vol()` 在转换失败时返回 `IO_ADC_INVALID_VAL`。
- 组件会为 ADC 通道共享配置位宽和衰减，系统中其他代码若直接配置 ADC1，需避免与本组件冲突；Wi-Fi 同时运行时不要改用 ADC2。
