/**
 * @file ui_http.c
 */

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

/*********************
 *      INCLUDES
 *********************/

#include "ui_http.h"

#if UI_ASYNC_ENABLE

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

/**********************
 *  STATIC PROTOTYPES
 **********************/

static int32_t curl_backend(const char * url, char * buf, size_t size);
static int32_t fixture_backend(const char * url, char * buf, size_t size);
static void http_work(ui_async_task_t * task);
static void http_done(ui_async_task_t * task);
static bool url_is_safe(const char * url);

/**********************
 *  STATIC VARIABLES
 **********************/

static ui_http_backend_t backend = curl_backend;
static char fixture_dir[256];

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

ui_async_task_t * ui_http_get(const char * url, lv_subject_t * out, lv_subject_t * state)
{
    if(url == NULL) return NULL;

    if(!url_is_safe(url)) {
        LV_LOG_WARN("ui_http_get: refusing suspicious URL");
        if(state) lv_subject_set_int(state, UI_ASYNC_ERROR);
        return NULL;
    }

    size_t len = strlen(url) + 1;
    char * url_copy = malloc(len);
    if(url_copy == NULL) return NULL;
    memcpy(url_copy, url, len);

    ui_async_task_t * task = ui_async_run(&(const UI_AsyncProps) {
        .work = http_work,
        .done = http_done,
        .user_data = url_copy,
        .state = state,
        .result_subject = out,
    });

    if(task == NULL) free(url_copy);
    return task;
}

void ui_http_set_backend(ui_http_backend_t cb)
{
    backend = cb ? cb : curl_backend;
}

void ui_http_set_fixture_dir(const char * dir)
{
    if(dir == NULL) {
        fixture_dir[0] = '\0';
        backend = curl_backend;
        return;
    }
    lv_strlcpy(fixture_dir, dir, sizeof(fixture_dir));
    backend = fixture_backend;
}

void ui_http_fixture_name(const char * url, char * buf, size_t size)
{
    /* FNV-1a：只是给 URL 一个稳定的短文件名，不是安全哈希 */
    uint32_t h = 2166136261u;
    for(const char * p = url; *p; p++) {
        h ^= (uint8_t)*p;
        h *= 16777619u;
    }
    lv_snprintf(buf, size, "%08x.txt", h);
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

/**
 * 只做基本合理性检查。真正的注入防护不靠这里 —— 见 curl_backend()，
 * 它用 fork+execvp 直接把 URL 当成一个 argv 元素传给 curl，根本不经过 shell，
 * 所以 `&` `?` `^` 这些 URL 里必需的字符可以正常通过。
 */
static bool url_is_safe(const char * url)
{
    if(strncmp(url, "http://", 7) != 0 && strncmp(url, "https://", 8) != 0) return false;

    for(const char * p = url; *p; p++) {
        unsigned char c = (unsigned char)*p;
        /* 控制字符和空白不该出现在 URL 里，出现了多半是拼错了 */
        if(c <= 0x20 || c == 0x7F) return false;
    }
    return true;
}

/**
 * 工作线程：fork + execvp 调 curl，把响应体读回来。
 *
 * 特意不用 popen()：那会经过 /bin/sh，URL 里的字符就成了注入面。
 * execvp 直接传 argv，shell 元字符没有任何意义。
 */
static int32_t curl_backend(const char * url, char * buf, size_t size)
{
    char timeout[16];
    lv_snprintf(timeout, sizeof(timeout), "%d", UI_HTTP_TIMEOUT_S);

    int fds[2];
    if(pipe(fds) != 0) return -1;

    pid_t pid = fork();
    if(pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return -1;
    }

    if(pid == 0) {
        /* 子进程：stdout 接到管道，stderr 丢掉 */
        close(fds[0]);
        dup2(fds[1], STDOUT_FILENO);
        close(fds[1]);

        int devnull = open("/dev/null", O_WRONLY);
        if(devnull >= 0) {
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }

        /* -f: HTTP 错误码 -> 非零退出；-s: 不打进度条 */
        char * const argv[] = {
            (char *)"curl", (char *)"-fsS", (char *)"--max-time", timeout,
            (char *)"--compressed", (char *)url, NULL
        };
        execvp("curl", argv);
        _exit(127);                     /* execvp 失败才会走到这里 */
    }

    close(fds[1]);

    size_t len = 0;
    while(len + 1 < size) {
        ssize_t n = read(fds[0], buf + len, size - 1 - len);
        if(n <= 0) break;
        len += (size_t)n;
    }
    buf[len] = '\0';
    close(fds[0]);

    int status = 0;
    while(waitpid(pid, &status, 0) < 0) {
        /* 被信号打断就重试 */
    }

    if(!WIFEXITED(status) || WEXITSTATUS(status) != 0) return -1;
    return (int32_t)len;
}

/** 离线模式：从本地文件读，用于测试和没网时的演示 */
static int32_t fixture_backend(const char * url, char * buf, size_t size)
{
    char name[32];
    ui_http_fixture_name(url, name, sizeof(name));

    char path[320];
    lv_snprintf(path, sizeof(path), "%s/%s", fixture_dir, name);

    FILE * fp = fopen(path, "rb");
    if(fp == NULL) return -1;

    size_t len = fread(buf, 1, size - 1, fp);
    buf[len] = '\0';
    fclose(fp);
    return (int32_t)len;
}

static void http_work(ui_async_task_t * task)
{
    const char * url = ui_async_get_user_data(task);

    char * body = malloc(UI_HTTP_MAX_BODY);
    if(body == NULL) {
        ui_async_fail(task, -1, "out of memory");
        return;
    }
    body[0] = '\0';

    int32_t len = backend(url, body, UI_HTTP_MAX_BODY);
    if(len < 0) ui_async_fail(task, -1, "request failed");
    else ui_async_set_result(task, body);

    free(body);
}

static void http_done(ui_async_task_t * task)
{
    free(ui_async_get_user_data(task));
}

#endif /*UI_ASYNC_ENABLE*/
