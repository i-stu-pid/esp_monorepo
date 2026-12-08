/** @file io_sd_card_file_server.c @brief 实现 SD 卡网页文件浏览与文件操作服务。 */
//------------------------------------说明------------------------------------
// sd卡文件服务器
// 提供网页端文件管理接口:
//   GET  /             -> 网页
//   GET  /api/list     -> 列出目录 (json)
//   GET  /api/download -> 下载文件
//   GET  /api/space    -> 磁盘空间 (json)
//   POST /api/upload   -> 上传文件 (multipart/form-data, 字段名 file)
//   POST /api/delete   -> 删除文件/文件夹 (paths:[...], 递归)
//   POST /api/rename   -> 重命名 {path, newName}
//   POST /api/mkdir    -> 新建文件夹 {path}
//   POST /api/move     -> 移动文件/文件夹 {paths:[...], dest}
//
// 安全性: 所有路径均解析到 sd 卡挂载点之下, 拒绝 ".." 路径穿越。
// 性能:   上传/下载采用分块流式读写, 不整块缓存到内存。
// 编码:   依赖 CONFIG_FATFS_API_ENCODING_UTF_8=y, 中文文件名以 UTF-8 传输。

//------------------------------------引用------------------------------------
#include "io_sd_card_file_server.h"
#include "io_http_server.h"
#include "io_sd_card.h"
#include "io_sd_card_priv.h"
#include "io_sd_card_usb_msc.h"

#include <dirent.h>
#include <sys/stat.h>
#include <errno.h>
#include <ctype.h>
#include <strings.h>
#include <unistd.h>

//------------------------------------宏定义------------------------------------
#define FS_NAME_MAX (CONFIG_SD_CARD_FILE_SERVER_MAX_PATH_LEN) // 文件名最大长度
#define FS_PATH_MAX (CONFIG_SD_CARD_FILE_SERVER_MAX_PATH_LEN) // 路径最大长度
#define FS_PATH_BUF (FS_PATH_MAX * 2 + 2)                     // 拼接 "dir/name" 的临时缓冲 (避免 snprintf 截断)
#define FS_CHUNK (CONFIG_SD_CARD_FILE_SERVER_UPLOAD_CHUNK)    // 分块大小
#define FS_MAX_JSON_BODY (4096)                               // 最大 json 请求体
#define FS_MP_MAX_BOUNDARY (128)                              // multipart boundary 最大长度
#define FS_MP_HEADER_MAX (2048)                               // multipart 头部最大长度 (含 filename)

//------------------------------------结构体------------------------------------
// 目录条目
typedef struct
{
    char name[FS_NAME_MAX + 1]; // 名称 (utf-8)
    bool is_dir;                // 是否目录
    uint64_t size;              // 大小 (目录为0)
    time_t mtime;               // 修改时间
} fs_entry_t;

// multipart 流式读取器 (缓冲 socket 中已读入但尚未处理的字节)
typedef struct
{
    uint8_t buf[FS_CHUNK]; // 读缓冲
    size_t pos;            // 已处理位置
    size_t len;            // 有效数据长度
} fs_reader_t;

//------------------------------------全局变量------------------------------------
// 构建系统自动生成的符号, 用于访问嵌入的HTML文件
extern const uint8_t file_server_html_start[] asm("_binary_io_sd_card_file_server_html_start");
extern const uint8_t file_server_html_end[] asm("_binary_io_sd_card_file_server_html_end");

static const char *TAG = "file_server";

static struct
{
    io_sd_card_file_svr_cfg_t cfg; // 配置
    httpd_handle_t server;         // 服务器句柄
} self = {0};

//------------------------------------声明------------------------------------

