# LVGL 响应式 UI 实现分析报告

- **分析对象**：LVGL v9.6.0（`include/lvgl/lv_version.h`），commit `cab748e`
- **分析范围**：坐标编码、尺寸求解、布局引擎（Flex/Grid）、布局调度器、DPI 缩放与断点、分辨率/旋转变更响应
- **方法**：完整通读 `src/layouts/`（1392 行）、`src/core/lv_obj_pos.c`（1732 行）、以及
  `lv_obj_style.c` / `lv_obj.c` / `lv_refr.c` / `lv_display.c` / `lv_theme_default.c` 中的相关路径

---

## 0. 结论摘要

LVGL **没有**一个名为 "responsive" 的子系统 —— 在整个 `docs/` 中检索 `responsive` 关键字命中数为 0。
它的响应式能力是由五个彼此独立、但被同一个「脏标记 + 后序遍历 + 迭代收敛」调度器串起来的机制拼装而成的：

| # | 机制 | 核心位置 | 类比 CSS |
|---|------|----------|----------|
| 1 | 特殊坐标编码（`LV_PCT` / `LV_SIZE_CONTENT`） | `include/lvgl/core/lv_area.h:206-238` | `%` / `fit-content` |
| 2 | 动态尺寸求解（width/min/max 三元组） | `src/core/lv_obj_pos.c:103-305` | `width` + `min-width` + `max-width` |
| 3 | 可插拔布局引擎（Flex / Grid） | `src/layouts/` | Flexbox / Grid |
| 4 | 对齐系统（`align` / `align_to`） | `src/core/lv_obj_pos.c:428-584, 837-946` | `position` + `transform` |
| 5 | DPI 缩放 + 主题断点 + 分辨率事件 | `lv_display.h:764`、`lv_theme_default.c:640-687` | `rem` / media query |

**整体评价**：设计非常克制且自洽 —— 全部响应式语义被塞进 `int32_t` 的高 2 位标签中，
不引入任何额外的每对象内存开销；布局引擎通过回调表注册，可被用户扩展。
代价是：**没有约束求解器，只有不动点迭代**，因此循环依赖必须靠一系列手写的
"打破循环" 特判来消解（详见 §3.3、§6），而这些特判正是该系统语义复杂度与边界 bug 的主要来源。

---

## 1. 坐标编码层：把响应式语义塞进 int32_t

`include/lvgl/core/lv_area.h:206-238`：

```c
#define LV_COORD_TYPE_SHIFT    (29U)
#define LV_COORD_TYPE_MASK     (3 << LV_COORD_TYPE_SHIFT)
#define LV_COORD_TYPE_PX       (0 << LV_COORD_TYPE_SHIFT)
#define LV_COORD_TYPE_SPEC     (1 << LV_COORD_TYPE_SHIFT)
#define LV_COORD_TYPE_PX_NEG   (3 << LV_COORD_TYPE_SHIFT)

#define LV_COORD_MAX            ((1 << LV_COORD_TYPE_SHIFT) - 1)   /* 536870911 */
#define LV_SIZE_CONTENT         LV_COORD_SET_SPEC(LV_COORD_MAX)
#define LV_PCT_STORED_MAX       (LV_COORD_MAX - 1)
#define LV_PCT_POS_MAX          (LV_PCT_STORED_MAX / 2)
#define LV_PCT(x)               (LV_COORD_SET_SPEC(((x) < 0 ? (LV_PCT_POS_MAX - LV_MAX((x), -LV_PCT_POS_MAX)) \
                                                            : LV_MIN((x), LV_PCT_POS_MAX))))
#define LV_COORD_IS_PCT(x)      ((LV_COORD_IS_SPEC(x) && LV_COORD_PLAIN(x) <= LV_PCT_STORED_MAX))
```

设计要点：

- **bit 29-30 作为类型标签**，`PX`(00) / `SPEC`(01) / `PX_NEG`(11)。
  `PX_NEG` 使负数（补码高位全 1）自然落入 "像素" 类别，无需额外分支。
- **`LV_SIZE_CONTENT` 与 `LV_PCT` 靠一个值分隔**：`SPEC` 段中 plain 值 `<= LV_PCT_STORED_MAX`
  的是百分比，恰好等于 `LV_COORD_MAX` 的那一个是 `LV_SIZE_CONTENT`。零浪费。
- **负百分比**通过折叠编码支持：`LV_PCT(-30)` 存为 `LV_PCT_POS_MAX + 30`，
  `LV_COORD_GET_PCT()` 反向解出。这使 `LV_PCT(-100)` 之类的偏移量成为可能（`lv_obj_align` 的 `x_ofs` 就用到）。

**代价**：
- 有效坐标范围从 32 位缩到 `±(2^29-1)` —— 对嵌入式屏幕完全够用。
- **百分比只有整数精度**，且计算是 `(pct * parent) / 100` 的整数除法（`lv_obj_pos.c:123`），
  三等分 100px 会得到 33/33/33，丢 1px。Flex 的 `grow` 和 Grid 的 `FR` 各自实现了余数消解算法来规避这一点（见 §4.3 / §5.2），
  但**纯百分比布局没有任何余数补偿**。

