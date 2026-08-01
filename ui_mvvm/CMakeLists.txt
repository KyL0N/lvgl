# ui_mvvm —— LVGL 之上的声明式 / 响应式 UI 层
#
# 独立构建（含自检程序）：
#   cmake -S ui_mvvm -B build/ui_mvvm && cmake --build build/ui_mvvm -j
#   ./build/ui_mvvm/ui_mvvm_test
#
# 集成进已有工程：直接把 ui_mvvm/*.c 加进源文件列表，
# 并把 ui_mvvm/ 加进 include 路径即可，不需要修改 LVGL 本体。

cmake_minimum_required(VERSION 3.12.4)
project(ui_mvvm LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

option(UI_MVVM_BUILD_TESTS "Build the headless self-test" ON)

set(UI_MVVM_DIR ${CMAKE_CURRENT_LIST_DIR})
get_filename_component(LVGL_DIR ${UI_MVVM_DIR}/.. ABSOLUTE)

# ---------------------------------------------------------------- LVGL
if(NOT TARGET lvgl)
  set(LV_BUILD_CONF_PATH ${UI_MVVM_DIR}/test/lv_conf.h CACHE STRING "")
  set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
  add_subdirectory(${LVGL_DIR} ${CMAKE_CURRENT_BINARY_DIR}/lvgl)
endif()

# ---------------------------------------------------------------- ui_mvvm
add_library(ui_mvvm STATIC
  ${UI_MVVM_DIR}/ui_declarative.c
  ${UI_MVVM_DIR}/ui_widgets.c
  ${UI_MVVM_DIR}/ui_reactive.c
  ${UI_MVVM_DIR}/ui_responsive.c
  ${UI_MVVM_DIR}/ui_modal.c
  ${UI_MVVM_DIR}/ui_http.c
  ${UI_MVVM_DIR}/ui_json.c
  ${UI_MVVM_DIR}/ui_linux_async.c)

target_include_directories(ui_mvvm PUBLIC ${UI_MVVM_DIR})
target_link_libraries(ui_mvvm PUBLIC lvgl)

find_package(Threads REQUIRED)
target_link_libraries(ui_mvvm PUBLIC Threads::Threads)

target_compile_options(ui_mvvm PRIVATE -Wall -Wextra)

# ---------------------------------------------------------------- 示例
add_library(ui_mvvm_demo STATIC
  ${UI_MVVM_DIR}/demo/custom_widgets.c
  ${UI_MVVM_DIR}/demo/dashboard_vm.c
  ${UI_MVVM_DIR}/demo/dashboard_view.c)

target_link_libraries(ui_mvvm_demo PUBLIC ui_mvvm)
target_compile_options(ui_mvvm_demo PRIVATE -Wall -Wextra)

# ---------------------------------------------------------------- 桌面示例
add_library(ui_desktop STATIC
  ${UI_MVVM_DIR}/desktop/desk_wm.c
  ${UI_MVVM_DIR}/desktop/desk_wm_view.c
  ${UI_MVVM_DIR}/desktop/desk_chrome.c
  ${UI_MVVM_DIR}/desktop/desk_apps.c
  ${UI_MVVM_DIR}/desktop/desk_datetime.c
  ${UI_MVVM_DIR}/desktop/desk_calendar.c
  ${UI_MVVM_DIR}/desktop/desktop_vm.c
  ${UI_MVVM_DIR}/desktop/desktop_view.c
  ${UI_MVVM_DIR}/desktop/desk_theme.c
  ${UI_MVVM_DIR}/desktop/desktop_timers.c)

target_link_libraries(ui_desktop PUBLIC ui_mvvm)
target_compile_options(ui_desktop PRIVATE -Wall -Wextra)

# 无显示器截图工具：把三种外壳各渲染一张 BMP
add_executable(ui_desktop_shot ${UI_MVVM_DIR}/desktop/main_shot.c)
target_link_libraries(ui_desktop_shot PRIVATE ui_desktop)
target_compile_options(ui_desktop_shot PRIVATE -Wall -Wextra)

# ---------------------------------------------------------------- 自检
if(UI_MVVM_BUILD_TESTS)
  add_executable(ui_mvvm_test ${UI_MVVM_DIR}/test/ui_mvvm_test.c)
  target_link_libraries(ui_mvvm_test PRIVATE ui_mvvm_demo ui_desktop)
  target_compile_definitions(ui_mvvm_test PRIVATE
    UI_MVVM_FIXTURE_DIR="${UI_MVVM_DIR}/desktop/fixtures")
  target_compile_options(ui_mvvm_test PRIVATE -Wall -Wextra)

  enable_testing()
  add_test(NAME ui_mvvm_test COMMAND ui_mvvm_test)
endif()