//------------------------------------工具------------------------------------
// 十六进制字符转数值
// c: [in] 十六进制字符 (0-9/a-f/A-F)
// return: 数值 (0-15); =-1, 非十六进制字符
static int fs_hexval(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

// URL 解码 (%XX -> 字节), 仅处理 src 的前 len 字节
// src: [in] 源串
// len: [in] 处理的字节数
// dst: [out] 解码结果缓冲
// cap: [in] dst 缓冲大小
// return: 无
static void fs_uri_decode(const char *src, size_t len, char *dst, size_t cap)
{
    size_t i = 0, o = 0;
    while (i < len && o < cap - 1)
    {
        if (src[i] == '%' && i + 2 < len)
        {
            int hi = fs_hexval(src[i + 1]);
            int lo = fs_hexval(src[i + 2]);
            if (hi >= 0 && lo >= 0)
            {
                dst[o++] = (char)((hi << 4) | lo);
                i += 3;
                continue;
            }
        }
        dst[o++] = src[i++];
    }
    dst[o] = '\0';
}

// 从请求 uri 查询串中取出并 url 解码参数值
// req: [in] HTTP 请求
// key: [in] 参数名
// out: [out] 解码后的参数值
// out_len: [in] out 缓冲大小
// return: =true, 找到并解码成功
static bool fs_get_query(httpd_req_t *req, const char *key, char *out, size_t out_len)
{
    const char *q = strchr(req->uri, '?');
    if (!q)
        return false;
    q++;

    while (*q)
    {
        const char *eq = strchr(q, '=');
        if (!eq)
            return false;
        size_t klen = (size_t)(eq - q);
        if (strlen(key) == klen && strncmp(q, key, klen) == 0)
        {
            const char *val = eq + 1;
            const char *amp = strchr(val, '&');
            size_t vlen = amp ? (size_t)(amp - val) : strlen(val);
            fs_uri_decode(val, vlen, out, out_len);
            return true;
        }
        const char *amp = strchr(eq, '&');
        if (!amp)
            return false;
        q = amp + 1;
    }
    return false;
}

// 将客户端路径规范化成相对挂载点的相对路径 (不含前导斜杠, 根目录为空串)
// path: [in] 客户端路径
// out: [out] 相对路径输出
// cap: [in] out 缓冲大小
// return: 无
static void fs_relpath(const char *path, char *out, size_t cap)
{
    const char *mp = io_sd_card_get_mount_point();
    size_t mp_len = strlen(mp);

    if (path && strncmp(path, mp, mp_len) == 0 && (path[mp_len] == '/' || path[mp_len] == '\0'))
    {
        path += mp_len;
    }
    if (!path)
        path = "";
    while (*path == '/')
        path++;

    size_t len = strlen(path);
    while (len > 0 && path[len - 1] == '/')
        len--;
    if (len >= cap)
        len = cap - 1;
    memcpy(out, path, len);
    out[len] = '\0';
}

// 将客户端路径解析为挂载点下的绝对路径
// path: [in] 客户端路径
// return: 绝对路径 (=NULL, 非法, 需 free 释放)
static char *fs_resolve(const char *path)
{
    const char *mp = io_sd_card_get_mount_point();
    size_t mp_len = strlen(mp);

    // 去掉挂载点前缀 (允许客户端传 /sdcard/xxx 绝对路径)
    if (path && strncmp(path, mp, mp_len) == 0 && (path[mp_len] == '/' || path[mp_len] == '\0'))
    {
        path += mp_len;
    }
    if (!path)
        path = "";
    while (*path == '/')
        path++;

    // 安全检查: 拒绝路径穿越 / 非法字符
    if (strstr(path, "..") != NULL || strchr(path, '\\') != NULL)
    {
        return NULL;
    }

    size_t rel_len = strlen(path);
    if (rel_len == 0)
    {
        return strdup(mp);
    }

    size_t total = mp_len + 1 + rel_len + 1;
    if (total > FS_PATH_MAX)
    {
        return NULL;
    }

    char *abs = malloc(total);
    if (!abs)
    {
        return NULL;
    }
    snprintf(abs, total, "%s/%s", mp, path);
    return abs;
}

// 取绝对路径的父目录 (不含末尾斜杠); 根目录返回自身
// abs: [in] 绝对路径
// out: [out] 父目录输出
// cap: [in] out 缓冲大小
// return: 无
static void fs_dirname(const char *abs, char *out, size_t cap)
{
    const char *slash = strrchr(abs, '/');
    size_t len = slash ? (size_t)(slash - abs) : 0;
    if (len == 0)
    {
        strlcpy(out, io_sd_card_get_mount_point(), cap);
        return;
    }
    if (len >= cap)
        len = cap - 1;
    memcpy(out, abs, len);
    out[len] = '\0';
}

// 取文件名 (最后一个 '/' 之后)
// path: [in] 路径
// return: 文件名指针
static const char *fs_basename(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

// 百分号编码 (用于 Content-Disposition 文件名)
// src: [in] 源串
// dst: [out] 编码结果缓冲
// cap: [in] dst 缓冲大小
// return: 无
static void fs_percent_encode(const char *src, char *dst, size_t cap)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)src; *p && o < cap - 4; p++)
    {
        if (isalnum(*p) || *p == '-' || *p == '.' || *p == '_' || *p == '~')
        {
            dst[o++] = (char)*p;
        }
        else
        {
            dst[o++] = '%';
            dst[o++] = hex[*p >> 4];
            dst[o++] = hex[*p & 0x0F];
        }
    }
    dst[o] = '\0';
}

// 发送 json 响应
// req: [in] HTTP 请求
// status: [in] HTTP 状态串 (如 "200 OK")
// root: [in] cJSON 对象 (发送后自动 Delete)
// return: =ESP_OK, 发送成功
static esp_err_t fs_send_json(httpd_req_t *req, const char *status, cJSON *root)
{
    if (!root)
    {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "oom");
    }
    char *str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!str)
    {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "print fail");
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_status(req, status);
    esp_err_t ret = httpd_resp_send(req, str, HTTPD_RESP_USE_STRLEN);
    cJSON_free(str);
    return ret;
}

// 发送错误 json
// req: [in] HTTP 请求
// status: [in] HTTP 状态串
// msg: [in] 错误信息 (=NULL, 使用默认)
// return: =ESP_OK, 发送成功
static esp_err_t fs_send_err(httpd_req_t *req, const char *status, const char *msg)
{
    cJSON *root = cJSON_CreateObject();
    if (root)
    {
        cJSON_AddBoolToObject(root, "ok", false);
        cJSON_AddStringToObject(root, "error", msg ? msg : "未知错误");
    }
    return fs_send_json(req, status, root);
}

// 发送成功 json (可选附加数据对象)
// req: [in] HTTP 请求
// data: [in] 附加数据对象 (=NULL, 无附加)
// return: =ESP_OK, 发送成功
static esp_err_t fs_send_ok(httpd_req_t *req, cJSON *data)
{
    cJSON *root = cJSON_CreateObject();
    if (root)
    {
        cJSON_AddBoolToObject(root, "ok", true);
        if (data)
        {
            cJSON_AddItemToObject(root, "data", data);
        }
    }
    return fs_send_json(req, "200 OK", root);
}

// 写保护检查 (写接口入口统一调用)
// req: [in]  HTTP 请求
// return: =ESP_OK, 允许写入; 其他值, 已发送 403 响应
static esp_err_t fs_check_write_protected(httpd_req_t *req)
{
    if (io_sd_card_is_write_protected())
    {
        ESP_LOGW(TAG, "write blocked: TF 卡写保护");
        return fs_send_err(req, "403 Forbidden", "TF 卡写保护, 禁止写入");
    }
    return ESP_OK;
}

// 读取并解析 json 请求体 (不发送错误响应, 由调用者统一处理)
// req: [in] HTTP 请求
// p_root: [out] 解析结果 (需 cJSON_Delete)
// return: =true, 解析成功 (*p_root 非空)
static bool fs_recv_json(httpd_req_t *req, cJSON **p_root)
{
    *p_root = NULL;
    if (req->content_len == 0 || req->content_len > FS_MAX_JSON_BODY)
    {
        return false;
    }

    char *buf = malloc(req->content_len + 1);
    if (!buf)
    {
        return false;
    }

    int len = 0;
    size_t remain = req->content_len;
    while (remain > 0)
    {
        int got = httpd_req_recv(req, buf + len, remain);
        if (got <= 0)
        {
            free(buf);
            return false;
        }
        len += got;
        remain -= got;
    }
    buf[len] = '\0';
    *p_root = cJSON_Parse(buf);
    free(buf);
    return (*p_root != NULL);
}

