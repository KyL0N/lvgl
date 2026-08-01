# 桌面示例 —— 一个真的窗口管理器

这个示例存在的目的是回答一个问题：**响应式该用在哪、不该用在哪。**

窗口管理天然包含两类状态，把它们混为一谈是这类系统写崩的主因。
所以这里做的不是"能显示几个方框"，而是拖拽、缩放、层级、焦点、
最小化/最大化/还原、边缘贴合、多实例都齐全的窗口管理，外观按 macOS 来。

## 一条线：离散走响应式，连续不走

| | 例子 | 走哪条路 | 为什么 |
|---|---|---|---|
| **离散** | 开/关、最小化、最大化、贴边、焦点、层级、布局模式 | `lv_subject_t` → 声明式绑定 | 变化不频繁，收益是零胶水代码 |
| **连续** | 拖拽/缩放过程中的逐帧坐标 | 直接 `lv_obj_set_pos()`，**不经过 subject** | 60fps 走观察者链纯属浪费，还会和布局打架 |

衔接点只有一处：松手时把最终几何 commit 回模型
（`desk_wm_set_frame()` → `desk_wm_geom_rev++`），观察者再把模型几何写回控件。
因为此刻两者已经一致，不会有跳变 —— 这条性质有断言把守：

```c
mouse_move(grab_x, grab_y); mouse_down();
mouse_move(grab_x + 120, grab_y + 60);
CHECK_INT(desk_wm_get(w2)->frame.x1, before.x1);       /* 拖拽期间模型纹丝不动 */
CHECK_INT(live.x1, before.x1 + 120);                   /* 但控件跟着手走了 */
mouse_up();
CHECK_INT(desk_wm_get(w2)->frame.x1, before.x1 + 120); /* 松手才 commit */
check_shell_matches_model(w2, "after drag commit");    /* 逐字段相等 = 没跳 */
```

这段是走真的 `lv_indev` 的：`lv_indev_get_vect()` 拿的是 LVGL 自己算出来的位移，
直接发事件绕不过去。

## 文件

| 文件 | 职责 |
|---|---|
| `desk_wm.h/.c` | 窗口管理逻辑。**不认识任何 LVGL 控件**，只用 `lv_subject_t` 对外说话，可脱离界面单测 |
| `desk_wm_view.c` | 窗口壳池、几何/层级观察者、拖拽与八向缩放、交通灯、动画 |
| `desk_chrome.c` | 壁纸、菜单栏、Dock |
| `desk_apps.c` | 窗口里装的应用内容 |
| `desk_theme.h/.c` | 设计系统：颜色、排版、尺寸、动效四类 token 的唯一出处 |
| `desktop_vm.c` | 只剩数据：天气、行情、系统、设置 |
| `desktop_view.c` | 装配，外加"屏幕尺寸 → 工作区"那根线 |

## 跑起来

```bash
cmake -S ui_mvvm -B build/ui_mvvm && cmake --build build/ui_mvvm -j

# 离线（用内置 fixture，不联网）
./build/ui_mvvm/ui_desktop_shot out ui_mvvm/desktop/fixtures

# 联网（真的去请求 Open-Meteo / Stooq，需要 curl）
./build/ui_mvvm/ui_desktop_shot out
```

导出九张 BMP：默认桌面 / 拖拽中带贴边预览 / 左右分屏 / 四宫格 /
单窗口最大化 / 启动器弹窗 / 换成 800×480 / 浅色外观 / 换成紫色强调色。仓库里带了一个 BMP→PNG 的小脚本，
用 Python 标准库即可，无需 Pillow。

## 主题：照着 macOS 的设计系统做

散落的十六进制颜色和随手写的数字收敛成了一个主题，分层照搬 macOS 的做法，
因为那套做法解决的正是这里的问题。

