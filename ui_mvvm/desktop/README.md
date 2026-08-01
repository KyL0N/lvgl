# 桌面示例 —— 一份 ViewModel，三种外壳

这个示例存在的唯一目的：把"响应式 + MVVM"的收益放大到肉眼可见。

屏幕宽度一变，**整个交互范式**就换掉 —— 不是缩放，不是隐藏几个元素，
而是从 macOS 换成 Windows 再换成手机。而 ViewModel 一个字节都不用改：
窗口开着的还开着，天气数据还在，正在跑的 HTTP 请求也不受影响。

| 档位 | 外壳 | 特征 |
|---|---|---|
| LG ≥1024 | macOS | 顶部菜单栏 + 底部 Dock + **自由浮动、可重叠**的窗口 |
| MD 768–1023 | Windows | 底部任务栏（带文字、聚焦高亮）+ **平铺**窗口 |
| XS/SM <768 | 手机 | 没有窗口概念：全屏单应用 + 底部图标标签栏 |

切换靠一段代码：

```c
UI_MATCH(&ui_screen_class, .w = UI_FILL, .h = UI_FILL) {
    UI_CASE(UI_SCREEN_XS, phone_shell)
    UI_CASE(UI_SCREEN_SM, phone_shell)
    UI_CASE(UI_SCREEN_MD, windows_shell)
    UI_DEFAULT(macos_shell)
}
```

## 跑起来

```bash
cmake -S ui_mvvm -B build/ui_mvvm && cmake --build build/ui_mvvm -j

# 离线（用内置 fixture，不联网）
./build/ui_mvvm/ui_desktop_shot out ui_mvvm/desktop/fixtures

# 联网（真的去请求 Open-Meteo / Stooq，需要 curl）
./build/ui_mvvm/ui_desktop_shot out
```

会在 `out/` 下导出四张 BMP：三种外壳各一张，加一张启动器弹窗。
仓库里带了一个 BMP→PNG 的小脚本，用 Python 标准库即可，无需 Pillow。

## 真实数据

两个免费、无需 API key 的公开接口，各代表一类解析：

| 数据 | 接口 | 格式 | 解析 |
|---|---|---|---|
| 天气 | Open-Meteo `/v1/forecast` | JSON | `ui_json_get_fixed(body, "current.temperature_2m", 10, &v)` |
| 行情 | Stooq `/q/l/?s=...&e=csv` | CSV | `ui_csv_get_fixed(csv, 1, 6, 100, &close)` |

四个标的是**四个并发请求**，各写各的状态，谁先回来谁先显示。

数据链路完全走的是既有机制，没有为"联网"新增任何概念：

```
点刷新 → ui_http_get() → 后台线程 fork+execvp("curl")
       → 线程安全队列投递回 UI 线程 → 写进字符串状态
       → ViewModel 的 observer 就地解析成结构化状态
       → 界面自动刷新（UI_MATCH 切 加载中/结果/失败）
```

**解析属于 ViewModel，不属于 View。** View 里看不到一行 JSON。

## 值得一看的几处

- **`ui_http.c` 用 fork+execvp，不用 `popen`。** popen 会经过 `/bin/sh`，
  URL 里的 `&`（查询参数必需）、`^`（`^spx` 这类代码）就成了注入面。
  execvp 直接传 argv，shell 元字符没有任何意义。
- **窗口用 `.show_when` 而不是增删节点。** 关掉再打开，位置和滚动位置都还在。
  每个应用一个布尔状态，窗口数是从这四个布尔派生的计算属性。
- **`desktop_theme.h` 是设计 token。** 颜色有语义名字，字号按档位选 ——
  后者弥补了 `UI_SP()` 缩放不了字体的短板（LVGL 字体是预编译位图）。
- **每种外壳各自设 `ui_responsive_set_design_width()`。**
  拿一个 1280 的基准线性缩到 360，一切会变成 28% 大小 —— 那不叫响应式。
  跨档位的差异交给断点，档位内部才用 `UI_SP` 微调。
- **ViewModel 的全局状态必须加前缀。** `UI_SUBJECT_INT(name)` 定义的是全局变量，
  这个示例的状态全部叫 `desk_*`，否则会和 `demo/` 里的 `vm_*` 撞名（真撞过）。

## 离线 fixture

`ui_http_set_fixture_dir()` 之后，所有请求改从本地文件读，文件名是 URL 的
FNV-1a 哈希。这样没有网络也能跑通整条链路，CI 里也能断言解析结果。
`fixtures/` 里的内容是按两个接口的文档格式手写的。

要加新的接口，先算文件名：

```c
char name[32];
ui_http_fixture_name("https://...", name, sizeof(name));   /* -> "cfc07e47.txt" */
```

## 局限

- **窗口不能拖动、不能改大小。** 位置是每种外壳写死的。要做拖拽得在标题栏上处理
  `LV_EVENT_PRESSING` 并改坐标，那是纯 LVGL 的活，和本层的架构无关，就没做进来。
- **只有一个 `lv_display`。** 多显示器需要把 `ui_responsive` 的状态改成每屏一份。
- **`vm_uptime` / `vm_accent` 声明了但没接上界面**，留作扩展点。
- **弹窗切换没有动画**，`UI_MATCH` 是硬切。