// 根据扩展名设置内容类型
// req: [in] HTTP 请求
// path: [in] 文件路径 (取其扩展名)
// return: 无
static void fs_set_content_type(httpd_req_t *req, const char *path)
{
    const char *ext = strrchr(path, '.');
    const char *type = "application/octet-stream";
    if (ext)
    {
        if (!strcasecmp(ext, ".html") || !strcasecmp(ext, ".htm"))
            type = "text/html";
        else if (!strcasecmp(ext, ".css"))
            type = "text/css";
        else if (!strcasecmp(ext, ".js"))
            type = "application/javascript";
        else if (!strcasecmp(ext, ".json"))
            type = "application/json";
        else if (!strcasecmp(ext, ".txt") || !strcasecmp(ext, ".log"))
            type = "text/plain";
        else if (!strcasecmp(ext, ".md"))
            type = "text/markdown";
        else if (!strcasecmp(ext, ".csv"))
            type = "text/csv";
        else if (!strcasecmp(ext, ".xml"))
            type = "application/xml";
        else if (!strcasecmp(ext, ".jpg") || !strcasecmp(ext, ".jpeg"))
            type = "image/jpeg";
        else if (!strcasecmp(ext, ".png"))
            type = "image/png";
        else if (!strcasecmp(ext, ".gif"))
            type = "image/gif";
        else if (!strcasecmp(ext, ".bmp"))
            type = "image/bmp";
        else if (!strcasecmp(ext, ".svg"))
            type = "image/svg+xml";
        else if (!strcasecmp(ext, ".ico"))
            type = "image/x-icon";
        else if (!strcasecmp(ext, ".pdf"))
            type = "application/pdf";
        else if (!strcasecmp(ext, ".zip"))
            type = "application/zip";
        else if (!strcasecmp(ext, ".gz"))
            type = "application/gzip";
        else if (!strcasecmp(ext, ".mp3"))
            type = "audio/mpeg";
        else if (!strcasecmp(ext, ".wav"))
            type = "audio/wav";
        else if (!strcasecmp(ext, ".mp4"))
            type = "video/mp4";
        else if (!strcasecmp(ext, ".avi"))
            type = "video/x-msvideo";
        else if (!strcasecmp(ext, ".mov"))
            type = "video/quicktime";
    }
    httpd_resp_set_type(req, type);
}

// 递归删除文件或文件夹
// path: [in] 绝对路径
// return: =true, 删除成功
static bool fs_delete_recursive(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0)
    {
        return false;
    }

    if (S_ISDIR(st.st_mode))
    {
        DIR *dir = opendir(path);
        if (!dir)
        {
            return false;
        }
        struct dirent *de;
        bool ok = true;
        while ((de = readdir(dir)) != NULL)
        {
            if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
            {
                continue;
            }
            if (strlen(path) + 1 + strlen(de->d_name) + 1 > FS_PATH_MAX)
            {
                ok = false;
                break;
            }
            char sub[FS_PATH_BUF];
            snprintf(sub, sizeof(sub), "%s/%s", path, de->d_name);
            if (!fs_delete_recursive(sub))
            {
                ok = false;
                break;
            }
        }
        closedir(dir);
        if (!ok)
        {
            return false;
        }
        return rmdir(path) == 0;
    }

    return unlink(path) == 0;
}

// 目录条目排序: 目录优先, 再按名称 (不区分大小写)
// a: [in] 条目1
// b: [in] 条目2
// return: =<0, a 在前; =>0, b 在前
static int fs_entry_cmp(const void *a, const void *b)
{
    const fs_entry_t *ea = (const fs_entry_t *)a;
    const fs_entry_t *eb = (const fs_entry_t *)b;
    if (ea->is_dir != eb->is_dir)
    {
        return ea->is_dir ? -1 : 1;
    }
    return strcasecmp(ea->name, eb->name);
}

//------------------------------------multipart 解析------------------------------------
// 从请求中读取一个字节 (从缓冲取, 缓冲耗尽后再从 socket 读)
// req: [in] HTTP 请求
// r: [in,out] 读取器 (维护缓冲/位置)
// c: [out] 读到的字节
// return: =true, 读到一个字节
static bool fs_reader_getc(httpd_req_t *req, fs_reader_t *r, uint8_t *c)
{
    if (r->pos >= r->len)
    {
        int got = httpd_req_recv(req, (char *)r->buf, sizeof(r->buf));
        if (got <= 0)
        {
            return false;
        }
        r->pos = 0;
        r->len = (size_t)got;
    }
    *c = r->buf[r->pos++];
    return true;
}

// 从 Content-Type 头解析 boundary (不含前导 "--")
// req: [in] HTTP 请求
// out: [out] boundary 输出
// cap: [in] out 缓冲大小
// return: =true, 解析成功
static bool fs_mp_get_boundary(httpd_req_t *req, char *out, size_t cap)
{
    char ct[256];
    if (httpd_req_get_hdr_value_str(req, "Content-Type", ct, sizeof(ct)) != ESP_OK)
    {
        return false;
    }
    const char *p = strstr(ct, "boundary=");
    if (!p)
    {
        return false;
    }
    p += strlen("boundary=");
    while (*p == ' ' || *p == '"')
    {
        p++;
    }
    size_t i = 0;
    while (p[i] && p[i] != ';' && p[i] != ' ' && p[i] != '"' && p[i] != '\r' && p[i] != '\n' && i < cap - 1)
    {
        out[i] = p[i];
        i++;
    }
    out[i] = '\0';
    return i > 0;
}