---

## 2. 尺寸求解：`calc_dynamic_width` / `calc_dynamic_height`

`src/core/lv_obj_pos.c:103-181` 是所有响应式尺寸的唯一入口：

```c
static int32_t calc_dynamic_width(lv_obj_t * obj, lv_style_prop_t prop, int32_t * const content_width)
{
    int32_t width = lv_obj_get_style_prop(obj, 0, prop).num;

    if(width == LV_SIZE_CONTENT) {
        /* content_width 是调用方传入的缓存槽，负数表示尚未计算 */
        if(*content_width < 0) *content_width = calc_content_width(obj);
        width = *content_width;
    }
    else if(LV_COORD_IS_PCT(width)) {
        int32_t parent_w = lv_obj_get_content_width(lv_obj_get_parent(obj));
        width = (LV_COORD_GET_PCT(width) * parent_w) / 100;
        width -= lv_obj_get_style_margin_left(obj, LV_PART_MAIN)
               + lv_obj_get_style_margin_right(obj, LV_PART_MAIN);
    }
    return width;
}
```

三个关键设计：

**(a) width / min_width / max_width 各自独立支持 PCT 与 CONTENT。**
`lv_obj_refr_size()`（`lv_obj_pos.c:194-221`）对三者分别求值后 `LV_CLAMP(minw, w, maxw)`。
这比 CSS 更宽松 —— CSS 的 `min-width: fit-content` 直到 CSS3 才有，而 LVGL 从设计之初就支持。

**(b) `content_width` 缓存指针。** 三次调用共享一个 `int32_t content_width = -1` 槽位，
保证一次 `lv_obj_refr_size()` 里 `calc_content_width()`（要遍历全部子对象）最多执行一次。
这是一个廉价但有效的性能优化。

**(c) 百分比基准 = 父的 content box。**
`lv_obj_get_content_width(parent)` = `width - space_left - space_right`，
而 `space_left`（`include/lvgl/core/lv_obj_style.h:336-342`）= `pad_left + border_width`：

```c
static inline int32_t lv_obj_get_style_space_left(const lv_obj_t * obj, lv_part_t part)
{
    int32_t padding = lv_obj_get_style_pad_left(obj, part);
    int32_t border_width = lv_obj_get_style_border_width(obj, part);
    lv_border_side_t border_side = lv_obj_get_style_border_side(obj, part);
    return (border_side & LV_BORDER_SIDE_LEFT) ? padding + border_width : padding;
}
```

即 LVGL 的盒模型**等价于 CSS 的 `box-sizing: border-box`**，且百分比基于父 content box —— 与 CSS 一致。

> **与 CSS 的重要差异**：`lv_obj_pos.c:124` 在百分比结果上**再减去自身的 margin**。
> CSS 中 `width:100%; margin:10px` 会溢出父容器 20px；LVGL 中它恰好放得下。
> 这个行为更符合嵌入式开发者的直觉，但从 Web 迁移过来时会造成困惑。**margin 本身不支持百分比。**

---

## 3. 内容尺寸：`LV_SIZE_CONTENT` 的求解

`src/core/lv_obj_pos.c:1422-1598`。

### 3.1 双路径

```c
int32_t self_w = lv_obj_get_self_width(obj) + space_left + space_right;
int32_t child_res = LV_COORD_MIN;

if(!lv_layout_get_min_size(obj, &child_res, true)) {
    /* 回退：扫描全部子对象求包围盒 */
}
return LV_MAX(child_res, self_w);
```

- **路径 A：布局自报最小尺寸。** `lv_layout_get_min_size()`（`lv_layout.c:80-90`）转发到布局的
  `get_min_size_cb`。**目前只有 Flex 实现了它**（`lv_flex.c:144-191`）；
  Grid 显式注册为 `NULL`（`lv_grid.c:147`），因此 `LV_SIZE_CONTENT` 的 Grid 容器走路径 B。
- **路径 B：扫描子对象。** 取所有子对象右/下边界相对自身左/上边界的最大值。

- **自身内容尺寸** `self_w` 来自 `LV_EVENT_GET_SELF_SIZE` 事件，由 widget 自行回答。
  实现者有 label、image、table、roller、dropdown、span、line、checkbox、imagebutton（9 个）。
  Label 的实现（`lv_label.c:835-860`）尤其关键 —— 它是"文字自动换行 + 容器自适应高度"的基础：

  ```c
  if(lv_obj_get_style_width(obj, LV_PART_MAIN) == LV_SIZE_CONTENT && !obj->w_layout) w = LV_COORD_MAX;
  else w = lv_obj_get_content_width(obj);
  w = LV_MIN(w, lv_obj_get_style_max_width(obj, LV_PART_MAIN));
  ```
  即：宽度自适应时按单行无限宽度测量；宽度被外部确定时，按该宽度做换行后测量高度。
  这正是响应式文本块的标准两阶段测量。

### 3.2 循环依赖防护（路径 B）

