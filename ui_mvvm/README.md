# ui_mvvm —— 在 LVGL 上做响应式 UI 与 MVVM

一套构建在 **LVGL 9 Observer** 之上的声明式 / 响应式 UI 层。目标是把这样的代码：

```c
/* 流水线式：句柄满天飞，刷新靠手动 */
lv_obj_t * card = lv_obj_create(parent);
lv_obj_set_size(card, LV_PCT(100), LV_SIZE_CONTENT);
lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
lv_obj_t * title = lv_label_create(card);
lv_label_set_text(title, "CPU");
lv_obj_t * value = lv_label_create(card);        /* 必须存起来 */
lv_obj_align(value, LV_ALIGN_TOP_RIGHT, 0, 0);
...
/* 控制器里某处 */
void on_cpu_changed(int v) {
    lv_label_set_text_fmt(g_ui.cpu_value, "%d%%", v);   /* 手动同步，句柄可能已悬空 */
    lv_bar_set_value(g_ui.cpu_bar, v, LV_ANIM_ON);
}
```

变成这样：

```c
/* 声明式：结构即缩进，刷新由状态驱动 */
UI_CARD(.title = "CPU") {
    UI_LABEL(.bind = &vm_cpu, .fmt = "%d%%");
    UI_BAR(.bind = &vm_cpu, .max = 100, .w = UI_FILL);
}
/* 没有控制器，没有句柄。lv_subject_set_int(&vm_cpu, 42) 就是全部 */
```

这是一个**纯 add-on 层**：不修改 LVGL 一行代码，六个头文件加六个 `.c` 拷进工程即可用。

## 五分钟上手

**只有三条规则，读完就能看懂任何用本层写的界面。**

### 规则 1：缩进就是控件树

容器宏后面跟 `{ }`，里面写子控件。没有 `parent` 参数 —— 父容器由缩进决定。

```c
UI_SCREEN(lv_screen_active()) {
    UI_VBOX(.pad = 16, .gap = 8) {      // 竖着排
        UI_LABEL(.text = "Wi-Fi");
        UI_HBOX(.gap = 8) {             // 横着排
            UI_LABEL(.text = "SSID", .grow = 1);
            UI_LABEL(.text = "lab-2.4G");
        }
    }
}
```

### 规则 2：`.bind` 表示"这里显示的值来自哪个状态"

绑定之后，改状态就等于改界面。**没有 `set_text`，也不需要保存控件句柄。**

```c
UI_LABEL(.bind = &vm_temp, .fmt = "%d °C");   // 显示 vm_temp
UI_BAR(.bind = &vm_temp, .max = 100);         // 同一个状态，两个控件
UI_SLIDER(.bind = &vm_volume);                // 双向：拖动会写回状态

lv_subject_set_int(&vm_temp, 42);             // 上面两个控件同时刷新
```

反过来，"点一下改状态"也是属性，不用写事件回调：

```c
UI_BUTTON(.text = "Settings", .click_set = &vm_page, .click_value = PAGE_SETTINGS);
UI_SWITCH(.bind = &vm_wifi);                  // 拨动直接写 vm_wifi
```

### 规则 3：什么时候显示什么，也交给状态

```c
UI_ROW(.label = "SSID", .show_when = &vm_wifi);          // 状态为真时才显示
UI_BUTTON(.text = "Send", .disable_when = &vm_busy);     // 忙的时候自动置灰

UI_MATCH(&vm_state) {                                    // 一个状态 -> 多种界面
    UI_CASE(STATE_IDLE,    idle_view)
    UI_CASE(STATE_LOADING, loading_view)
    UI_CASE(STATE_OK,      result_view)
    UI_DEFAULT(error_view)
}

UI_FOR(.count = &vm_log_count, .item_render = log_item); // 列表：只维护条数
```

**"这块地方有多大"也是状态**，所以自适应布局用的是同一套写法。
参照的是**组件被分到的那块地方**，不是整块屏幕：

```c
ui_responsive_init(NULL);

UI_VBOX(.w = UI_PCT(40), .query = 1) {          // 这个盒子成为参照物
    UI_GAUGE(.show_from = UI_MD);               // 容器够宽才显示，实时
    UI_STACK(.breakpoint = UI_SIZE_SM) { ... }  // 容器窄则竖排、宽则横排，实时
    UI_VBOX(.pad = UI_RV(8, 12, 16, 24),        // 按容器档位取值
            .gap = UI_DP(12)) { ... }           // 按 UI 缩放走
}
```

### 一个完整的可运行文件

```c
#include "ui_mvvm.h"

/* --- ViewModel：界面能看到的一切都在这里 --- */
UI_SUBJECT_INT(vm_count);
UI_SUBJECT_INT(vm_busy);

void vm_init(void)
{
    UI_SUBJECT_INT_INIT(vm_count, 0);
    UI_SUBJECT_INT_INIT(vm_busy, 0);
}

/* --- View：没有一个 lv_obj_t* 变量 --- */
void my_screen(lv_obj_t * scr)
{
    UI_SCREEN(scr) {
        UI_VBOX(.pad = 16, .gap = 12, .h = UI_FILL, .main_align = LV_FLEX_ALIGN_CENTER) {
            UI_LABEL(.bind = &vm_count, .fmt = "Count: %d");
            UI_BUTTON(.text = "+1", .click_inc = &vm_count, .click_step = 1,
                      .disable_when = &vm_busy);
            UI_BAR(.bind = &vm_count, .max = 10, .w = UI_FILL, .h = 8);
        }
    }
}
```

