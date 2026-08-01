/**
 * @file ui_json.c
 */

/*********************
 *      INCLUDES
 *********************/

#include "ui_json.h"

#include <string.h>
#include <stdlib.h>

/**********************
 *  STATIC PROTOTYPES
 **********************/

static const char * skip_ws(const char * p);
static const char * skip_value(const char * p);
static const char * find_key(const char * obj, const char * key, size_t key_len);
static const char * find_index(const char * arr, uint32_t index);
static const char * resolve_path(const char * json, const char * path);
static bool copy_value(const char * v, char * buf, size_t size);
static int32_t parse_fixed(const char * s, int32_t scale, bool * ok);

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

bool ui_json_get_string(const char * json, const char * path, char * buf, size_t size)
{
    if(json == NULL || path == NULL || buf == NULL || size == 0) return false;

    const char * v = resolve_path(json, path);
    if(v == NULL) return false;
    return copy_value(v, buf, size);
}

bool ui_json_get_int(const char * json, const char * path, int32_t * out)
{
    int32_t v;
    if(!ui_json_get_fixed(json, path, 1, &v)) return false;
    if(out) *out = v;
    return true;
}

bool ui_json_get_fixed(const char * json, const char * path, int32_t scale, int32_t * out)
{
    char buf[48];
    if(!ui_json_get_string(json, path, buf, sizeof(buf))) return false;

    bool ok = false;
    int32_t v = parse_fixed(buf, scale, &ok);
    if(!ok) return false;
    if(out) *out = v;
    return true;
}

#if LV_USE_FLOAT
bool ui_json_get_float(const char * json, const char * path, float * out)
{
    char buf[48];
    if(!ui_json_get_string(json, path, buf, sizeof(buf))) return false;

    char * end = NULL;
    float v = strtof(buf, &end);
    if(end == buf) return false;
    if(out) *out = v;
    return true;
}
#endif

bool ui_csv_get(const char * csv, uint32_t row, uint32_t col, char * buf, size_t size)
{
    if(csv == NULL || buf == NULL || size == 0) return false;

    const char * p = csv;
    for(uint32_t r = 0; r < row; r++) {
        p = strchr(p, '\n');
        if(p == NULL) return false;
        p++;
    }

    for(uint32_t c = 0; c < col; c++) {
        const char * comma = strchr(p, ',');
        const char * nl    = strchr(p, '\n');
        if(comma == NULL || (nl && comma > nl)) return false;   /* 这一行没有这么多列 */
        p = comma + 1;
    }

    size_t len = 0;
    while(p[len] && p[len] != ',' && p[len] != '\n' && p[len] != '\r') len++;
    if(len >= size) len = size - 1;

    memcpy(buf, p, len);
    buf[len] = '\0';
    return true;
}