`calc_content_width()` 只在特定条件下把子对象计入包围盒（`lv_obj_pos.c:1488-1506`）：

```c
if(!lv_obj_is_layout_positioned(child)) {
    switch(lv_obj_get_style_align(child, LV_PART_MAIN)) {
        case LV_ALIGN_DEFAULT: case LV_ALIGN_TOP_LEFT:
        case LV_ALIGN_BOTTOM_LEFT: case LV_ALIGN_LEFT_MID:
            child_res_tmp = child->coords.x2 - obj->coords.x1 + 1;   /* 正常起始对齐 */
            break;
        default:
            /* 其余对齐方式只在 x==0 时计入，否则会产生循环依赖 */
            if(lv_obj_get_style_x(child, LV_PART_MAIN) == 0) { ... }
            break;
    }
}
```

**语义后果**（实践中最容易踩的坑）：在一个 `LV_SIZE_CONTENT` 的容器里，
把子对象设成 `LV_ALIGN_CENTER` 且 `x != 0`，该子对象将**完全不计入**容器宽度。
这不是 bug，是刻意的循环打破，但没有任何运行时警告。

### 3.3 `w_ignore_size` / `h_ignore_size`

`lv_obj_pos.c:219-220`：

```c
obj->w_ignore_size = (LV_COORD_IS_PCT(w_style) && parent->w_layout == 0
                      && lv_obj_get_style_width(parent, 0) == LV_SIZE_CONTENT);
```

这是对 **"百分比子对象 ↔ CONTENT 父容器"** 这一经典循环的解法：
若子对象宽度是父的百分比、而父又要按子对象求内容宽度，则把该子对象从父的内容尺寸计算中剔除
（`lv_obj_pos.c:1446, 1485, 1554`）。等价于 CSS 中 `width:%` 在 `fit-content` 容器内解析为 `auto` 的行为。

同类防护也出现在 `lv_obj_refr_pos()`（`lv_obj_pos.c:855-863`）中，对 x/y 百分比做同样处理。

---

## 4. 调度器：脏标记 + 后序遍历 + 不动点迭代

这是整个响应式系统的中枢，也是最值得关注的部分。

### 4.1 状态位

`src/core/lv_obj_private.h:76-84`，每对象仅占 6 bit：

```c
uint16_t layout_inv : 1;                    /* 本对象布局失效 */
uint16_t readjust_scroll_after_layout : 1;  /* 布局后需重算滚动 */
uint16_t scr_layout_inv : 1;                /* 该屏幕下有任意失效（仅 screen 用） */
uint16_t h_layout : 1;                      /* 高度由布局接管，refr_size 不得改写 */
uint16_t w_layout : 1;
uint16_t h_ignore_size : 1;                 /* 父算 CONTENT 时忽略本对象 */
uint16_t w_ignore_size : 1;
```

### 4.2 失效传播

`lv_obj_mark_layout_as_dirty()`（`lv_obj_pos.c:382-395`）同时置位对象与其 screen，并向 display 发
`LV_EVENT_REFR_REQUEST` 唤醒渲染。

传播规则集中在 `src/core/lv_obj.c:1134-1158`：

```c
else if(code == LV_EVENT_SIZE_CHANGED) {
    if(layout || align) lv_obj_mark_layout_as_dirty(obj);
    for(i = 0; i < child_cnt; i++) lv_obj_mark_layout_as_dirty(child);   /* 向下传播 */
}
else if(code == LV_EVENT_CHILD_CHANGED) {
    if(layout || align || is_any_width_content || is_any_height_content)
        lv_obj_mark_layout_as_dirty(obj);                                 /* 向上传播 */
}
```

即：**父变大 → 全部子失效**（重解百分比）；**子变大 → 父失效**（重解 CONTENT）。
另有样式驱动路径 `lv_obj_refresh_style()`（`lv_obj_style.c:248-292`），
按 `LV_STYLE_PROP_FLAG_LAYOUT_UPDATE` 标志决定是否标脏自身与父。

### 4.3 遍历与收敛

```c
/* lv_obj_pos.c:397-421 */
void lv_obj_update_layout(const lv_obj_t * obj)
{
    if(update_layout_mutex) return;              /* 重入保护 */
    update_layout_mutex = true;
    lv_obj_t * scr = lv_obj_get_screen(obj);
    while(scr->scr_layout_inv) {                 /* 不动点迭代，无上限 */
        scr->scr_layout_inv = 0;
        layout_update_core(scr);
    }
    lv_display_send_event(disp, LV_EVENT_UPDATE_LAYOUT_COMPLETED, NULL);
    update_layout_mutex = false;
}

/* lv_obj_pos.c:1600-1623 */
static void layout_update_core(lv_obj_t * obj)
{
    for(i = 0; i < child_cnt; i++) layout_update_core(child);   /* 后序：先子后父 */
    if(obj->layout_inv) {
        obj->layout_inv = 0;
        lv_obj_refr_size(obj);
        lv_obj_refr_pos(obj);
        if(child_cnt > 0) lv_layout_apply(obj);
    }
    if(obj->readjust_scroll_after_layout) { ... lv_obj_readjust_scroll(obj, LV_ANIM_OFF); }
}
```