// 读取 multipart 头部直到 "\r\n\r\n" (头部结束), 内容保留在 out
// req: [in] HTTP 请求
// r: [in,out] 读取器
// out: [out] 头部内容缓冲
// cap: [in] out 缓冲大小
// out_len: [out] 头部实际长度
// return: =true, 读取到头部结束
static bool fs_read_part_header(httpd_req_t *req, fs_reader_t *r, char *out, size_t cap, size_t *out_len)
{
    size_t len = 0;
    while (1)
    {
        uint8_t c;
        if (!fs_reader_getc(req, r, &c))
        {
            return false;
        }
        if (len >= cap - 1)
        {
            return false; // 头部过长
        }
        out[len++] = (char)c;
        if (len >= 4 && memcmp(out + len - 4, "\r\n\r\n", 4) == 0)
        {
            out[len] = '\0'; // 供 strstr 使用
            *out_len = len;
            return true;
        }
    }
}

// 从 multipart 头部解析 filename="..." 的值
// hdr: [in] multipart 头部
// out: [out] 文件名输出
// cap: [in] out 缓冲大小
// return: =true, 解析到非空文件名
static bool fs_parse_filename(const char *hdr, char *out, size_t cap)
{
    const char *p = strstr(hdr, "filename=\"");
    if (!p)
    {
        return false;
    }
    p += strlen("filename=\"");
    size_t i = 0;
    while (p[i] && p[i] != '"' && i < cap - 1)
    {
        out[i] = p[i];
        i++;
    }
    out[i] = '\0';
    return i > 0;
}

// 流式读取 multipart 文件内容并写入 fp, 直到出现 sep ("\r\n--boundary")
// 边界本身不会写入文件; 边界之后的剩余字节保留在 r 中由调用者丢弃
// req: [in] HTTP 请求
// r: [in,out] 读取器
// fp: [in] 目标文件
// sep: [in] 边界串
// sep_len: [in] 边界串长度
// return: =true, 成功找到边界并写入完毕
static bool fs_write_part_data(httpd_req_t *req, fs_reader_t *r, FILE *fp, const char *sep, size_t sep_len)
{
    uint8_t win[FS_MP_MAX_BOUNDARY + 4]; // 前缀窗口 (最多 sep_len 字节)
    size_t win_len = 0;
    uint8_t *obuf = malloc(FS_CHUNK); // 输出缓冲 (批量写文件, 避免逐字节 fwrite)
    if (!obuf)
    {
        return false;
    }
    size_t olen = 0;

    while (1)
    {
        uint8_t c;
        if (!fs_reader_getc(req, r, &c))
        {
            free(obuf);
            return false;
        }
        win[win_len++] = c;
        while (win_len > 0)
        {
            // 窗口是边界前缀则保留; 完整匹配则结束
            if (win_len <= sep_len && memcmp(win, sep, win_len) == 0)
            {
                if (win_len == sep_len)
                {
                    // 刷新剩余缓冲后结束
                    if (olen && fwrite(obuf, 1, olen, fp) != olen)
                    {
                        free(obuf);
                        return false;
                    }
                    free(obuf);
                    return true;
                }
                break;
            }
            // 非前缀: 首字节确定属于文件内容, 缓冲后批量写出
            obuf[olen++] = win[0];
            if (olen == FS_CHUNK)
            {
                if (fwrite(obuf, 1, olen, fp) != olen)
                {
                    free(obuf);
                    return false;
                }
                olen = 0;
            }
            memmove(win, win + 1, win_len - 1);
            win_len--;
        }
    }
}

// 丢弃剩余请求体 (完整消费, 避免连接状态异常)
// req: [in] HTTP 请求
// r: [in,out] 读取器
// return: 无
static void fs_drain(httpd_req_t *req, fs_reader_t *r)
{
    uint8_t c;
    while (fs_reader_getc(req, r, &c))
    {
    }
}

//------------------------------------http 处理器------------------------------------
// 访问图标 (返回 204 No Content)
// req: [in] HTTP 请求
// return: httpd_resp_send 的返回值 (=ESP_OK, 发送成功)
static esp_err_t http_favicon(httpd_req_t *req)
{
    httpd_resp_set_status(req, "204 No Content");
    return httpd_resp_send(req, NULL, 0);
}

// 根页面 (文件管理器网页)
// req: [in] HTTP 请求
// return: httpd_resp_send 的返回值 (=ESP_OK, 发送成功)
static esp_err_t http_get_root(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req,
                           (const char *)file_server_html_start,
                           file_server_html_end - file_server_html_start);
}

