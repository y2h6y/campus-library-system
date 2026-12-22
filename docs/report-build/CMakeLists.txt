# 报告截图工具：离屏渲染登录框、管理员各页、读者各页
# 先构建主项目（cmake --build build），再：
#   cmake -S docs/report-build -B /tmp/report-shots -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"
#   cmake --build /tmp/report-shots
#   QT_QPA_PLATFORM=offscreen /tmp/report-shots/report-shots <输出目录>
cmake_minimum_required(VERSION 3.21)
project(report_shots LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)

find_package(Qt6 REQUIRED COMPONENTS Core Sql Widgets)

add_executable(report-shots screenshots.cpp)
target_include_directories(report-shots PRIVATE ${REPO_ROOT}/include ${REPO_ROOT}/ui)
target_link_libraries(report-shots PRIVATE
    ${REPO_ROOT}/build/liblibrary_ui.a
    ${REPO_ROOT}/build/liblibrary_core.a
    Qt6::Widgets Qt6::Sql Qt6::Core)