**这是理解 LVGL 布局行为的关键**：

- **后序遍历**（子先于父）天然适配 `LV_SIZE_CONTENT`（父需要子的最终尺寸）。
- 但它**不适配** `LV_PCT`（子需要父的最终尺寸）。第一趟里百分比子对象读到的是父的旧尺寸，
  算出错误值；父随后 resize 时发出 `SIZE_CHANGED`，把子重新标脏，`while` 循环再跑一趟修正。
- 因此 **`LV_PCT` 与 `LV_SIZE_CONTENT` 混用时，布局至少需要 2 趟才收敛**，
  且收敛趟数取决于树的深度与依赖链长度。这是 LVGL 布局性能的主要变数。

### 4.4 触发点

- **每帧一次**：`lv_refr.c:400-407`，在渲染前对 act_scr / prev_scr / bottom / top / sys 各调用一次。
- **同步强制**：`lv_obj_align_to()`、`lv_obj_scroll_*`、以及 image/label/textarea/tabview/dropdown/arc/chart
  等 20+ 处 widget 内部调用（需要立即拿到准确几何时）。

---

## 5. Flex 实现（`src/layouts/flex/lv_flex.c`，647 行）

### 5.1 两遍式结构

```
flex_update()
 ├─ [可选] 预扫描：track_cross_place != START 时，先跑一遍 find_track_end 求 total_track_cross_size
 └─ 主循环：逐 track
      ├─ find_track_end()  —— 度量：决定本 track 装哪些 item、track 主/交叉尺寸、收集 grow 列表
      └─ children_repos()  —— 定位：解 grow 尺寸、算交叉轴偏移、写 coords
```

`track_t` 分离了三个尺寸概念，是 grow 算法的基础：

```c
int32_t track_main_size;      /* 全部 item（有 grow 时 = max_main_size） */
int32_t track_fix_main_size;  /* 非 grow item + 所有 gap */
int32_t track_grow_min_size;  /* grow item 的 min 之和 */
```

### 5.2 grow 的迭代夹紧算法（`lv_flex.c:432-462`）

这是 Flex 最精巧的部分，正确实现了 CSS Flexbox 的 "冻结违规项后重新分配" 语义：

```c
while(grow_reiterate && t->grow_item_cnt) {
    grow_reiterate = false;
    int32_t grow_value_sum = 0;
    int32_t grow_max_size = t->track_main_size - t->track_fix_main_size;
    for(i = 0; i < t->grow_item_cnt; i++) {
        if(!clamped) grow_value_sum += grow_value;
        else         grow_max_size  -= final_size;      /* 已冻结的占位扣掉 */
    }
    for(i = 0; i < t->grow_item_cnt; i++) {
        if(clamped) continue;
        int32_t size = div_round_closest(grow_max_size * grow_value, grow_value_sum);
        int32_t size_clamp = LV_CLAMP(min_size, size, max_size);
        if(size_clamp != size) { clamped = 1; grow_reiterate = true; }   /* 触碰 min/max → 冻结并重来 */
        final_size = size_clamp;
        grow_value_sum -= grow_value;     /* 余数消解：递减分母与剩余空间 */
        grow_max_size  -= final_size;     /* 保证最后一项吃掉全部余数，不丢像素 */
    }
}
```

两个亮点：
1. **min/max 违规项冻结后重新分配**，与 CSS `resolve flexible lengths` 算法一致。
2. **递减式分配**消除整数除法余数 —— 最后一项的 `grow_value == grow_value_sum`，
   必然分到全部剩余空间。`tests/src/test_cases/test_flex_grow.c` 用 3×3×5 组合的截图测试守护这一行为
   （容器背景设为红色，任何 1px 缝隙都会导致截图比对失败）。

### 5.3 wrap 与 `LV_SIZE_CONTENT` 的互斥

`lv_flex.c:315-319`：

```c
/* 主轴是 CONTENT 时无法 wrap（尺寸取决于子对象，没有可换行的上界） */
if(f->wrap && ((f->row && w_set == LV_SIZE_CONTENT) || (!f->row && h_set == LV_SIZE_CONTENT))
   && !ignore_size_content) {
    f->wrap = false;
}
```

例外 `ignore_size_content`（`lv_flex.c:302-313`）：若容器自身在父 Flex 中带 `grow`，
其主轴尺寸实际由父决定，`LV_SIZE_CONTENT` 被忽略，此时**允许 wrap**。这个特例在文档
`docs/src/common-widget-features/layouts/flex.mdx` 的 "Edge cases" 段有对应说明。

> **注意**：`f` 是指针，`f->wrap = false` 会**持久影响后续所有 track**。
> 这在语义上是对的（不能 wrap 就一直不能），但属于跨迭代的隐式状态修改，可读性偏弱。

### 5.4 其他