// 列出目录
// req: [in] HTTP 请求
// return: =ESP_OK, 发送成功; 其他值, 已发送错误响应
static esp_err_t http_get_list(httpd_req_t *req)
{
    if (!io_sd_card_is_mounted())
    {
        return fs_send_err(req, "503 Service Unavailable", "SD 卡未挂载");
    }

    char raw[FS_PATH_MAX];
    if (!fs_get_query(req, "path", raw, sizeof(raw)))
    {
        strcpy(raw, "");
    }
    ESP_LOGI(TAG, "list req: path='%s'", raw);

    char rel[FS_PATH_MAX];
    fs_relpath(raw, rel, sizeof(rel));

    char *abs = fs_resolve(raw);
    if (!abs)
    {
        return fs_send_err(req, "400 Bad Request", "路径非法");
    }

    DIR *dir = opendir(abs);
    if (!dir)
    {
        ESP_LOGE(TAG, "list: opendir fail '%s' errno=%d", abs, errno);
        esp_err_t ret = fs_send_err(req,
                                    (errno == ENOENT) ? "404 Not Found" : "500 Internal Server Error",
                                    "打开目录失败");
        free(abs);
        return ret;
    }

    // 收集条目 (跳过系统目录, 如 Windows 的 System Volume Information)
    fs_entry_t *entries = NULL;
    size_t count = 0, cap = 0;
    struct dirent *de;
    struct stat st;
    while ((de = readdir(dir)) != NULL)
    {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
        {
            continue;
        }
        if (strcasecmp(de->d_name, "System Volume Information") == 0)
        {
            continue; // 不显示 Windows 系统卷信息目录
        }
        if (strlen(abs) + 1 + strlen(de->d_name) + 1 > FS_PATH_MAX)
        {
            continue; // 跳过超长条目
        }
        char full[FS_PATH_BUF];
        snprintf(full, sizeof(full), "%s/%s", abs, de->d_name);
        if (stat(full, &st) != 0)
        {
            continue;
        }
        if (count == cap)
        {
            cap = cap ? cap * 2 : 16;
            fs_entry_t *tmp = realloc(entries, cap * sizeof(fs_entry_t));
            if (!tmp)
            {
                free(entries);
                entries = NULL;
                count = 0;
                break;
            }
            entries = tmp;
        }
        fs_entry_t *e = &entries[count++];
        strlcpy(e->name, de->d_name, sizeof(e->name));
        e->is_dir = S_ISDIR(st.st_mode);
        e->size = e->is_dir ? 0 : (uint64_t)st.st_size;
        e->mtime = st.st_mtime;
    }
    closedir(dir);

    if (entries && count > 1)
    {
        qsort(entries, count, sizeof(fs_entry_t), fs_entry_cmp);
    }

    // 构造 json: {items:[{name,isDir,size,mtime,path}]}
    cJSON *root = cJSON_CreateObject();
    if (!root)
    {
        free(entries);
        free(abs);
        return fs_send_err(req, "500 Internal Server Error", "内存不足");
    }

    cJSON *arr = cJSON_AddArrayToObject(root, "items");
    if (arr)
    {
        for (size_t i = 0; i < count; i++)
        {
            cJSON *o = cJSON_CreateObject();
            if (!o)
            {
                break;
            }
            cJSON_AddStringToObject(o, "name", entries[i].name);
            cJSON_AddBoolToObject(o, "isDir", entries[i].is_dir);
            cJSON_AddNumberToObject(o, "size", (double)entries[i].size);
            cJSON_AddNumberToObject(o, "mtime", (double)entries[i].mtime);

            char epath[FS_PATH_BUF];
            if (rel[0])
            {
                snprintf(epath, sizeof(epath), "/%s/%s", rel, entries[i].name);
            }
            else
            {
                snprintf(epath, sizeof(epath), "/%s", entries[i].name);
            }
            cJSON_AddStringToObject(o, "path", epath);
            cJSON_AddItemToArray(arr, o);
        }
    }

    ESP_LOGI(TAG, "list: '%s' -> %u entries", abs, (unsigned)count);
    free(entries);
    free(abs);
    return fs_send_json(req, "200 OK", root);
}

// 下载文件
// req: [in] HTTP 请求
// return: =ESP_OK, 下载成功; 其他值, 下载失败 (已发送错误响应)
static esp_err_t http_get_download(httpd_req_t *req)
{
    if (!io_sd_card_is_mounted())
    {
        return fs_send_err(req, "503 Service Unavailable", "SD 卡未挂载");
    }

    char raw[FS_PATH_MAX];
    if (!fs_get_query(req, "path", raw, sizeof(raw)))
    {
        ESP_LOGE(TAG, "download: missing path param");
        return fs_send_err(req, "400 Bad Request", "缺少 path");
    }
    ESP_LOGI(TAG, "download req: path='%s'", raw);

    char *abs = fs_resolve(raw);
    if (!abs)
    {
        ESP_LOGE(TAG, "download: resolve fail '%s'", raw);
        return fs_send_err(req, "400 Bad Request", "路径非法");
    }
    ESP_LOGI(TAG, "download: resolve '%s'", abs);

    struct stat st;
    if (stat(abs, &st) != 0)
    {
        ESP_LOGE(TAG, "download: stat fail '%s' errno=%d", abs, errno);
        free(abs);
        return fs_send_err(req, "404 Not Found", "文件不存在");
    }
    if (S_ISDIR(st.st_mode))
    {
        ESP_LOGW(TAG, "download: is dir '%s'", abs);
        free(abs);
        return fs_send_err(req, "400 Bad Request", "不能下载文件夹");
    }

    FILE *fp = fopen(abs, "rb");
    if (!fp)
    {
        ESP_LOGE(TAG, "download: fopen fail '%s' errno=%d", abs, errno);
        free(abs);
        return fs_send_err(req, "500 Internal Server Error", "打开文件失败");
    }

    fs_set_content_type(req, abs);

    // 设置下载文件名 (rfc 5987, utf-8 安全)
    // 注意: httpd_resp_set_hdr 保存指针而非拷贝, 缓冲必须在发送期间保持有效
    char encoded[FS_NAME_MAX * 3 + 1];
    char cd_hdr[FS_NAME_MAX * 3 + 64];
    fs_percent_encode(fs_basename(abs), encoded, sizeof(encoded));
    snprintf(cd_hdr, sizeof(cd_hdr), "attachment; filename*=UTF-8''%s", encoded);
    httpd_resp_set_hdr(req, "Content-Disposition", cd_hdr);

    uint8_t *buf = malloc(FS_CHUNK);
    if (!buf)
    {
        fclose(fp);
        free(abs);
        return fs_send_err(req, "500 Internal Server Error", "内存不足");
    }

    ESP_LOGI(TAG, "download start: '%s' size=%lld", abs, (long long)st.st_size);

    esp_err_t ret = ESP_OK;
    size_t n;
    uint64_t sent = 0;
    while ((n = fread(buf, 1, FS_CHUNK, fp)) > 0)
    {
        esp_err_t e = httpd_resp_send_chunk(req, (char *)buf, n);
        if (e != ESP_OK)
        {
            ESP_LOGE(TAG, "download: send_chunk fail '%s' sent=%llu err=%d", abs, (unsigned long long)sent, e);
            ret = ESP_FAIL;
            break;
        }
        sent += n;
    }
    if (ret == ESP_OK)
    {
        ret = httpd_resp_send_chunk(req, NULL, 0); // 结束分块
        if (ret != ESP_OK)
        {
            ESP_LOGE(TAG, "download: end chunk fail '%s' err=%d", abs, ret);
        }
    }

    ESP_LOGI(TAG, "download end: '%s' sent=%llu/%lld err=%d", abs, (unsigned long long)sent, (long long)st.st_size, ret);

    free(buf);
    fclose(fp);
    free(abs);
    return ret;
}