**1. 颜色按角色命名，不按颜色命名。** 不是 `DESK_GRAY_70`，而是
`DESK_COLOR_LABEL_SECONDARY`。角色名说的是"这段文字在信息层级里排第几"，
换外观时它照样成立；而"灰色 70%"在浅色外观下就成了错的。文字三级、表面六层，
对应 macOS 的 `labelColor` / `secondaryLabelColor` / `windowBackgroundColor` 那一套。

**2. 同一个 token 在明暗两套外观下解析成不同的值**（macOS 的 dynamic color）。
调用方永远只说角色。

**3. 强调色是用户可选的**，6 种，取自 macOS 的"高亮颜色"，且深色外观下用更亮的一档。

**4. 样式是共享的 `lv_style_t`，不是逐控件设的局部样式。**
这是能不能真正换肤的分水岭：

```
局部样式（DSL 的 .bg / .color）  建树时写死  ->  换外观得重建整棵树
共享样式（DSL 的 .style）        改一次 + report_style_change  ->  所有控件当场更新
```

所以换外观**不重建任何控件**：窗口位置、滚动位置、正在跑的请求、已填好的数据全都留着。
代价就是 `rebuild_styles()` 那一个函数。

`desk_theme_init()` 还会用当前强调色重跑一次 `lv_theme_default_init()`。
不做这一步的话，强调色只能改到主题自己管的那些控件，而开关、滑杆、普通按钮
仍然是 LVGL 默认的蓝 —— 一个只改一半的强调色比不改更难看。

### 两个坑

- **DSL 的 `.bg` / `.color` 是局部样式，优先级高于 `.style`。** 同一个属性不要两边都写，
  否则那一处换肤时不会动。这类错误不会报错，只会安静地不生效。
- **挂了 `.style` 的容器不再被 DSL 强制透明**（否则共享样式会被盖掉），
  于是 LVGL 默认主题的边框和内边距还在，样式得自己清掉 —— 壁纸就因为这个
  平白缩进过几个像素，工作区跟着错位。

## 响应式在这里的四处发力

1. **工作区随屏幕变化**（最有说服力的一条）。观察 `ui_screen_h` → 减掉菜单栏和 Dock
   → `desk_wm_set_workarea()` → 所有窗口重新归位。改分辨率后没有窗口会跑到屏幕外，
   而实现它只有 `desktop_view.c` 里那十来行，没有 resize 回调链，也没有手动遍历窗口。
2. **尺寸全部 token 化**，一律走 `UI_SP()`。
3. **布局模式**是一个状态：自由浮动 / 左右分屏 / 四宫格。设置窗口里那三个按钮
   用 `.disable_if` 把当前生效的那个灰掉 —— "选中态"不需要额外状态，
   它本来就是 layout 的一个函数。
4. **窄工作区新窗口默认最大化**（`DESK_NARROW_W`），手机上浮动窗口没有意义。

外观和强调色也是同一套机制：它们是状态，设置窗口里的开关和色板直接绑上去，
中间没有一行"记得刷新界面"的代码。选中的那一格自己会套上环 ——
"谁被选中"是 `desk_accent` 的函数，不需要额外状态。

## 几处值得一看的取舍

- **几何钳制分两档。** 用户拖出屏幕是正常操作，只保证留 `DESK_WIN_KEEP_VISIBLE`
  像素能抓回来；而分辨率变小把窗口甩到屏幕外则纯粹是 bug —— 用户什么都没做，
  窗口却自己跑了。所以 `set_workarea` 走的是"整个挪回来"那一档。
  合并这两档会二选一地坏掉：要么拖不到边，要么改分辨率丢窗口。
- **窗口壳是预建常驻的，不随开关窗增删。** `UI_FOR` 只监听数量，关一个开一个时
  数量不变就不会重建；而且重建会丢掉窗口内容的状态。固定壳池 + 每窗口一个布尔状态
  两个问题都没有：最小化只是把壳藏起来，滚动位置、正在跑的请求、已填好的数据全都还在。
