# answer_book

《答案之书》组件：从文本文件加载语句，缓存到 PSRAM，支持索引/随机获取。**完全解耦，可独立导入到任意 ESP-IDF 项目。**

## 设计原则

| 解耦点 | 说明 |
|--------|------|
| **不绑定文件系统** | 接收任意路径（`/img/answers.txt`、`/spiffs/answers.txt` 均可） |
| **不绑定分区** | 不关心文件在 littlefs/spiffs/fatfs 哪个分区 |
| **不绑定挂载** | 调用方自行挂载文件系统后传入路径 |
| **数据文件纯文本** | 每行一条 UTF-8 语句，可手动编辑 |

## 快速使用

```c
#include "answer_book.h"

// 调用方确保文件系统已挂载, 然后传入语句文件路径
answer_book_init("/img/answers.txt");

// 随机翻书
const char *answer = answer_book_random();

// 指定索引
const char *first = answer_book_get(0);

// 总条数
size_t cnt = answer_book_count();
```

## 数据文件格式

- 纯文本，UTF-8 编码，每行一条语句
- 自带示例数据：[本项目 `components/app/app_fs/data/answers.txt`](../../app/app_fs/data/answers.txt)（411 条）
- 可放在任意可读写的文件系统路径

### 调用方打包到文件系统的完整配置

**前提**：调用方已有自己的文件系统分区（如 littlefs/spiffs），且该分区已在打包自己的数据（字体、图片等）。需要把 answer_book 的 `data/answers.txt` 一起打包进**同一个文件系统镜像**。

#### 1. 调用方 CMakeLists.txt（以本项目 app_ui 为例）

```cmake
# ============================================================
# 调用方: components/app/app_ui/CMakeLists.txt
# ============================================================
idf_component_register(
    SRCS
        "app_ui.c"
        "ui_img_mgr.c"
        # ... 其他源文件
    INCLUDE_DIRS
        "include"
    REQUIRES
        epd_store
        answer_book          # 引入本组件
        # ... 其他依赖
)

# ---- 调用方已有的 littlefs 打包逻辑 ----
# 原来: 只打包 font/ 目录
# littlefs_create_partition_image(images "${COMPONENT_DIR}/font" FLASH_IN_PROJECT)

# 改动: 把 answer_book 的 data/ 也合并进来一起打包
# 方法: 创建一个临时目录, 用 file(COPY) 把两边数据拷到一起再打包
set(FS_STAGING "${CMAKE_BINARY_DIR}/fs_staging")
file(MAKE_DIRECTORY "${FS_STAGING}")

# 拷贝调用方自己的数据 (字体等)
file(COPY "${COMPONENT_DIR}/font/" DESTINATION "${FS_STAGING}")

# 拷贝 answer_book 的数据文件
file(COPY "${COMPONENT_DIR}/../driver/answer_book/data/" DESTINATION "${FS_STAGING}")

# 打包合并后的目录到 littlefs 分区
littlefs_create_partition_image(images "${FS_STAGING}" FLASH_IN_PROJECT)
```

#### 2. 分区表（partitions.csv）

确保调用方已有一个足够大的文件系统分区（本项目 4MB）：

```csv
# Name,   Type, SubType, Offset,  Size,    Flags
# ... 其他分区 ...
images,    data, images,  ,        4M,
```

> `answers.txt` 仅 ~9KB，4MB 分区绰绰有余。

#### 3. 调用方代码中初始化

```c
#include "answer_book.h"

// 在文件系统挂载完成后 (如 epd_store_init() 之后)
answer_book_init("/img/answers.txt");

// 之后随时调用
const char *a = answer_book_random();
```

#### 4. 其他文件系统（SPIFFS / FATFS）

如果调用方用的是 SPIFFS，只需替换打包宏：

```cmake
# SPIFFS 同理
spiffs_create_partition_image(my_spiffs "${FS_STAGING}" FLASH_IN_PROJECT)
```

FATFS 需自行把 `data/answers.txt` 烧录到 SD 卡或 flash 的 FAT 分区根目录下。

### 仅打包本组件数据（独立分区，无现成文件系统时）

如果调用方**没有**现成的文件系统，想给 answer_book 单独建一个分区：

```cmake
# 单独打包到一个独立 littlefs 分区
littlefs_create_partition_image(answer_book_fs "${COMPONENT_DIR}/../driver/answer_book/data" FLASH_IN_PROJECT)
```

对应分区表新增一行：

```csv
ab_fs,  data,  spiffs,  ,  64K,
```

挂载后调用：`answer_book_init("/ab_fs/answers.txt")`。

## 内存布局

```
外部文件系统: answers.txt  (~9KB, 静态)
  ↓ answer_book_init(path) 时一次性加载到 PSRAM
PSRAM: buffer[9KB] + ptrs[411×4B]  ≈ 10.6KB
内部 RAM: 0
Flash .rodata: 0 (数据不在固件代码段)
```

## 依赖

| 依赖 | 说明 |
|------|------|
| `esp_hw_support` | 提供 `esp_random()` 真随机数 |
| 文件系统 | 调用方自行挂载（littlefs/spiffs/fatfs 均可） |
| PSRAM | `CONFIG_SPIRAM=y` |

## API

| 函数 | 说明 |
|------|------|
| `answer_book_init(path)` | 从指定路径加载语句到 PSRAM |
| `answer_book_count()` | 获取总条数 |
| `answer_book_get(i)` | 按索引获取 |
| `answer_book_random()` | 随机获取 |

## 目录结构

```
answer_book/
├── CMakeLists.txt
├── idf_component.yml
├── README.md
├── include/
│   └── answer_book.h
└── answer_book.c
```

> 注：`data/answers.txt` 示例数据已移到 `components/app/app_fs/data/`，
> 由 `app_fs` 组件统一打包进 littlefs `images` 分区（`/img/answers.txt`）。