// 磁盘空间
// req: [in] HTTP 请求
// return: =ESP_OK, 发送成功; 其他值, 已发送错误响应
static esp_err_t http_get_space(httpd_req_t *req)
{
    if (!io_sd_card_is_mounted())
    {
        return fs_send_err(req, "503 Service Unavailable", "SD 卡未挂载");
    }
    uint64_t total = 0, free_b = 0;
    if (io_sd_card_get_space(&total, &free_b) != ESP_OK)
    {
        return fs_send_err(req, "500 Internal Server Error", "获取空间失败");
    }
    ESP_LOGI(TAG, "space: total=%llu free=%llu", (unsigned long long)total, (unsigned long long)free_b);
    cJSON *root = cJSON_CreateObject();
    if (!root)
    {
        return fs_send_err(req, "500 Internal Server Error", "内存不足");
    }
    cJSON_AddNumberToObject(root, "used", (double)(total - free_b));
    cJSON_AddNumberToObject(root, "total", (double)total);
    return fs_send_json(req, "200 OK", root);
}

// 上传文件 (multipart/form-data, 字段名 file)
// req: [in] HTTP 请求
// return: =ESP_OK, 上传成功; 其他值, 上传失败 (已发送错误响应)
static esp_err_t http_post_upload(httpd_req_t *req)
{
    if (!io_sd_card_is_mounted())
    {
        return fs_send_err(req, "503 Service Unavailable", "SD 卡未挂载");
    }
    esp_err_t wp_ret = fs_check_write_protected(req);
    if (wp_ret != ESP_OK)
    {
        return wp_ret;
    }

    // 目标目录 (查询参数 path)
    char dir_raw[FS_PATH_MAX];
    if (!fs_get_query(req, "path", dir_raw, sizeof(dir_raw)))
    {
        strcpy(dir_raw, "");
    }
    char *dir_abs = fs_resolve(dir_raw);
    if (!dir_abs)
    {
        return fs_send_err(req, "400 Bad Request", "目录路径非法");
    }
    ESP_LOGI(TAG, "upload req: dir='%s' -> '%s'", dir_raw, dir_abs);

    // multipart boundary
    char boundary[FS_MP_MAX_BOUNDARY];
    if (!fs_mp_get_boundary(req, boundary, sizeof(boundary)))
    {
        free(dir_abs);
        return fs_send_err(req, "400 Bad Request", "缺少 multipart boundary");
    }
    char sep[FS_MP_MAX_BOUNDARY + 4];
    snprintf(sep, sizeof(sep), "\r\n--%s", boundary);

    // 读取 multipart 头部 (到 "\r\n\r\n"), 从中解析文件名
    fs_reader_t *rd = calloc(1, sizeof(fs_reader_t));
    char *hdr = malloc(FS_MP_HEADER_MAX);
    if (!rd || !hdr)
    {
        free(rd);
        free(hdr);
        free(dir_abs);
        return fs_send_err(req, "500 Internal Server Error", "内存不足");
    }
    size_t hdr_len = 0;
    if (!fs_read_part_header(req, rd, hdr, FS_MP_HEADER_MAX, &hdr_len))
    {
        free(rd);
        free(hdr);
        free(dir_abs);
        return fs_send_err(req, "400 Bad Request", "请求体格式非法");
    }

    char name[FS_NAME_MAX];
    if (!fs_parse_filename(hdr, name, sizeof(name)) || name[0] == '\0' ||
        strchr(name, '/') || strchr(name, '\\') || strstr(name, ".."))
    {
        free(rd);
        free(hdr);
        free(dir_abs);
        return fs_send_err(req, "400 Bad Request", "文件名非法");
    }

    // 完整目标路径
    if (strlen(dir_abs) + 1 + strlen(name) + 1 > FS_PATH_MAX)
    {
        free(rd);
        free(hdr);
        free(dir_abs);
        return fs_send_err(req, "400 Bad Request", "路径过长");
    }
    char full[FS_PATH_BUF];
    snprintf(full, sizeof(full), "%s/%s", dir_abs, name);
    free(dir_abs);
    ESP_LOGI(TAG, "upload: name='%s' -> '%s'", name, full);

    FILE *fp = fopen(full, "wb");
    if (!fp)
    {
        ESP_LOGE(TAG, "upload: fopen fail '%s' errno=%d", full, errno);
        free(rd);
        free(hdr);
        return fs_send_err(req, "500 Internal Server Error", "创建文件失败");
    }

    // 流式写入文件内容直到边界; 成功后丢弃剩余请求体
    bool ok = fs_write_part_data(req, rd, fp, sep, strlen(sep));
    fclose(fp);
    if (ok)
    {
        fs_drain(req, rd);
    }
    free(rd);
    free(hdr);

    if (!ok)
    {
        ESP_LOGW(TAG, "upload aborted: '%s' (client disconnected or timeout)", full);
        unlink(full); // 删除残片
        return fs_send_err(req, "500 Internal Server Error", "接收数据失败 (连接中断或超时)");
    }

    ESP_LOGI(TAG, "upload: %s", full);
    return fs_send_ok(req, NULL);
}