- **"某个应用是否在运行"放在 `desk_wm` 里，不放在 Dock 里。** 那是窗口管理的事实，
  Dock 只是恰好第一个用到它的人。于是运行指示点就是一句 `.show_when`。
- **聚焦借用 `LV_STATE_USER_1`。** LVGL 没有"窗口焦点"这种状态位，
  绑一个用户位之后，聚焦/失焦的配色差异全部交给样式系统，回调里一个 `set_style` 都没有。
- **`ui_http.c` 用 fork+execvp，不用 `popen`。** popen 会经过 `/bin/sh`，
  URL 里的 `&`（查询参数必需）、`^`（`^spx` 这类代码）就成了注入面。
- **ViewModel 的全局状态必须加前缀。** `UI_SUBJECT_INT(name)` 定义的是全局变量，
  这个示例的状态全部叫 `desk_*`，否则会和 `demo/` 里的 `vm_*` 撞名（真撞过）。

## 真实数据

两个免费、无需 API key 的公开接口，各代表一类解析：

| 数据 | 接口 | 格式 | 解析 |
|---|---|---|---|
| 天气 | Open-Meteo `/v1/forecast` | JSON | `ui_json_get_fixed(body, "current.temperature_2m", 10, &v)` |
| 行情 | Stooq `/q/l/?s=...&e=csv` | CSV | `ui_csv_get_fixed(csv, 1, 6, 100, &close)` |

四个标的是四个并发请求，各写各的状态，谁先回来谁先显示。
**解析属于 ViewModel，不属于 View** —— View 里看不到一行 JSON。

同一个应用开两个窗口时，两份界面读的是同一份数据，各自独立滚动、独立刷新，
而数据层完全不知道自己被显示了几次。

### 离线 fixture

`ui_http_set_fixture_dir()` 之后，所有请求改从本地文件读，文件名是 URL 的
FNV-1a 哈希。这样没有网络也能跑通整条链路，CI 里也能断言解析结果。
要加新接口，先算文件名：

```c
char name[32];
ui_http_fixture_name("https://...", name, sizeof(name));   /* -> "cfc07e47.txt" */
```

## 已知限制

- **真毛玻璃做不到。** 软件渲染器没有模糊（只有默认关闭的 nanovg 有）。
  vibrancy 用"95% 不透明的窗口 + 有渐变的壁纸"近似 —— 渐变保证透上来的颜色
  随位置变化，这是模糊在观感上的主要贡献。实测窗口下面的东西透上来大约 4%，
  是能看出一点点的。
- **genie 曲线变形做不到。** 需要网格变形，LVGL 只有仿射变换。
  最小化用 scale + translate + fade 飞向 Dock 图标来近似。
- **没有光标形状切换。** LVGL 无此 API，八向缩放热区只能靠按下时的高亮提示。
- **hover 效果在无头测试里覆盖不到。** `LV_EVENT_HOVER_OVER/LEAVE` 由指针设备驱动，
  交通灯显符号和 Dock 放大只能靠截图和人眼确认，断言只覆盖它们背后的状态变化。
- **8 个窗口壳全部常驻内存。** 嵌入式上真要省内存得做壳回收，本方案不做，
  但 `DESK_WIN_MAX` 可调。
- **只有一个 `lv_display`。** 多显示器需要把 `ui_responsive` 的状态改成每屏一份；
  主题重跑 `lv_theme_default_init()` 时也只认默认显示器。
- **`lv_obj_report_style_change()` 刷不到顶层。** 它只遍历 display 的 `screens[]`，
  而 `lv_layer_top()` 是 display 上另外一个成员，不在那个数组里 ——
  挂在顶层的弹窗得主题自己补一遍，否则换外观时弹窗会保持旧配色。
- 砍掉 Windows / 手机两套外壳之后，"一份 ViewModel 三种外壳"这个演示没有了。
  响应式改由上面那四条来承载 —— 用得更少，但更实。