点一下按钮，label 和 bar 一起更新 —— 中间没有任何胶水代码。
接下来看 [六大模块](#六大模块) 了解每一层的细节。

### 从 LVGL 原生写法迁移

| 原生写法 | 本层写法 |
|---|---|
| `lv_obj_create` + `set_size` + `set_flex_flow` | `UI_VBOX(.w=, .h=)` / `UI_HBOX(...)` |
| 存 `lv_obj_t*` 再 `lv_label_set_text_fmt()` | `UI_LABEL(.bind = &状态, .fmt = "...")` |
| `lv_obj_add_event_cb` 里 `lv_subject_set_int` | `.click_set` / `.click_toggle` / `.click_inc` |
| `lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN)` | `.show_when` / `.hide_when` |
| `if(state==A) 建A else 建B` | `UI_MATCH` + `UI_CASE` |
| `for(i..n) 建行` + 手动清空重建 | `UI_FOR(.count=, .item_render=)` |
| 后台线程里 `lv_label_set_text` (❌ 不安全) | `UI_ASYNC(.work=, .state=, .result_subject=)` |
| `lv_msgbox_create` + 回调里判断按钮 | `UI_MODAL` + `UI_CASE`，结果写状态 |

## 目录

- [五分钟上手](#五分钟上手)
- [快速开始](#快速开始)
- [六大模块](#六大模块)
- [MVVM 分层](#mvvm-分层)
- [实测结论](#实测结论)
- [权衡与局限](#权衡与局限)
- [落地路线](#落地路线)
- [API 速查](#api-速查)

## 快速开始

```bash
# 在 LVGL 仓库根目录
cmake -S ui_mvvm -B build/ui_mvvm
cmake --build build/ui_mvvm -j
./build/ui_mvvm/ui_mvvm_test        # 无显示器的自检程序
```

集成进已有工程：把 `ui_mvvm/*.c` 加进源文件列表，`ui_mvvm/` 加进 include 路径，然后
`#include "ui_mvvm.h"`。前置要求只有 `LV_USE_OBSERVER 1`（LVGL 9.x 默认开启）与
`LV_USE_FLEX 1`。

```
ui_mvvm/
├── ui_declarative.h/.c    ① 声明式 DSL 与父子树挂载
├── ui_widgets.h/.c        ② C99 指定初始化器组件模型
├── ui_reactive.h/.c       ③ 响应式控制指令集（v-show / v-if / v-for / match / computed）
├── ui_responsive.h/.c     ④ 自适应布局（容器查询 + 视口档位 + 尺寸单位）
├── ui_modal.h/.c          ⑤ 模态弹窗（顶层挂载 + 输入拦截 + 焦点接管）
├── ui_linux_async.h/.c    ⑥ 多线程异步支持
├── ui_mvvm.h              总入口
├── ui_http.h/.c           后台 HTTP GET（fork+execvp curl，可换后端/离线 fixture）
├── ui_json.h/.c           够用就好的 JSON / CSV 取值器
├── demo/                  MVVM 示例 + 自定义控件模板样板
├── desktop/               桌面示例：macOS 风格虚拟窗口管理器 + 真实公开 API
└── test/ui_mvvm_test.c    无显示器自检（456 项断言）
```

## 六大模块

### ① 声明式 DSL（`ui_declarative.h`）

核心只有一个宏：

```c
#define UI_WITH(create_expr)                                       \
    for(lv_obj_t * UI__UNIQ(_ui_self_) = (create_expr),            \
        * ui_parent = UI__UNIQ(_ui_self_);                             \
        ui_parent != NULL;                                             \
        ui_parent = NULL)
```

它做三件事：开一个块作用域、在其中声明新的 `ui_parent`、让循环体恰好执行一次。
内层宏展开时引用到的 `ui_parent` 自然是最近一层容器 —— **隐式父指针来自 C 的词法作用域，
不需要任何运行时的父指针栈**。

关键细节是求值顺序：`create_expr` 写在 `_ui_self_` 的初始化式里，此时新的 `ui_parent`
**还没有进入作用域**（C99 6.2.1p7：标识符的作用域始于其声明符结束之后），所以它读到的
仍是外层容器。如果直接写 `lv_obj_t * ui_parent = f(ui_parent)`，读到的就是未初始化的新变量了。

> **一个与原始设想不同的发现**：这套 DSL **不需要** GCC 的语句块表达式 `({ ... })`。
> 上面用到的全部是 C99 标准特性（for 语句内声明变量、复合字面量、指定初始化器），
> 因此 GCC / Clang / ARM Compiler 6 / IAR，乃至开了 `/Zc:preprocessor` 的 MSVC 都能用。
> 语句块表达式只在可选的 `UI_NEW()`（需要"表达式的值"时）里出现。

```c
UI_SCREEN(lv_screen_active()) {
    UI_VBOX(.pad = 16, .gap = 8, .h = UI_FILL) {
        UI_LABEL(.text = "Settings");
        UI_HBOX(.gap = 8, .cross_align = LV_FLEX_ALIGN_CENTER) {
            UI_LABEL(.text = "Brightness", .grow = 1);
            UI_SLIDER(.bind = &vm_brightness, .max = 100, .w = 160);
        }
    }
}
```

容器默认是"视觉透明"的纯布局盒子（无背景、无边框、无内边距、不滚动），
和 CSS flexbox 里的 `<div>` 一样，嵌套多少层都不会有视觉噪声。

### ② 组件模型（`ui_widgets.h`）

每个控件对应一个 `UI_XxxProps` 结构体，调用宏用复合字面量打包传参：

```c
UI_BUTTON(.text = "Start", .on_click = start_cb, .grow = 1, .bg = UI_RGB(0x2D6BE8));
```

未填写的字段自动为 0/NULL，创建函数按 **"0 = 用默认值"** 解释，所以不用为每个控件
维护一张可选参数表，加字段也不会破坏已有调用点。

两个约定需要知道：

- **强制 0**：既然 0 表示"不设置"，需要把内边距真正设成 0 时写 `.pad = UI_ZERO`。
- **颜色**：`ui_color_t` 的高 8 位是不透明度，`0` 表示未设置。用 `UI_RGB(0x8AB4F8)`
  或 `UI_ARGB(0x80, 0x00FF00)` 构造，这样纯黑 `UI_RGB(0x000000)` 也能和"未设置"区分开。

#### 新增自定义控件

把一个 LVGL 控件（或一组控件的组合）接进 DSL 需要三样东西：属性结构体、创建函数、调用宏。
四个模板宏把样板压到最少，而且全部写在你自己的文件里，**不需要改本层任何代码**：

```c
/* 1. 属性：公共属性自动带上，额外字段按普通结构体成员写 */
UI_WIDGET_PROPS(Gauge,
    lv_subject_t * bind;
    int32_t        min, max;
    ui_color_t     indicator;
);

/* 2. 创建函数：体内可用 ui_parent 和 props，也可以直接写 DSL 宏 */
UI_WIDGET_CREATE(Gauge)
{
    lv_obj_t * obj = lv_arc_create(ui_parent);
    lv_arc_set_range(obj, props->min, props->max ? props->max : 100);
    if(props->bind) lv_arc_bind_value(obj, props->bind);
    UI_WIDGET_RETURN(obj);        /* 套用全部公共属性并返回 */
}

/* 3. 调用宏 */
#define UI_GAUGE(...) UI_WIDGET_CALL(Gauge, __VA_ARGS__)
```

之后就和内建控件一模一样，`.w` / `.grow` / `.show_when` / `.ref` 等公共属性全部自动生效：

```c
UI_GAUGE(.bind = &vm_rpm, .max = 8000, .w = 120, .grow = 1,
         .show_when = &vm_gauge_visible);
```

组合型控件（自身还要装子节点）把收尾换成 `UI_WIDGET_RETURN_AS(root, content)`，
调用宏换成 `UI_WIDGET_BLOCK`，这样 `UI_PANEL(...) { ... }` 里的节点就会落到内容区：

```c
UI_WIDGET_CREATE(Panel)
{
    lv_obj_t * root    = /* ... 标题条 ... */;
    lv_obj_t * content = /* ... 内容区 ... */;
    UI_WIDGET_RETURN_AS(root, content);   /* 公共属性套 root，返回 content */
}
#define UI_PANEL(...) UI_WIDGET_BLOCK(Panel, __VA_ARGS__)
```

完整可编译的样板见 `demo/custom_widgets.h` / `demo/custom_widgets.c`。

#### 自定义组件（纯组合，不含新控件）

只是把若干现成控件组合起来时，不需要走控件模板，用更轻的组件宏即可：

```c
UI_PROPS(StatCard) {
    const char *   title;
    lv_subject_t * value;
    ui_color_t     accent;
};

static UI_COMPONENT(StatCard) {           /* 函数体里可以直接用 ui_parent 和 props */
    UI_CARD(.title = props.title, .grow = 1) {
        UI_LABEL(.bind = props.value, .fmt = "%d", .color = props.accent);
        UI_BAR(.bind = props.value, .max = 100, .w = UI_FILL, .h = 6);
    }
}

/* 调用点：父容器由 ui_parent 隐式传入 */
UI_USE(StatCard, .title = "CPU", .value = &vm_cpu, .accent = UI_RGB(0x8AB4F8));
```

> **实现注记**：属性结构体的第一个成员是占位用的 `ui_reserved_`，`UI_PROPS_OF()` 会先给
> 它赋值。这是为了让 `UI_VBOX()`（一个属性都不传）也合法 —— ISO C 不允许空的 `{}`。
> 常见的 `{0, __VA_ARGS__}` 写法会和用户的第一个属性撞车，在 `-Wextra` 下触发
> `-Woverride-init`；用占位成员就没有这个问题，也不需要 GNU 的 `, ##__VA_ARGS__`。

### ③ 响应式指令（`ui_reactive.h`）

先说清楚**哪些是 LVGL 已经有的**：`lv_obj_bind_flag_if_eq()`、`lv_obj_bind_state_if_*()`、
`lv_label_bind_text()`、`lv_slider_bind_value()`、`lv_obj_add_subject_toggle_event()` ……
所以 `v-show` 和双向绑定**不需要任何新的运行时**，本模块只是加了一层语义化的宏。
真正补上的是 `v-if`、`v-for` 和计算属性。

| 指令 | 行为 | 开销 |
|---|---|---|
| `.show_when` / `.hide_when` / `.disable_when` | 属性写法，状态非 0 即生效（最常用） | 最低 |
| `UI_SHOW_IF_EQ(subj, v)` | 指令写法，切换 `LV_OBJ_FLAG_HIDDEN`，节点常驻 | 最低 |
| `UI_MATCH` + `UI_CASE` | **一个状态多个分支**，只占一个挂载点 | 一次重建 |
| `UI_IF(...)` | 两分支版本，`UI_MATCH` 的简化情形 | 一次重建 |
| `UI_FOR(...)` | 监听数量状态，批量渲染子项 | 全量或增量 |
| `UI_COMPUTED(...)` | 监听多个源状态，自动写派生状态 | 一次回调 |
| `UI_WATCH(subj, cb, ud)` | 副作用，生命周期跟随所在控件 | — |

```c
/* v-show：优先用属性写法，不用再包一层 */
UI_LABEL(.text = "press to start", .show_when = &vm_idle);

/* 多分支：像 switch 一样读，只占一个挂载点 */
UI_MATCH(&vm_state, .grow = 1) {
    UI_CASE(STATE_IDLE,    idle_view)
    UI_CASE(STATE_LOADING, loading_view)
    UI_CASE(STATE_OK,      result_view)
    UI_DEFAULT(error_view)
}

/* v-for：只需要维护"条数" */
UI_FOR(.count = &vm_log_count, .item_render = log_item, .incremental = 1);

/* computed：health = f(cpu, mem) */
UI_COMPUTED(&health_handle, &vm_health, compute_health, &vm_cpu, &vm_mem);
```

三个设计点值得说明：

1. **`UI_MATCH` / `UI_IF` 只在分支真正切换时重建。** 监听 `vm_state` 从 `5` 变到 `7`，如果两者都不等于
   参考值，子树不动。否则每次数值变化都会重建整棵子树，代价是不可接受的。
2. **`UI_FOR` 默认全量重建，可选增量。** 全量重建语义最简单（数据怎么变都不会残留旧内容）；
   `.incremental = 1` 时只处理差量。增量模式要求列表只在尾部追加/弹出 —— 中间插删会让
   索引和数据错位，仍应使用默认模式。每项创建多个顶层节点是允许的（首次渲染时会量出
   "每项几个节点"并按整项增删），但各项的节点数必须一致；不一致时会打告警并自动降级为全量。
3. **计算属性不用 `lv_subject_init_group()`。** group subject 会在每个源状态上注册指向
   自己的内部 Observer，而这些 Observer **无法通过公开 API 摘除**，`deinit` 时会留下悬挂订阅。
   所以 `ui_computed_t` 直接给每个源挂自己的 Observer，`ui_computed_deinit()` 能干净地解除。

另外，LVGL 的 `lv_subject_add_observer_obj()` **在注册时就会回调一次**，
所以 `UI_IF` / `UI_FOR` 在建树过程中就渲染好了初始状态，不需要额外的"首次渲染"步骤。

### ④ 自适应布局（`ui_responsive.h`）

思路：**"这块地方有多大"本身就是一种状态**。做成 `lv_subject_t` 之后，
自适应布局不需要任何新机制 —— 前面那套 `.show_when` / `UI_MATCH` / `UI_COMPUTED`
直接就能用。

关键在于**参照物有两级**，分清楚它们是用好这一层的全部：

| 参照物 | 是什么 | 怎么取 |
|---|---|---|
| **视口 viewport** | 整块屏幕 | `ui_viewport_*` 一组 subject |
| **容器 container** | 组件实际被分到的那块地方 | `UI_RV()` / `UI_CQ_CLASS()`，**就近取** |

组件应该按**容器**排版。一个 190px 宽的窗口开在 4K 屏上，里面的东西该是紧凑排版 ——
屏幕多大跟它没关系。CSS container queries、SwiftUI 的 `GeometryReader`、
Android 的 WindowSizeClass、Flutter 的 `LayoutBuilder` 得出的是同一个结论。
所以这里的默认行为是**就近取容器**，只有菜单栏、Dock 这类"容器就是屏幕"的外壳
才该显式写 `UI_RV_VP()` 去问视口。

```c
ui_responsive_init(NULL);              /* 跟踪默认显示器 */
```

#### 视口

| 状态 | 类型 | 说明 |
|---|---|---|
| `ui_viewport_w` / `ui_viewport_h` | int | 当前分辨率 |
| `ui_viewport_class` | int | 档位 XS/SM/MD/LG（默认断点 480/768/1024） |
| `ui_viewport_landscape` | int | 1 = 横屏 |
| `ui_viewport_is_wide` | int | 档位 >= MD，配 `.show_when` 用 |
| `ui_viewport_is_narrow` | int | 档位 <= SM，配 `.hide_when` 用 |

#### 容器查询

`.query = 1` 就把一个容器变成参照物，它的子孙从此按它排版：

```c
UI_VBOX(.w = UI_PCT(40), .query = 1) {
    UI_LABEL(.text = "详情", .show_from = UI_MD);   /* 容器够宽才显示，实时 */
    UI_HBOX(.gap = UI_RV(4, 6, 8, 12)) { ... }      /* 按容器档位取值 */

    UI_MATCH(UI_CQ_CLASS()) {                       /* 容器跨断点时重建这一块 */
        UI_CASE(UI_SIZE_XS, compact_layout)
        UI_CASE(UI_SIZE_SM, compact_layout)
        UI_DEFAULT(wide_layout)
    }
}
```

参照物必须有**确定的**宽度（不能是 `UI_CONTENT`），否则"容器多宽"取决于"子项多宽"、
子项又要看容器多宽，成了循环。CSS 里这条叫 size containment，是同一个道理。

三个查找规则，差别只在一处：

| 写法 | 从哪开始往上找 | 为什么 |
|---|---|---|
| `UI_RV()` / `ui_adapt()` / `ui_size_class_of()` | **含自己** | "我有多大"就该问我自己（`GeometryReader` 语义） |
| `.show_from` / `.show_upto` | **只问祖先** | 含自己的话"我显不显示"就取决于"我多宽"，自我指涉 |
| `UI_STACK` | 只问祖先 | 同上：排列方向反过来会影响自己的尺寸，会震荡 |

容器自己的属性（最典型的是**它自己的内边距**）靠重建子树是改不到的 ——
重建的是孩子，它自己还在。这种用 `ui_adapt()`：

```c
static void pad_cb(lv_obj_t * obj, ui_size_class_t cls, void * ud) {
    lv_obj_set_style_pad_all(obj, ui_rv_of(obj, 6, 8, 12, 12), 0);
}
ui_adapt(content, pad_cb, NULL);        /* 注册时跑一次，之后每次跨档位再跑 */
```

`UI_MATCH` 的 `.rebuild_when` 用来把"按什么排"和"排多大"分开：分支仍由主 subject 选，
容器跨断点时按新档位重建一遍。桌面示例里的窗口内容就是这么接的 ——

```c
UI_MATCH(desk_wm_app_subject(id), .rebuild_when = UI_CQ_CLASS()) {
    UI_CASE(DESK_APP_WEATHER, desk_app_weather)
    ...
}
```

重建而不是原地改属性，是声明式框架的通行做法（SwiftUI 重算 body、Flutter 重建 subtree）。
在 MVVM 下重建的代价很低：视图里没有状态，数据全在 subject 上，重建完自己就长回来了。

#### 尺寸单位怎么选

这是最容易踩坑的地方，因为 **LVGL 的 `lv_pct()` 只支持宽高和对齐偏移，
`pad` / `gap` / `radius` 都只吃绝对像素**。所以间距的相对化必须自己算：

| 写法 | 相对于 | 变化时 | 适用 |
|---|---|---|---|
| `UI_PCT(n)` / `UI_FILL` | 父容器 | LVGL 自动重算 | 只能用于 `.w` / `.h` |
| `UI_CONTENT` | 子内容 | LVGL 自动重算 | 只能用于 `.w` / `.h` |
| `UI_PX(n)` | 什么都不跟 | 不变 | 1px 分隔线 |
| `UI_DP(n)` | UI 缩放 | 需重建 | 间距、圆角、控件尺寸 |
| `UI_SP(n)` | UI 缩放 × 文字缩放 | 需重建 | 字号相关 |
| `UI_VW(n)` / `UI_VH(n)` | 视口宽/高 | 需重建 | 外壳级别的间距 |
| `UI_RV(a,b,c,d)` | **容器**档位 | 需重建 | 任意，按档位给不同值 |
| `UI_RV_VP(...)` | 视口档位 | 需重建 | 外壳级别 |

**两条缩放轴是分开的**，混在一起是这类代码最常见的坑：

- **UI 缩放** 影响 `UI_DP`，来源二选一 —— `ui_responsive_set_design_width()` 按设计稿等比算，
  或 `ui_responsive_set_ui_scale()` / `..._from_dpi()` 显式给。
- **文字缩放** 只影响 `UI_SP`，来源是 `ui_responsive_set_text_scale()`。这是**用户的无障碍偏好**，
  放大字号不该把布局一起撑变形。

拆开之后名字才对得上：`UI_DP` 就是 dp，`UI_SP` 就是 Android 的 sp。

> 提醒一句：`set_design_width()` 是**等比缩放**，不是自适应。1280 的稿子放到 360 会把一切
> 缩成 28%，那不叫响应式。跨档位的差异该交给断点和 `UI_RV()`，档位内部才用它微调。

**"需重建" 是关键区别**：`UI_DP()` 这类是普通函数调用，在建树那一刻就算成了绝对像素，
之后容器变了它不会自己更新。想让它跟着变，把那段 UI 放进
`UI_MATCH(UI_CQ_CLASS())`（或给已有的 `UI_MATCH` 加 `.rebuild_when`），跨档位就整块重建。
只是想显示/隐藏或改方向，用 `.show_from` / `.show_when` / `UI_STACK`，那是实时的、不重建。

```c
UI_VBOX(.pad = UI_RV(8, 12, 16, 24),    /* 容器窄时 8px，宽时 24px */
        .gap = UI_DP(12)) {              /* 设计稿 12px，按 UI 缩放走 */
    UI_BUTTON(.text = "OK", .w = UI_DP(110), .h = UI_DP(44));
}
```

### ⑤ 模态弹窗（`ui_modal.h`）

弹窗和普通界面有两点本质不同，这个模块就是处理这两点：

1. **它不属于声明它的那个容器。** 弹窗必须盖在所有内容之上，所以挂载点是
   `lv_layer_top()`。`UI_MODAL` 会**忽略 `ui_parent`**，写在哪里都一样 —— 这是
   全层唯一一个不遵守隐式父指针的宏，因为语义上就该如此。
2. **"模态"意味着拦截输入。** 全屏遮罩吸收所有点击；键盘/编码器的输入组被临时接管，
   只有弹窗里的控件能拿到焦点，关闭时原样还回去。

用法就是 `UI_MATCH`，因为它本质上就是"挂在顶层 + 带遮罩"的 UI_MATCH：

```c
typedef enum { DLG_NONE = 0, DLG_CLEAR_LOG } dialog_id_t;   /* 0 必须是 NONE */
UI_SUBJECT_INT(vm_dialog);

/* 声明一次，通常放在根视图末尾 */
UI_MODAL(&vm_dialog, .dismissible = 1) {
    UI_CASE(DLG_CLEAR_LOG, clear_log_dialog)
}

/* 任何地方打开：写状态即可，和切页签是同一种写法 */
UI_BUTTON(.text = "Clear...", .click_set = &vm_dialog, .click_value = DLG_CLEAR_LOG);
```

弹窗本体用 `UI_DIALOG`，块内容落在按钮行：

```c
static UI_FRAGMENT(clear_log_dialog)
{
    UI_DIALOG(.title = "Clear log?", .text = "All entries will be removed.") {
        UI_BUTTON(.text = "Cancel", UI_CLOSES(&vm_dialog));   /* 纯属性，零回调 */
        UI_BUTTON(.text = "Clear",  .on_click = on_clear_confirmed);
    }
}
```

#### 结果怎么传回来

这是弹窗最容易写歪的地方。常见做法是让弹窗函数返回一个值，或者塞一个
`on_result(bool ok)` 回调 —— 两种都会把调用方和弹窗耦死。

在 MVVM 里答案很简单：**弹窗不返回任何东西，它只写状态**。

- "取消" → `UI_CLOSES(&vm_dialog)`，把状态置 0，一行回调都不用写。
- "确定" → 调 ViewModel 的命令；命令做完自己 `ui_modal_close()`。
- 关心结果的地方去观察那个业务状态，而不是等弹窗的返回值。

```c
void dashboard_vm_log_clear(void)      /* ViewModel 里 */
{
    log_count = 0;
    lv_subject_set_int(&vm_log_count, 0);
    ui_modal_close(&vm_dialog);        /* 命令做完顺手关掉 */
}
```

#### 其它行为

- **点遮罩关闭**：`.dismissible = 1`。子控件的点击会冒泡到遮罩，内部按 target 区分，
  点弹窗本体不会误关。
- **ESC / 返回键关闭**：默认开启（`.close_on_esc = 2` 可关掉）。实现方式是渲染后给
  子树打开 `LV_OBJ_FLAG_EVENT_BUBBLE`，按键冒泡到宿主。
- **焦点接管**：渲染期间把 `lv_group_set_default()` 指向弹窗自己的组，于是新建控件
  自动进组 —— 这正是 LVGL 设计这个 API 的用途，不需要手工遍历子树。
- **弹窗叠加**：用两个不同的 subject 各声明一个 `UI_MODAL`，后打开的自动在上面。
- **重复声明安全**：对同一个 subject 再次 `UI_MODAL` 会替换旧宿主，不会叠加。
  所以把它写在会被 `UI_MATCH` 重建的视图里也不会泄漏。

### ⑥ 异步支持（`ui_linux_async.h`）

```c
static void fetch_work(ui_async_task_t * task) {     /* 工作线程 */
    char * json = http_get("https://api.example.com/status");
    if(json == NULL) { ui_async_fail(task, -1, "network error"); return; }
    ui_async_set_result(task, json);
    free(json);
}

/* 点击处理里 */
UI_ASYNC(.work = fetch_work, .state = &vm_net_state, .result_subject = &vm_net_result);
```

`ui_async_run()` 在返回前就把 `state` 置为 `UI_ASYNC_LOADING`，界面立刻显示加载动画；
任务结束后结果写入 `result_subject`、`state` 变成 `UI_ASYNC_OK` / `UI_ASYNC_ERROR`，
界面用 `UI_IF` 自动切换。整个链路上没有一个控件句柄。

> **一处必须纠正的常见做法**：不能在工作线程里直接调 `lv_async_call()`。
> 它内部会执行 `lv_malloc()` 和 `lv_timer_create()`，两者都会动 LVGL 的全局状态，
> 本身不是线程安全的 —— 只有在应用严格用 `lv_lock()/lv_unlock()` 包住
> `lv_timer_handler()`、且 `LV_USE_OS != LV_OS_NONE` 时才成立。
>
> 本模块的做法是：用一把自己的 pthread 互斥锁保护一条消息链表，再由一个 LVGL 定时器
> 在 UI 线程里排空它。工作线程只碰这把锁和 libc 的 `malloc`，因此**不依赖任何
> LVGL 配置或应用的加锁纪律**。自检程序就是在 `LV_USE_OS = LV_OS_NONE` 下跑通的。
> 如果你的工程已经遵守了加锁约定，`#define UI_ASYNC_USE_LV_ASYNC_CALL 1` 可切回原生实现。

工作线程里可以安全调用的只有这几个：`ui_async_set_result()` / `ui_async_set_resultf()` /
`ui_async_fail()` / `ui_async_is_cancelled()`，以及 `ui_async_post()`、
`ui_subject_set_int_async()`、`ui_subject_copy_string_async()`。

跨线程共享的内存一律用 libc 的 `malloc`，不用 `lv_malloc` —— LVGL 的堆只保证在 UI 线程里安全。

**移植到 RTOS**：只有线程创建这一步是 pthread 特有的，用
`ui_async_set_thread_spawn()` 换成 `xTaskCreate()` / `rt_thread_create()` 即可，
队列与定时器部分不用改。裸机场景可以不建线程，在主循环里分片执行任务后调用
`ui_async_post()` 投递结果，语义完全一致。

## MVVM 分层

```
Model         纯数据与业务逻辑，不认识 LVGL
   │            回调 / 轮询 / 后台线程
ViewModel     一组 lv_subject_t + 若干 command 函数
   │            lv_observer 绑定（单向数据流）；控件事件反向写状态
View          只有声明式的宏，不保存任何 lv_obj_t*
```

`demo/` 目录是一个完整例子：

- `dashboard_vm.h/.c` —— ViewModel。所有界面能看到的东西都在这里，以 `lv_subject_t`
  形式暴露；`dashboard_vm_probe()` 之类是 command。
- `dashboard_view.c` —— View。**整个文件没有一个 `lv_obj_t *` 变量，也没有一次 `set_text`。**
- 交互直接写状态：`UI_BUTTON(.click_set = &vm_page, .click_value = PAGE_SETTINGS)`、
  `UI_SWITCH(.bind = &vm_wifi)`，因此没有"控制器"这一层。

句柄解耦的收益在自检的 `test_dashboard_demo` 里能直接看到：整屏 `lv_obj_clean()`
销毁之后，ViewModel 的状态照常可读可写，不会有任何悬空指针 —— 因为 View 从来没有持有过什么。

## 实测结论

`test/ui_mvvm_test.c` 是一个无显示器的自检程序（dummy display + `lv_timer_handler`），
**518 项断言**覆盖建树、绑定、响应式指令、容器查询与多分辨率、模态弹窗、异步与 HTTP 全链路、JSON/CSV 解析、
自定义控件模板、窗口管理逻辑（含模拟指针设备的拖拽 commit）、主题换肤和两个完整示例，
其中 7 项是针对下文"已修复的缺陷"的回归断言。三种构建都通过：

| 构建 | 结果 |
|---|---|
| `-Wall -Wextra` | 0 warning、0 error |
| ASan + UBSan + LeakSan | 456/456 通过，无泄漏、无未定义行为 |
| ThreadSanitizer | 456/456 通过，无数据竞争 |

TSan 用例里有一个并发压力测试：8 个后台线程各自向 UI 线程投递 50 次状态更新，
同时主线程也在投递，用来确认队列在真实竞争下是干净的。

自检里几条有意义的断言：

- `UI_IF` 在监听值从 `5` 变到 `7`（分支未变）时，渲染回调计数保持不变 —— 确认没有多余重建。
- `UI_FOR` 从 2 项扩到 4 项：全量模式渲染 4 次，增量模式只渲染 2 次。
- `lv_subject_set_int()` 之后，标签文本**立即**是新值，不需要等 `lv_timer_handler()`。
- `ui_async_shell("echo declarative-lvgl", ...)` 走通了 `popen` → 后台线程 → 队列 →
  字符串状态 → 标签的完整链路。

## 权衡与局限

诚实地列出来，其中几条与最初的设想有出入：

0. **`break` / `continue` 会被 DSL 块吞掉。** 容器宏底层是一个 `for`，所以
   DSL 块里的 `break` 只跳出这个块，不会作用到外层的真实循环上。需要跳出外层循环时
   把条件提到块外，或者用 `goto`。`return` 不受影响。这是本方案最需要注意的语法陷阱。

1. **依赖变量遮蔽，会触发 `-Wshadow`。** 嵌套容器必须重新声明 `ui_parent`，这正是隐式父指针的
   来源。`ui_declarative.h` 默认在包含它的翻译单元里关掉该告警（`#define UI_KEEP_SHADOW_WARNING 1`
   可保留）。副作用是该文件里你自己的遮蔽 bug 也不会再被报出来。其余的内部变量都用
   `__LINE__` 生成唯一名字，不会额外遮蔽。
2. **编译器依赖比预想的低。** 需要 C99（复合字面量 + 指定初始化器 + for 内声明），
   不需要 GCC 语句块表达式。真正受限的是 C++ —— C++ 没有指定初始化器（C++20 才部分支持，
   且不允许乱序），所以 View 层要写在 `.c` 文件里。
3. **`.h` 属性结构体会有一个占位成员。** 见上文 `ui_reserved_`，为了支持零参数调用。
4. **`0 = 未设置` 的约定有边界情况。** 需要真 0 时用 `UI_ZERO`；这是用一点点约定换取
   "加字段不破坏调用点"的可扩展性。
5. **高频数据不要用 `UI_IF` / `UI_FOR`。** 100 Hz 的传感器流应当让控件直接绑定状态
   （`UI_LABEL(.bind = ...)`），或者用 `.show_when` 切显示。频繁增删节点会带来
   布局重算与重绘开销。`UI_FOR` 的 `.incremental` 和 `.max_items` 是给中等频率列表用的缓冲手段。
6. **`UI_FOR` 没有 key 机制。** 无法像前端框架那样做最小化 diff。中间插删请用全量模式。
7. **`ui_computed_t` 必须与被观察状态同生命周期**（通常放静态/全局变量），
   否则源状态通知时会访问已释放的句柄。
8. **调试体验有代价。** 宏展开后的断点位置、编译错误信息都不如手写代码直观。
   属性名写错时的报错是"结构体没有该成员"，通常还算好定位。

9. **`.show_if` 不写 `.show_if_eq` 等于"状态为 0 时才显示"。** 因为未填字段一律为 0。
   所以日常请用 `.show_when` / `.hide_when` / `.disable_when`（真值语义，没有参考值要记），
   只有确实要和某个具体值比较时才用 `.show_if` + `.show_if_eq` 这一组。

10. **`.align` 在 flex 容器里无效。** flex 会自己摆放子项，`lv_obj_align()` 的结果会被覆盖。
    现在会打一条 `LV_LOG_WARN`（需要 `LV_USE_LOG`），排布请用父容器的
    `.main_align` / `.cross_align`。

11. **`UI_IF` / `UI_FOR` 各自多占一个挂载点控件。** 每个挂载点是一个真实的 `lv_obj_t`
    （几百字节），并且会在树里多一层。列表每行都塞 `UI_IF` 时这个开销要算进去。

12. **`UI_IF` / `UI_FOR` 的条件只支持整数状态。** 字符串/指针型状态需要先用
    `UI_COMPUTED` 派生出一个整数状态再用。

13. **`UI_DP` / `UI_SP` / `UI_VW` / `UI_RV` 是建树时求值的**，不是惰性单位。
    容器或分辨率变化后，只有放在 `UI_MATCH(UI_CQ_CLASS())` 里、或给 `UI_MATCH`
    加了 `.rebuild_when` 的部分会重建。根本原因是 LVGL 的
    `lv_pct()` 只支持宽高与对齐偏移，`pad` / `gap` / `radius` 只吃绝对像素。

14. **字体不参与缩放。** `UI_SP()` 能算出字号，但 LVGL 需要预先编译好的
    `lv_font_t`，没法按比例生成。实际做法是按档位准备两三套字体，
    用 `UI_RV()` 的思路选 `.font`（桌面示例里的 `desk_font_in()` 就是这么做的）。

15. **容器查询要求容器的宽度是确定的。** `UI_CONTENT` 宽度的容器不能当参照物 ——
    容器看子项、子项看容器，是死循环。CSS 的 size containment 是同一条限制。
    另外档位是在 `LV_EVENT_SIZE_CHANGED` 时算的，所以只有布局跑过之后才准；
    建树那一刻拿到的可能是临时值，会在布局后自动纠正（代价是那一块多建一次）。

15. **尚未覆盖的能力**：grid 布局、样式主题 token、`UI_MATCH` 切换的过渡动画、
    与 `lv_translation`（`lv_tr()`）的集成、以及 `UI_FOR` 的节点复用池。
    这些都是纯增量工作，不影响现有 API。

### 已修复的缺陷（回归用例已进自检）

第一版存在下列问题，均已修复并补了回归断言：

| 问题 | 后果 | 修法 |
|---|---|---|
| 任务结束后调用 `ui_async_cancel()` | **堆 use-after-free**（ASan 可复现） | 维护在册任务链表，取消前先确认句柄有效 |
| `ui_async_deinit()` 丢弃待处理消息 | 任务结构体与结果字符串泄漏 | 每条消息带 `cleanup` 回调，丢弃时一并回收 |
| 取消运行中的任务 | `done` 不执行，它负责释放的资源泄漏 | `done` 改为总会执行，用 `ui_async_is_cancelled()` 区分 |
| `UI_FOR` 增量模式 + 每项多个顶层节点 | **静默错乱**：该加节点时反而删节点 | 记录每项节点数，按整项增删；不一致时告警并降级为全量 |
| `UI_IF` / `UI_FOR` 占用挂载点的 `user_data` | 与使用者的 `.init` 互相覆盖 | 描述符改挂在删除事件上，`user_data` 完全留给使用者 |
| `ui_computed_init()` 逐个订阅源状态 | 初始化时计算函数被调用 N 次 | 订阅期间屏蔽回调，结束后统一算一次 |
| `UI__NARG` 只有 8 个槽位 | 源超过 8 个时把指针值当成个数 | 扩到 16 槽，超限时由运行时截断并告警 |

## 桌面示例：把收益放大到肉眼可见

`desktop/` 是一个 macOS 风格的**虚拟窗口管理器**：多实例窗口池、标题栏拖拽、
八向缩放、层级置顶、焦点管理、最小化/最大化/还原、边缘贴合分屏、三种排布模式。
数据来自两个免费公开接口（Open-Meteo 天气 JSON、Stooq 行情 CSV）。

它想说明的是**响应式该用在哪、不该用在哪**：

| | 例子 | 走哪条路 |
|---|---|---|
| **离散** | 开/关、最小化、最大化、贴边、焦点、层级 | `lv_subject_t` → 声明式绑定 |
| **连续** | 拖拽/缩放过程中的逐帧坐标 | 直接改控件，**不经过 subject** |

衔接点只有一处：松手时 commit 一次几何。此刻两边本来就一致，所以不会跳变，
而拖拽期间也不会有 60 次观察者链调用和 60 次布局重算。把这两类状态混为一谈，
是这类系统写崩的主因。

它同时也是一套**设计系统**的落地：颜色按角色命名（`DESK_COLOR_LABEL_SECONDARY`
而不是 `DESK_GRAY_70`）、同一个 token 在明暗两套外观下解析成不同的值、
强调色用户可选，全部走共享 `lv_style_t`。于是换外观**不重建任何控件** ——
窗口位置、滚动位置、正在跑的请求全都留着。

```bash
./build/ui_mvvm/ui_desktop_shot out ui_mvvm/desktop/fixtures   # 离线，导出九张截图
```

详见 [desktop/README.md](desktop/README.md)。

## 落地路线

1. **基建引入** —— 把 `ui_mvvm/` 拷进工程的 UI 基础设施层，先跑通自检程序。新旧写法可以
   在同一个屏幕里共存：`UI_MOUNT(existing_obj) { ... }` 就能在任意已有控件下开一棵声明式子树。
2. **局部试点** —— 挑一个中等复杂度的页面（设置页、诊断页）做响应式重构，重点验证
   数据流是否真的能把控制器代码清零。
3. **组件库建立** —— 把项目里高频复用的结构（卡片、标题栏、列表行、状态徽标）封装成
   `UI_COMPONENT`。`ui_widgets.h` 里的 `UI_CARD` / `UI_TITLEBAR` / `UI_ROW` 可以直接当模板改。
4. **全面推行** —— 新页面一律声明式，旧页面按需迁移。ViewModel 先行是个好策略：
   即使 View 还是老写法，把状态收敛到 `lv_subject_t` 也已经消掉了大半的句柄同步代码。

## API 速查

### 容器与布局

| 宏 | 说明 |
|---|---|
| `UI_SCREEN(scr) { }` / `UI_MOUNT(obj) { }` | 以已有控件为根开一棵树 |
| `UI_VBOX(...) { }` / `UI_HBOX(...) { }` | 垂直 / 水平 Flex 容器 |
| `UI_BOX(...) { }` | 自由定位容器 |
| `UI_WITH(expr) { }` | 把 `ui_parent` 绑到任意表达式的结果（给叶子控件挂指令） |
| `UI_SELF` / `UI_KEEP(var)` | 逃生舱：取出当前控件句柄 |

### 控件

`UI_LABEL` `UI_BUTTON` `UI_SLIDER` `UI_BAR` `UI_SWITCH` `UI_CHECKBOX` `UI_ARC`
`UI_DROPDOWN` `UI_ROLLER` `UI_BTNMATRIX` `UI_IMAGE` `UI_SPINNER` `UI_TEXTAREA` `UI_SPACER` `UI_ROW`
（叶子，表达式）；`UI_CARD` `UI_TITLEBAR`（容器，后跟 `{ }`）。

公共属性：`.w .h .x .y .align .grow .pad .gap .radius .border_w .bg .border .text_color
.font .style .hidden .transparent .clickable .no_scroll .pad_x .pad_y .show_when .hide_when .disable_when
.show_if/.show_if_eq .enable_if/.enable_if_eq .disable_if/.disable_if_eq .ref .init/.init_ud`

**滚动是要明确要求的**：布局容器默认不滚动，`.scrollable = 1` 才开。
不这样的话，任何容器只要内容多出 1px 就会冒出一条滚动条，
同时把"内容被裁了"这件真事藏起来。

**条件样式**：`.style_on` 配合 `.style_when`（判非 0）或 `.style_if` + `.style_if_eq`
（判具体值），表达"状态满足时换个样子"。聚焦的窗口更亮、选中的色板带个环，
都只是这一对属性，不需要 `.ref` 也不需要回调。占用 `LV_STATE_USER_1`。

> **`.bg` / `.color` 和 `.style` 不要写同一个属性。** 前者设的是局部样式，
> 优先级高于 `.style` 挂上的共享样式。要能换肤就只用 `.style`；
> 局部样式是建树时写死的快照，主题变了它不会动，而且不会报错，只会安静地不生效。
> 另外，给了 `.style` 的容器不再被强制"视觉透明"（否则共享样式会被盖掉），
> 所以该样式需要自己把用不到的边框、内边距清掉。

### 自定义控件模板

| 宏 | 说明 |
|---|---|
| `UI_WIDGET_PROPS(Name, 额外字段...)` | 声明 `UI_<Name>Props`，自动含全部公共属性 |
| `UI_WIDGET_CREATE(Name)` | 创建函数签名，体内可用 `parent` / `props` |
| `UI_WIDGET_RETURN(obj)` | 收尾：套用公共属性并返回 |
| `UI_WIDGET_RETURN_AS(root, content)` | 组合控件收尾：属性套 root，返回 content |
| `UI_WIDGET_CALL(Name, ...)` | 叶子控件调用宏（表达式） |
| `UI_WIDGET_BLOCK(Name, ...)` | 容器控件调用宏，后跟 `{ }` |

### 组件与片段

| 宏 | 说明 |
|---|---|
| `UI_PROPS(Name) { ... };` | 声明组件属性结构体 |
| `static UI_COMPONENT(Name) { }` | 定义组件（体内可用 `ui_parent` 与 `props`） |
| `UI_USE(Name, .a = 1)` | 调用组件 |
| `static UI_FRAGMENT(name) { }` | 定义可被 `UI_IF` 重建的片段（体内可用 `ui_parent`、`ui_ctx`） |
| `static UI_ITEM(name) { }` | 定义 `UI_FOR` 的单项渲染（体内可用 `index`、`ui_ctx`） |

### 响应式

属性写法（推荐）：`.bind` `.show_when` `.hide_when` `.disable_when`
`.show_if`+`.show_if_eq` `.enable_if`+`.enable_if_eq` `.disable_if`+`.disable_if_eq`

块写法：`UI_MATCH` + `UI_CASE` / `UI_DEFAULT`，`UI_IF`，`UI_FOR`

指令写法（给没有对应属性的场景）：`UI_SHOW_IF_EQ/NE/GT/GE/LT/LE` `UI_HIDE_IF_EQ`
`UI_ENABLE_IF_EQ` `UI_DISABLE_IF_EQ` `UI_STATE_IF_EQ` `UI_FLAG_IF_EQ`
`UI_BIND_TEXT` `UI_BIND_CHECKED` `UI_BIND_STYLE` `UI_WATCH`

计算属性：`UI_COMPUTED` / `UI_COMPUTED_2` / `UI_COMPUTED_3` / `UI_COMPUTED_INT2` / `UI_COMPUTED_INT3`

状态声明：`UI_SUBJECT_INT(_INIT)` `UI_SUBJECT_STRING(_INIT)` `UI_SUBJECT_EXTERN`

### 自适应

视口状态：`ui_viewport_w` `ui_viewport_h` `ui_viewport_class` `ui_viewport_landscape`
`ui_viewport_is_wide` `ui_viewport_is_narrow`

容器查询：属性 `.query` `.show_from` `.show_upto`；
函数 `ui_container_query_enable/disable/class/width/context/is_context`
`ui_size_class_of` `ui_rv_of` `ui_adapt`；宏 `UI_CQ_CLASS` `UI_CQ_WIDTH` `UI_XS/SM/MD/LG`

重建触发：`UI_MATCH(..., .rebuild_when = UI_CQ_CLASS())`

单位：`UI_PCT` `UI_FILL` `UI_CONTENT`（惰性，LVGL 自动重算）；
`UI_PX`（不缩放）；`UI_DP` `UI_SP` `UI_VW` `UI_VH` `UI_RV` `UI_RV_IN` `UI_RV_VP`（建树时求值）

缩放：`ui_responsive_set_design_width` `ui_responsive_set_ui_scale(_from_dpi)`
`ui_responsive_set_text_scale` `ui_responsive_set_breakpoints`

容器：`UI_STACK(.breakpoint=, .reverse=)`

配置：`ui_responsive_init` `ui_responsive_deinit` `ui_responsive_set_breakpoints`
`ui_responsive_set_design_width` `ui_responsive_set_scale`

### 模态弹窗

`UI_MODAL(&subject, .dismissible=, .close_on_esc=, .no_focus_trap=, .scrim=)` +
`UI_CASE` / `UI_DEFAULT`；`UI_DIALOG(.title=, .text=, .max_w=)`；
`UI_CLOSES(&subject)`；`ui_modal_open` `ui_modal_close` `ui_modal_is_open` `ui_modal_destroy`

### 异步

`UI_ASYNC(...)` `ui_async_run` `ui_async_cancel` `ui_async_shell` `ui_async_post`
`ui_subject_set_int_async` `ui_subject_copy_string_async`
`ui_async_set_result(f)` `ui_async_fail` `ui_async_is_cancelled`
`ui_async_get_result/status/error/user_data` `ui_async_set_thread_spawn`