// 删除文件/文件夹 (批量)
// req: [in] HTTP 请求
// return: =ESP_OK, 删除成功; 其他值, 删除失败 (已发送错误响应)
static esp_err_t http_post_delete(httpd_req_t *req)
{
    if (!io_sd_card_is_mounted())
    {
        return fs_send_err(req, "503 Service Unavailable", "SD 卡未挂载");
    }
    esp_err_t wp_ret = fs_check_write_protected(req);
    if (wp_ret != ESP_OK)
    {
        return wp_ret;
    }

    cJSON *root = NULL;
    if (!fs_recv_json(req, &root))
    {
        return fs_send_err(req, "400 Bad Request", "请求体非法");
    }

    cJSON *arr = cJSON_GetObjectItem(root, "paths");
    if (!arr || !cJSON_IsArray(arr) || cJSON_GetArraySize(arr) == 0)
    {
        cJSON_Delete(root);
        return fs_send_err(req, "400 Bad Request", "缺少 paths");
    }
    ESP_LOGI(TAG, "delete req: n=%d", (int)cJSON_GetArraySize(arr));

    int fail = 0;
    cJSON *item;
    cJSON_ArrayForEach(item, arr)
    {
        if (!cJSON_IsString(item))
        {
            fail++;
            continue;
        }
        char *abs = fs_resolve(item->valuestring);
        if (!abs)
        {
            fail++;
            continue;
        }
        if (strcmp(abs, io_sd_card_get_mount_point()) == 0)
        {
            free(abs);
            fail++;
            continue;
        }
        if (!fs_delete_recursive(abs))
        {
            fail++;
        }
        free(abs);
    }
    cJSON_Delete(root);

    ESP_LOGI(TAG, "delete: fail=%d", fail);
    if (fail)
    {
        return fs_send_err(req, "500 Internal Server Error", "部分项目删除失败");
    }
    return fs_send_ok(req, NULL);
}

// 解析字串项
static const char *cjson_parse_string(cJSON *parent, const char *item_name)
{
    cJSON *item = cJSON_GetObjectItem(parent, item_name);
    if (!item || !cJSON_IsString(item))
    {
        ESP_LOGE(TAG, "parse str '%s' fail", item_name);
        return NULL;
    }
    return item->valuestring;
}

// 重命名
// req: [in] HTTP 请求
// return: =ESP_OK, 重命名成功; 其他值, 重命名失败 (已发送错误响应)
static esp_err_t http_post_rename(httpd_req_t *req)
{
    if (!io_sd_card_is_mounted())
    {
        return fs_send_err(req, "503 Service Unavailable", "SD 卡未挂载");
    }
    esp_err_t wp_ret = fs_check_write_protected(req);
    if (wp_ret != ESP_OK)
    {
        return wp_ret;
    }

    cJSON *root = NULL;
    if (!fs_recv_json(req, &root))
    {
        return fs_send_err(req, "400 Bad Request", "请求体非法");
    }
    const char *path = cjson_parse_string(root, "path");
    const char *new_name = cjson_parse_string(root, "newName");
    if (!path || !new_name)
    {
        cJSON_Delete(root);
        return fs_send_err(req, "400 Bad Request", "参数缺失");
    }
    if (new_name[0] == '\0' || strchr(new_name, '/') || strchr(new_name, '\\') || strstr(new_name, ".."))
    {
        cJSON_Delete(root);
        return fs_send_err(req, "400 Bad Request", "新文件名非法");
    }

    char *old_abs = fs_resolve(path);
    if (!old_abs)
    {
        cJSON_Delete(root);
        return fs_send_err(req, "400 Bad Request", "路径非法");
    }
    if (strcmp(old_abs, io_sd_card_get_mount_point()) == 0)
    {
        free(old_abs);
        cJSON_Delete(root);
        return fs_send_err(req, "400 Bad Request", "不允许重命名根目录");
    }

    char parent[FS_PATH_MAX];
    fs_dirname(old_abs, parent, sizeof(parent));

    if (strlen(parent) + 1 + strlen(new_name) + 1 > FS_PATH_MAX)
    {
        free(old_abs);
        cJSON_Delete(root);
        return fs_send_err(req, "400 Bad Request", "路径过长");
    }
    char new_abs[FS_PATH_BUF];
    snprintf(new_abs, sizeof(new_abs), "%s/%s", parent, new_name);
    ESP_LOGI(TAG, "rename: '%s' -> '%s'", old_abs, new_name);

    int r = rename(old_abs, new_abs);
    free(old_abs);
    cJSON_Delete(root);

    if (r != 0)
    {
        ESP_LOGE(TAG, "rename fail errno=%d", errno);
        const char *status = (errno == EEXIST || errno == ENOTEMPTY) ? "409 Conflict" : "500 Internal Server Error";
        return fs_send_err(req, status, "重命名失败");
    }
    return fs_send_ok(req, NULL);
}

// 新建文件夹
// req: [in] HTTP 请求
// return: =ESP_OK, 创建成功; 其他值, 创建失败 (已发送错误响应)
static esp_err_t http_post_mkdir(httpd_req_t *req)
{
    if (!io_sd_card_is_mounted())
    {
        return fs_send_err(req, "503 Service Unavailable", "SD 卡未挂载");
    }
    esp_err_t wp_ret = fs_check_write_protected(req);
    if (wp_ret != ESP_OK)
    {
        return wp_ret;
    }

    cJSON *root = NULL;
    if (!fs_recv_json(req, &root))
    {
        return fs_send_err(req, "400 Bad Request", "请求体非法");
    }
    const char *path = cjson_parse_string(root, "path");
    if (!path || path[0] == '\0')
    {
        cJSON_Delete(root);
        return fs_send_err(req, "400 Bad Request", "缺少目录名");
    }

    char *abs = fs_resolve(path);
    if (!abs)
    {
        cJSON_Delete(root);
        return fs_send_err(req, "400 Bad Request", "路径非法");
    }

    ESP_LOGI(TAG, "mkdir: '%s'", abs);
    int r = mkdir(abs, 0777);
    free(abs);
    cJSON_Delete(root);

    if (r != 0)
    {
        ESP_LOGE(TAG, "mkdir fail errno=%d", errno);
        const char *status = (errno == EEXIST) ? "409 Conflict" : "500 Internal Server Error";
        return fs_send_err(req, status, "创建文件夹失败");
    }
    return fs_send_ok(req, NULL);
}