bool ui_csv_get_fixed(const char * csv, uint32_t row, uint32_t col, int32_t scale, int32_t * out)
{
    char buf[48];
    if(!ui_csv_get(csv, row, col, buf, sizeof(buf))) return false;

    bool ok = false;
    int32_t v = parse_fixed(buf, scale, &ok);
    if(!ok) return false;
    if(out) *out = v;
    return true;
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static const char * skip_ws(const char * p)
{
    while(*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    return p;
}

/** 跳过一个完整的 JSON 值（含嵌套），返回它后面的位置；出错返回 NULL */
static const char * skip_value(const char * p)
{
    p = skip_ws(p);

    if(*p == '"') {
        p++;
        while(*p && *p != '"') {
            if(*p == '\\' && p[1]) p++;
            p++;
        }
        return *p ? p + 1 : NULL;
    }

    if(*p == '{' || *p == '[') {
        char open  = *p;
        char close = (open == '{') ? '}' : ']';
        int depth  = 0;
        while(*p) {
            if(*p == '"') {                 /* 字符串里的括号不算 */
                p++;
                while(*p && *p != '"') {
                    if(*p == '\\' && p[1]) p++;
                    p++;
                }
                if(*p == '\0') return NULL;
            }
            else if(*p == open) depth++;
            else if(*p == close) {
                depth--;
                if(depth == 0) return p + 1;
            }
            p++;
        }
        return NULL;
    }

    /* number / true / false / null */
    while(*p && *p != ',' && *p != '}' && *p != ']' && *p != ' ' &&
          *p != '\n' && *p != '\r' && *p != '\t') p++;
    return p;
}

/** 在对象里找某个键，返回值的起始位置 */
static const char * find_key(const char * obj, const char * key, size_t key_len)
{
    obj = skip_ws(obj);
    if(*obj != '{') return NULL;
    obj++;

    while(*obj) {
        obj = skip_ws(obj);
        if(*obj == '}') return NULL;
        if(*obj != '"') return NULL;

        const char * name = obj + 1;
        const char * name_end = name;
        while(*name_end && *name_end != '"') {
            if(*name_end == '\\' && name_end[1]) name_end++;
            name_end++;
        }
        if(*name_end != '"') return NULL;

        obj = skip_ws(name_end + 1);
        if(*obj != ':') return NULL;
        obj++;

        size_t name_len = (size_t)(name_end - name);
        if(name_len == key_len && strncmp(name, key, key_len) == 0) {
            return skip_ws(obj);
        }

        obj = skip_value(obj);
        if(obj == NULL) return NULL;
        obj = skip_ws(obj);
        if(*obj == ',') obj++;
    }
    return NULL;
}

/** 在数组里找第 index 个元素 */
static const char * find_index(const char * arr, uint32_t index)
{
    arr = skip_ws(arr);
    if(*arr != '[') return NULL;
    arr++;

    for(uint32_t i = 0;; i++) {
        arr = skip_ws(arr);
        if(*arr == ']' || *arr == '\0') return NULL;
        if(i == index) return arr;

        arr = skip_value(arr);
        if(arr == NULL) return NULL;
        arr = skip_ws(arr);
        if(*arr == ',') arr++;
    }
}

/** 按 "a.b[2].c" 逐段下钻 */
static const char * resolve_path(const char * json, const char * path)
{
    const char * cur = skip_ws(json);
    const char * p   = path;

    while(*p) {
        if(*p == '.') {
            p++;
            continue;
        }

        if(*p == '[') {
            p++;
            uint32_t idx = 0;
            if(*p < '0' || *p > '9') return NULL;
            while(*p >= '0' && *p <= '9') {
                idx = idx * 10 + (uint32_t)(*p - '0');
                p++;
            }
            if(*p != ']') return NULL;
            p++;

            cur = find_index(cur, idx);
            if(cur == NULL) return NULL;
            continue;
        }

        const char * seg = p;
        while(*p && *p != '.' && *p != '[') p++;

        cur = find_key(cur, seg, (size_t)(p - seg));
        if(cur == NULL) return NULL;
    }

    return cur;
}

/** 把一个 JSON 值抄进缓冲区，字符串去掉引号并处理常见转义 */
static bool copy_value(const char * v, char * buf, size_t size)
{
    size_t n = 0;

    if(*v == '"') {
        v++;
        while(*v && *v != '"' && n + 1 < size) {
            if(*v == '\\' && v[1]) {
                v++;
                switch(*v) {
                    case 'n':
                        buf[n++] = '\n';
                        break;
                    case 't':
                        buf[n++] = '\t';
                        break;
                    case 'r':
                        buf[n++] = '\r';
                        break;
                    case 'u':
                        /* 不做 Unicode 展开，原样留个占位符 */
                        buf[n++] = '?';
                        if(v[1] && v[2] && v[3] && v[4]) v += 4;
                        break;
                    default:
                        buf[n++] = *v;
                        break;
                }
                v++;
            }
            else {
                buf[n++] = *v++;
            }
        }
        buf[n] = '\0';
        return true;
    }

    const char * end = skip_value(v);
    if(end == NULL) return false;

    size_t len = (size_t)(end - v);
    if(len >= size) len = size - 1;
    memcpy(buf, v, len);
    buf[len] = '\0';
    return len > 0;
}

/**
 * 把 "21.53" 之类解析成定点整数，不依赖 float。
 * scale = 100 时 "21.53" -> 2153。
 */
static int32_t parse_fixed(const char * s, int32_t scale, bool * ok)
{
    if(ok) *ok = false;
    if(scale <= 0) scale = 1;

    while(*s == ' ') s++;

    int32_t sign = 1;
    if(*s == '-') {
        sign = -1;
        s++;
    }
    else if(*s == '+') s++;

    bool any = false;
    int64_t whole = 0;
    while(*s >= '0' && *s <= '9') {
        whole = whole * 10 + (*s - '0');
        s++;
        any = true;
        if(whole > 100000000LL) return 0;    /* 明显超范围，直接放弃 */
    }

    int64_t result = whole * scale;

    if(*s == '.') {
        s++;
        int32_t div = scale;
        while(*s >= '0' && *s <= '9' && div > 1) {
            div /= 10;
            result += (int64_t)(*s - '0') * div;
            s++;
            any = true;
        }
        while(*s >= '0' && *s <= '9') s++;   /* 多余的小数位丢掉 */
    }

    if(!any) return 0;
    if(ok) *ok = true;
    return (int32_t)(sign * result);
}