- `LV_OBJ_FLAG_FLEX_IN_NEW_TRACK`（`lv_flex.c:337`）强制换行，等价 CSS 的 `break-before`。
- RTL：`row` 时反转主轴推进方向（`lv_flex.c:470, 539-540`），`column` 时反转 track 排布（`lv_flex.c:223-228, 258-260`）。
- margin 全程参与：主轴用 `get_margin_main_start/end`，交叉轴对齐时 `CENTER` 用 `(start-end)/2` 做补偿（`lv_flex.c:528`）。
- 交叉轴 `CENTER` 时把 track 尺寸向上取偶：`((t->track_cross_size + 1) & (~1))`（`lv_flex.c:527`），
  注释说明是为了避免 column + center 下子对象宽度变化时的抖动。

---

## 6. Grid 实现（`src/layouts/grid/lv_grid.c`，743 行）

### 6.1 track 描述符编码

```c
#define LV_GRID_FR(x)          (LV_COORD_MAX - 100 + x)   /* x ∈ [1,100] */
#define LV_GRID_CONTENT        (LV_COORD_MAX - 101)
#define LV_GRID_TEMPLATE_LAST  (LV_COORD_MAX)
```

注意这里**没有**使用 §1 的 `SPEC` 标签机制，而是另起一套「靠近 `LV_COORD_MAX` 的魔数」方案。
后果：
- **FR 值上限为 100**，超出会与 `LV_GRID_TEMPLATE_LAST` 冲突。
- **Grid track 不支持 `LV_PCT`** —— 只有 px / FR / CONTENT 三种。
  两套编码并存是一处设计不一致。

### 6.2 求解流程

```
grid_update() → calc() → calc_rows() → calc_cols() → grid_align() ×2 → item_repos() ×N
```

`calc_cols()`（`lv_grid.c:283-382`）三步：
1. **CONTENT track**：扫描 `col_span == 1` 且落在该列的子对象，取 `lv_obj_get_width(item)` 最大值。
   注意用的是**当前宽度**而非重新测量 —— 依赖后序遍历保证子对象已定尺。
2. 累加固定 px track，统计 FR 权重和。
3. **FR 分配**（`lv_grid.c:365-376`）：与 Flex grow 相同的递减余数消解技巧，
   代码注释明确说明 "the last iteration will not have rounding errors"。
   `tests/src/test_cases/test_grid_fr.c` 守护该行为。

`grid_align()`（`lv_grid.c:666-733`）负责 track 定位，支持 START/CENTER/END/SPACE_{BETWEEN,AROUND,EVENLY}，
并在 RTL 下整体镜像（`pos_array[i] = cont_size - pos_array[i] - size_array[i]`）。
容器为 `LV_SIZE_CONTENT`（`auto_size`）时跳过对齐、强制从 0 开始。

### 6.3 subgrid

`lv_grid.c:291-312` / `391-412`：子容器未定义自己的 template 时，从父容器 template 中按
`(pos, span)` **切片复制**出一段作为自己的 template（`lv_malloc` + `lv_memcpy` + 追加 `TEMPLATE_LAST`）。
这是 CSS `display: subgrid` 的简化版 —— 只继承 track 尺寸，不共享 track 定位。
每次布局都要 malloc/free 一次（见 §8.6）。

### 6.4 STRETCH 与 `w_layout`

`item_repos()` 中 `LV_GRID_ALIGN_STRETCH` 会置 `item->w_layout = 1`（`lv_grid.c:582`），
其余对齐方式置 0。该标志随后被 `lv_obj_refr_size()` 读取（`lv_obj_pos.c:188, 194`），
使 style 中的 width 让位于布局计算结果。Flex 的 grow 走的是同一机制（`lv_flex.c:493-500`）。

### 6.5 越界容错

`item_repos()` 对 `col_pos` / `row_pos` / `col_span` / `row_span` 逐项夹紧并 `LV_LOG_WARN`
（`lv_grid.c:492-536`）。相比 Flex，Grid 的输入校验更完备。

---

## 7. 屏幕级响应：DPI、断点、分辨率变更

### 7.1 DPI 缩放

`include/lvgl/display/lv_display.h:764-765`：

```c
#define LV_DPX_CALC(dpi, n)   ((n) == 0 ? 0 : LV_MAX((((dpi) * (n) + 80) / 160), 1))
#define LV_DPX(n)             LV_DPX_CALC(lv_display_get_dpi(NULL), n)
```

以 160 DPI 为基准做线性缩放，`+80` 实现四舍五入，结果下限钳到 1（避免 1px 边框在低 DPI 下消失）。
功能上等价于 CSS 的 `rem` / dp。

### 7.2 主题断点

`src/themes/default/lv_theme_default.c:640-647`：

```c
int32_t greater_res = LV_MAX(hor_res, ver_res);
if(greater_res <= 320)     new_size = DISP_SMALL;
else if(greater_res < 720) new_size = DISP_MEDIUM;
else                       new_size = DISP_LARGE;
```

三档断点驱动全部内建样式（`PAD_DEF` / `PAD_SMALL` / `PAD_TINY` / `RADIUS_DEFAULT` 等宏，`lv_theme_default.c:26-44`），
且**与 DPI 缩放叠加**：`LV_DPX_CALC(theme->disp_dpi, theme->disp_size == DISP_LARGE ? 24 : ...)`。