// 移动文件/文件夹 (批量)
// req: [in] HTTP 请求
// return: =ESP_OK, 移动成功; 其他值, 移动失败 (已发送错误响应)
static esp_err_t http_post_move(httpd_req_t *req)
{
    if (!io_sd_card_is_mounted())
    {
        return fs_send_err(req, "503 Service Unavailable", "SD 卡未挂载");
    }
    esp_err_t wp_ret = fs_check_write_protected(req);
    if (wp_ret != ESP_OK)
    {
        return wp_ret;
    }

    cJSON *root = NULL;
    if (!fs_recv_json(req, &root))
    {
        return fs_send_err(req, "400 Bad Request", "请求体非法");
    }

    cJSON *arr = cJSON_GetObjectItem(root, "paths");
    const char *dest = cjson_parse_string(root, "dest");
    if (!arr || !cJSON_IsArray(arr) || cJSON_GetArraySize(arr) == 0 || !dest)
    {
        cJSON_Delete(root);
        return fs_send_err(req, "400 Bad Request", "参数缺失");
    }

    char *dst_dir = fs_resolve(dest);
    if (!dst_dir)
    {
        cJSON_Delete(root);
        return fs_send_err(req, "400 Bad Request", "目标路径非法");
    }

    struct stat st;
    if (stat(dst_dir, &st) != 0 || !S_ISDIR(st.st_mode))
    {
        free(dst_dir);
        cJSON_Delete(root);
        return fs_send_err(req, "400 Bad Request", "目标目录不存在");
    }
    ESP_LOGI(TAG, "move req: n=%d dest='%s'", (int)cJSON_GetArraySize(arr), dest);

    int fail = 0;
    cJSON *item;
    cJSON_ArrayForEach(item, arr)
    {
        if (!cJSON_IsString(item))
        {
            fail++;
            continue;
        }
        char *src = fs_resolve(item->valuestring);
        if (!src)
        {
            fail++;
            continue;
        }
        if (strcmp(src, io_sd_card_get_mount_point()) == 0)
        {
            free(src);
            fail++;
            continue;
        }

        const char *base = fs_basename(src);
        if (strlen(dst_dir) + 1 + strlen(base) + 1 > FS_PATH_MAX)
        {
            free(src);
            fail++;
            continue;
        }
        char dst[FS_PATH_BUF];
        snprintf(dst, sizeof(dst), "%s/%s", dst_dir, base);

        // 禁止移动到自己 / 移动到自己的子目录 (防止破坏目录结构)
        size_t src_len = strlen(src);
        if (strcmp(src, dst) == 0 ||
            (strncmp(dst, src, src_len) == 0 && dst[src_len] == '/'))
        {
            free(src);
            fail++;
            continue;
        }

        if (rename(src, dst) != 0)
        {
            fail++;
        }
        free(src);
    }
    free(dst_dir);
    cJSON_Delete(root);

    ESP_LOGI(TAG, "move: fail=%d", fail);
    if (fail)
    {
        return fs_send_err(req, "500 Internal Server Error", "部分项目移动失败");
    }
    return fs_send_ok(req, NULL);
}

// 配置
void io_sd_card_file_server_config(io_sd_card_file_svr_cfg_t *cfg)
{
    if (cfg)
    {
        self.cfg = *cfg;
        self.cfg.is_cfg = true;
    }
    else if (!self.cfg.is_cfg)
    {
        io_sd_card_file_svr_cfg_t cfg_default = IO_SD_CARD_FILE_SERVER_CFG_DEFAULT();
        self.cfg = cfg_default;
        self.cfg.is_cfg = true;
    }
}

// 启动文件服务器
esp_err_t io_sd_card_file_server_start(void)
{
    if (self.server)
    {
        ESP_LOGW(TAG, "already running");
        return ESP_OK;
    }

    // U盘模式运行中时, 禁止启动 file_server (避免与 USB 主机共享 FATFS 导致缓存不一致)
    if (sd_card_usb_msc_is_running())
    {
        ESP_LOGW(TAG, "usb msc running, refuse to start file_server");
        return ESP_ERR_INVALID_STATE;
    }

    if (!io_sd_card_is_mounted())
    {
        ESP_LOGE(TAG, "sd card not mounted");
        return ESP_ERR_INVALID_STATE;
    }

    // uri 表
    static const httpd_uri_t uri[] = {
        {.uri = "/favicon.ico", .method = HTTP_GET, .handler = http_favicon},
        {.uri = "/", .method = HTTP_GET, .handler = http_get_root},
        {.uri = "/api/list", .method = HTTP_GET, .handler = http_get_list},
        {.uri = "/api/download", .method = HTTP_GET, .handler = http_get_download},
        {.uri = "/api/space", .method = HTTP_GET, .handler = http_get_space},
        {.uri = "/api/upload", .method = HTTP_POST, .handler = http_post_upload},
        {.uri = "/api/delete", .method = HTTP_POST, .handler = http_post_delete},
        {.uri = "/api/rename", .method = HTTP_POST, .handler = http_post_rename},
        {.uri = "/api/mkdir", .method = HTTP_POST, .handler = http_post_mkdir},
        {.uri = "/api/move", .method = HTTP_POST, .handler = http_post_move},
    };

    // 配置
    io_sd_card_file_server_config(NULL);
    io_http_server_config_t server_cfg = {
        .base = &(self.cfg.httpd),
        .uris = uri,
        .uri_cnt = GET_ARR_ITEM_CNT(uri),
        .captive_portal_en = self.cfg.captive_portal_en, // 强制门户
    };

    ESP_LOGI(TAG, "start");
    return io_http_server_start(&server_cfg, &(self.server));
}

// 关闭文件服务器
esp_err_t io_sd_card_file_server_stop(void)
{
    ESP_LOGI(TAG, "close");
    esp_err_t ret = io_http_server_stop(self.server);
    self.server = NULL;
    // sd 卡的卸载/释放由 io_sd_card 监听任务统一管理, file_server 不负责

    return ret;
}

// 运行中
bool sd_card_file_server_is_running(void)
{
    return self.server ? true : false;
}

// 获取配置参数
const io_sd_card_file_svr_cfg_t *io_sd_card_file_server_get_cfg(void)
{
    return &(self.cfg);
}
