# io_nvs

## 功能
esp32 内部非易失性存储 (NVS) 封装，可独立导入。掉电不丢失。提供初始化、加载、保存、提交接口，简单应用直接以结构体/blob 形式读写数据。

## 如何使用
```c
#include "io_nvs.h"

io_nvs_init();
io_nvs_load("io_comp", &cfg, sizeof(cfg));
io_nvs_save("io_comp", &cfg, sizeof(cfg), true);
```

## 注意事项
- 读写按 blob 进行，加载时校验存储长度与传入 size 是否一致，不一致返回 ESP_ERR_INVALID_SIZE。
- save 时 commit=true 才会调用 nvs_commit 真正写入 flash。

## 依赖
- ESP-IDF `nvs_flash` 组件。
- 无其他项目内部依赖，可直接作为独立组件导入。

## 导入 (idf_component.yml)
```yaml
dependencies:
  io_nvs:
    git: https://github.com/i-stu-pid/esp_monorepo.git
    path: components/io_nvs
```

## 移植
- 命名空间 (target) 需在分区表中预留 nvs 分区。
- 结构体格式变更后，旧数据因长度校验会加载失败，需自行处理数据迁移。