`demos/widgets` 用同样的三档断点做布局分支（`lv_demo_widgets_components.c:60-62`），
包括在 DISP_LARGE 时给 tab bar 加 `LV_HOR_RES / 2` 的左内边距并塞入 logo。
**这就是 LVGL 官方推荐的 "media query" 写法 —— 应用层手写 if/else，框架不提供声明式支持。**

### 7.3 分辨率 / 旋转变更

`src/display/lv_display.c:1390-1425`：

```c
static void update_resolution(lv_display_t * disp)
{
    /* 1. 改写全部 screen 与 4 个 layer 的 coords，各发一次 SIZE_CHANGED */
    /* 2. 清空失效区队列 */
    /* 3. lv_obj_tree_walk(NULL, invalidate_layout_cb, NULL);   ← 全树标脏 */
    /* 4. lv_display_send_event(disp, LV_EVENT_RESOLUTION_CHANGED, NULL); */
}
```

`lv_display_set_rotation()`（`lv_display.c:1023-1030`）复用同一函数，
配合 `lv_display_get_horizontal_resolution()` 中按 rotation 交换 hor/ver（`lv_display.c:318-334`），
实现了**旋转即重新布局**。

主题订阅了该事件（`lv_theme_default.c:687, 1239-1246`），
在分辨率变化时重新计算断点并 `lv_obj_report_style_change(NULL)` 刷新全部样式 ——
**这是 LVGL 中唯一一处真正自动化的"响应式重排"**。
注意其中还有一处防重入处理（`lv_theme_default.c:674-677`）：
刷新样式前先摘掉自己的事件回调，避免 `report_style_change` 递归回到 `lv_theme_default_init`。

> **注意**：`lv_obj_tree_walk(NULL, ...)`（`lv_obj_tree.c:754-767`）在 `obj == NULL` 时会遍历
> **所有 display 的所有 screen**，而不只是发生变化的那一个。多屏系统中单屏旋转会导致全系统布局失效。

---

## 8. 发现的问题与风险

以下为通读代码后确认的具体问题，按严重度排序。

### 8.1 Flex：OOM 路径导致空指针解引用 + 死循环

`src/layouts/flex/lv_flex.c:357-375`：

```c
t->grow_item_cnt++;                                   /* 先自增 */
if(t->grow_dsc_calc) {
    grow_dsc_t * new_dsc = lv_realloc(t->grow_dsc, sizeof(grow_dsc_t) * (t->grow_item_cnt));
    LV_ASSERT_MALLOC(new_dsc);
    if(new_dsc == NULL)
        return item_id;                               /* 提前返回，item_id 尚未递增 */
    ...
    t->grow_dsc = new_dsc;
}
```

若分配失败且失败发生在 track 的**第一个** grow item 上：

1. `t->grow_item_cnt == 1` 但 `t->grow_dsc == NULL`；
2. 返回的 `item_id == item_start_id`；
3. 回到 `flex_update`（`lv_flex.c:262-281`），`children_repos()` 被调用。
   其开头的 grow 求解循环 `while(grow_reiterate && t->grow_item_cnt)` 条件成立，
   随即执行 `t->grow_dsc[i].clamped`（`lv_flex.c:439`）→ **空指针解引用**；
4. 即便侥幸不崩，`track_first_item = next_track_first_item` 未推进 → **`while` 死循环**。

**影响范围**：默认配置 `LV_USE_ASSERT_MALLOC 1`（`lv_conf_template.h:507`）下，
`LV_ASSERT_HANDLER`（默认 `while(1);`）会先挂住，属于"可诊断的挂死"。
但**关闭该断言的生产配置会直接崩溃或死循环**。

**建议修复**：分配失败时回滚 `t->grow_item_cnt--`，并保证返回值推进（或让 `children_repos` 在
`grow_dsc == NULL` 时跳过 grow 求解）。

### 8.2 Grid：多处 malloc 未做任何检查

`lv_grid.c:307-308`、`317-318`、`415-416`：

```c
int32_t * col_templ_sub = lv_malloc(sizeof(int32_t) * (span + 1));
lv_memcpy(col_templ_sub, &col_templ[pos], sizeof(int32_t) * span);   /* 无 NULL 检查 */

c->x = lv_malloc(sizeof(int32_t) * c->col_num);
c->w = lv_malloc(sizeof(int32_t) * c->col_num);                       /* 无 LV_ASSERT_MALLOC */
```

Grid 比 Flex 更差 —— 连 `LV_ASSERT_MALLOC` 都没有，即使在默认调试配置下也**直接空指针写入**。

### 8.3 收敛循环无迭代上限

`lv_obj_pos.c:410-415` 的 `while(scr->scr_layout_inv)` 没有任何迭代计数保护。
在正常场景下由 §3.3 的一系列循环打破特判保证收敛，但：
- 自定义布局（`lv_layout_create`）若在 `layout_update_cb` 中无条件调用 `lv_obj_mark_layout_as_dirty()`，
  将直接锁死渲染线程；
