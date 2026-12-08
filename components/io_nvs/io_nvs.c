/** @file io_nvs.c @brief 实现 NVS 初始化、blob 读取/写入和提交。 */
//------------------------------------说明------------------------------------
// esp32 内部非易失性存储 (NVS), 掉电不丢失 (可独立导入组件)
// 提供 init/load/save/commit 接口, 以 blob 形式读写数据
//
// 注意事项:
// - 加载时校验存储长度与传入 size 是否一致, 不一致返回 ESP_ERR_INVALID_SIZE
// - save 时 commit=true 才会调用 nvs_commit 真正写入 flash

//------------------------------------引用------------------------------------
#include "io_nvs.h"

#include <stdbool.h>

#include "esp_log.h"
#include "nvs_flash.h"

//------------------------------------全局变量------------------------------------
// 组件标记
static const char *TAG = "io_nvs";

//------------------------------------函数------------------------------------
// 初始化 (详见 .h)
esp_err_t io_nvs_init(void)
{
    esp_err_t ret = nvs_flash_init();
    if ((ret == ESP_ERR_NVS_NO_FREE_PAGES) || (ret == ESP_ERR_NVS_NEW_VERSION_FOUND))
    {
        // 擦除重建
        ESP_LOGW(TAG, "erase flash");
        ret = nvs_flash_erase();
        if (ret != ESP_OK)
        {
            return ret;
        }
        ret = nvs_flash_init();
    }
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "init fail (%s)", esp_err_to_name(ret));
    }
    return ret;
}

// 加载数据 (详见 .h)
esp_err_t io_nvs_load(const char *target, void *data, size_t size)
{
    // 打开分区
    nvs_handle_t handle;
    esp_err_t ret = nvs_open(target, NVS_READONLY, &handle);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "open %s fail: %s", target, esp_err_to_name(ret));
        return ret;
    }

    // 获取实际存储长度
    size_t len = 0;
    ret = nvs_get_blob(handle, target, NULL, &len);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "load %s fail: %s", target, esp_err_to_name(ret));
        nvs_close(handle);
        return ret;
    }

    // 长度校验, 防止结构体格式变更后误读旧数据
    if (len != size)
    {
        ESP_LOGE(TAG, "load %s size mismatch: stored %u, expect %u", target, (unsigned)len, (unsigned)size);
        nvs_close(handle);
        return ESP_ERR_INVALID_SIZE;
    }

    // 加载数据
    ret = nvs_get_blob(handle, target, data, &len);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "load %s fail: %s", target, esp_err_to_name(ret));
        nvs_close(handle);
        return ret;
    }

    // 关闭分区
    nvs_close(handle);
    return ret;
}

// 保存数据 (详见 .h)
esp_err_t io_nvs_save(const char *target, void *data, size_t size, bool commit)
{
    // 打开分区
    nvs_handle_t handle;
    esp_err_t ret = nvs_open(target, NVS_READWRITE, &handle);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "open %s fail: %s", target, esp_err_to_name(ret));
        return ret;
    }

    // 保存数据
    ret = nvs_set_blob(handle, target, data, size);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "save %s fail: %s", target, esp_err_to_name(ret));
        nvs_close(handle);
        return ret;
    }

    // 写入
    if (commit)
    {
        ret = nvs_commit(handle);
        if (ret != ESP_OK)
        {
            ESP_LOGE(TAG, "commit %s fail: %s", target, esp_err_to_name(ret));
            nvs_close(handle);
            return ret;
        }
    }

    // 关闭分区
    nvs_close(handle);
    return ret;
}

// 提交更改 (详见 .h)
esp_err_t io_nvs_commit(const char *target)
{
    // 打开分区
    nvs_handle_t handle;
    esp_err_t ret = nvs_open(target, NVS_READWRITE, &handle);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "open %s fail: %s", target, esp_err_to_name(ret));
        return ret;
    }

    // 写入
    ret = nvs_commit(handle);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "commit %s fail: %s", target, esp_err_to_name(ret));
        nvs_close(handle);
        return ret;
    }

    // 关闭分区
    nvs_close(handle);
    return ret;
}