- 目前既无迭代计数上限，也无超限时的 `LV_LOG_WARN`。

**建议**：加一个可配置的迭代上限（如 16 次）并在超限时打日志退出，把"静默挂死"变成"可诊断降级"。

### 8.4 重入保护静默返回过期几何

`lv_obj_pos.c:401-404`：

```c
if(update_layout_mutex) {
    LV_LOG_TRACE("Already running, returning");
    return;
}
```

`lv_obj_update_layout()` 的语义契约是"返回后几何数据是准确的"，
20+ 处 widget 代码依赖这一点（如 `lv_image.c:296` 的注释 `/*Be sure the object's size is calculated*/`）。
但在布局过程中触发的事件回调里再次调用它时，函数静默返回，调用方拿到**过期坐标**且无从察觉
（`LV_LOG_TRACE` 默认关闭）。这类 bug 极难定位。

### 8.5 溢出时对齐不退化，产生负间距

`place_content()`（`lv_flex.c:580-617`）与 `grid_align()`（`lv_grid.c:690-714`）在
`content_size > max_size` 时不做任何夹紧：

```c
case LV_FLEX_ALIGN_SPACE_BETWEEN:
    if(item_cnt > 1) *gap = (int32_t)(max_size - content_size) / (int32_t)(item_cnt - 1);   /* 可能为负 */
    break;
```

负 gap 会让子对象**互相重叠**。CSS 规范中 `space-between` / `space-around` / `space-evenly`
在溢出时退化为 `flex-start`（`safe` 行为）。这是一处与 CSS 的行为差异，
在动态内容（如文本变长）场景下会表现为"元素叠在一起"而非"溢出裁剪"。

### 8.6 布局路径上的堆分配

- **Flex**：每个 grow item 一次 `lv_realloc`（`lv_flex.c:360`），每个 track 一次 `lv_free`（`lv_flex.c:273`）。
  一个 8 项 grow 的 track 每帧产生 8 次 realloc。
- **Grid**：每次 `calc()` 4 次 `lv_malloc` + 4 次 `lv_free`（`lv_grid.c:317-318, 415-416, 275-281`），
  subgrid 再加 1 次。

在使用 `LV_STDLIB_BUILTIN` 的 MCU 上，这是**每帧的堆抖动**，长期运行有碎片化风险。
考虑到 track 内 grow item 数量通常很小，改为栈上小数组 + 溢出时才堆分配（small-buffer optimization）
会是低风险的改进。

### 8.7 `lv_obj_refr_pos()` 中 y 分支缺 `else`

`lv_obj_pos.c:855-863`：

```c
if(LV_COORD_IS_PCT(x)) {
    if(... == LV_SIZE_CONTENT) x = 0;
    else x = (pw * LV_COORD_GET_PCT(x)) / 100;      /* 有 else */
}

if(LV_COORD_IS_PCT(y)) {
    if(... == LV_SIZE_CONTENT) y = 0;
    y = (ph * LV_COORD_GET_PCT(y)) / 100;           /* 缺 else */
}
```

**当前行为无误** —— `y` 被置 0 后 `LV_COORD_GET_PCT(0) == 0`，最终仍得 0。
但这依赖于"0 的百分比解码恰好也是 0"这一巧合，一旦编码方案调整就会变成静默错误。
属于应当对齐的代码卫生问题。

### 8.8 文档与代码/头文件不一致

`docs/.../flex.mdx` 声明 `LV_FLEX_ALIGN_SPACE_{EVENLY,AROUND,BETWEEN}` "Does not apply to `track_cross_place`"，
但：
- 头文件 `include/lvgl/layouts/lv_flex.h:80` 写的是 `track_cross_place ... Any value of lv_flex_align_t`；
- 代码 `lv_flex.c:253` 确实把 `track_cross_place` 传给了同一个 `place_content()`，SPACE_* 分支会正常生效。

三者需要统一。

### 8.9 能力缺口（非 bug，但影响可用性）

- **padding / margin 不支持百分比**。全库中 `LV_COORD_IS_PCT` 的消费点只有：
  width/height/min/max（`lv_obj_pos.c`）、x/y、translate_x/y、transform_pivot_x/y（`lv_refr.c:579`）、
  以及 line points / span indent / arclabel radius 三处 widget 私有属性。
- **Grid track 不支持百分比**（见 §6.1），也没有 `minmax()` / `auto-fill` / `auto-fit`。
- **没有声明式断点**。响应不同屏幕尺寸必须在应用层手写 `if(disp_size == ...)`，
  且这些分支**只在创建 UI 时执行一次** —— 运行时分辨率变化只会重新跑布局与主题样式，
  不会重新执行应用的断点分支。真正的运行时自适应需要业务代码自己监听
  `LV_EVENT_RESOLUTION_CHANGED` 并重建 UI。

---

## 9. 与 CSS 的行为差异速查

| 特性 | CSS | LVGL 9.6 |
|------|-----|----------|
| 盒模型 | 默认 `content-box` | 恒为 `border-box`（`space = pad + border`） |
| `width: 100%` + margin | 溢出父容器 | **自动减去 margin**（`lv_obj_pos.c:124`） |
| 百分比精度 | 浮点 | 整数除法，无余数补偿 |
| `min/max-width: fit-content` | CSS3 起支持 | 原生支持（三元组独立求值） |
| flex `space-between` 溢出 | 退化为 `flex-start` | **产生负 gap，元素重叠** |
| flex 主轴 `fit-content` + wrap | 按 max-content 换行 | **禁用 wrap**（除非容器自身带 grow） |
| grid track 单位 | `px` / `fr` / `%` / `minmax()` / `auto-fill` | 仅 `px` / `fr`(≤100) / `content` |
| `subgrid` | 完整继承（含定位） | 仅切片继承 track 尺寸 |
| media query | 声明式 | 无，需应用层手写断点 |
| 布局求解 | 浏览器多趟布局 | 后序遍历 + 不动点迭代（无上限） |
| padding/margin 百分比 | 支持（基于父宽度） | 不支持 |

---

## 10. 实践建议

**给使用者：**

1. **`LV_PCT` 与 `LV_SIZE_CONTENT` 尽量不要出现在同一条父子链上**。
   不仅要多跑一趟迭代，还会触发 `w_ignore_size` 把子对象从内容测量中剔除，结果往往不符合直觉。
2. **在 `LV_SIZE_CONTENT` 容器里，子对象要么用起始对齐，要么保证 `x == 0`**，
   否则会被 `calc_content_width()` 静默忽略（§3.2）。
3. **需要立即读取几何时先调 `lv_obj_update_layout()`**，但要注意它在事件回调中可能静默失效（§8.4）；
   更稳妥的做法是改为监听 `LV_EVENT_SIZE_CHANGED` / `LV_EVENT_LAYOUT_CHANGED`。
4. **响应式尺寸一律走 `LV_DPX()`**，不要写死像素 —— 这是唯一能同时覆盖 DPI 与断点的手段。
5. **运行时旋转/改分辨率**：框架只会重排布局与主题样式；
   若 UI 结构本身要随断点变化（如横屏双栏 / 竖屏单栏），必须自行监听 `LV_EVENT_RESOLUTION_CHANGED` 重建。

**给维护者（按优先级）：**

1. 修复 §8.1 / §8.2 的分配失败路径 —— 这是唯二会导致崩溃/挂死的问题。
2. 给 §8.3 的收敛循环加迭代上限 + 超限日志。
3. 让 §8.5 的溢出对齐向 CSS 的 safe 行为看齐（至少 `LV_MAX(gap, 0)`）。
4. §8.6 的布局期堆分配改为 SBO。
5. §8.7 / §8.8 属代码卫生与文档一致性，成本低。
6. 中期可考虑：统一 Grid track 编码到 `SPEC` 机制以支持百分比（§6.1），
   以及为 padding/margin 补上百分比支持（§8.9）。

---

## 附：关键代码索引

| 主题 | 位置 |
|------|------|
| 坐标编码 | `include/lvgl/core/lv_area.h:206-238` |
| 动态尺寸求解 | `src/core/lv_obj_pos.c:103-181` |
| 尺寸刷新 + ignore_size | `src/core/lv_obj_pos.c:183-305` |
| 布局失效标记 | `src/core/lv_obj_pos.c:382-395` |
| 收敛循环 | `src/core/lv_obj_pos.c:397-421` |
| 对齐求解 | `src/core/lv_obj_pos.c:428-584`（align_to）、`837-946`（refr_pos） |
| 内容尺寸测量 | `src/core/lv_obj_pos.c:1422-1598` |
| 后序遍历 | `src/core/lv_obj_pos.c:1600-1623` |
| 布局注册表 | `src/layouts/lv_layout.c:39-99` |
| Flex 最小尺寸 | `src/layouts/flex/lv_flex.c:144-191` |
| Flex 主流程 | `src/layouts/flex/lv_flex.c:193-291` |
| Flex track 度量 | `src/layouts/flex/lv_flex.c:296-413` |
| Flex grow 求解 | `src/layouts/flex/lv_flex.c:432-462` |
| Flex 对齐 | `src/layouts/flex/lv_flex.c:580-617` |
| Grid 编码 | `src/layouts/grid/lv_grid.c:25-27` |
| Grid 列求解 | `src/layouts/grid/lv_grid.c:283-382` |
| Grid track 定位 | `src/layouts/grid/lv_grid.c:666-733` |
| Grid item 定位 | `src/layouts/grid/lv_grid.c:488-652` |
| 失效传播 | `src/core/lv_obj.c:1134-1158` |
| 样式驱动失效 | `src/core/lv_obj_style.c:248-292` |
| 每帧布局入口 | `src/core/lv_refr.c:400-407` |
| 分辨率变更 | `src/display/lv_display.c:1390-1425` |
| DPI 宏 | `include/lvgl/display/lv_display.h:764-765` |
| 主题断点 | `src/themes/default/lv_theme_default.c:640-687, 1239-1246` |
| Label 自身尺寸 | `src/widgets/label/lv_label.c:835-860` |
