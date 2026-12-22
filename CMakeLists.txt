cmake_minimum_required(VERSION 3.21)
project(CampusLibrary VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

if (MSVC)
    add_compile_options(/utf-8 /W4)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(Qt6 6.2 REQUIRED COMPONENTS Core Sql Widgets Test)

# ---------------------------------------------------------------------------
# 核心库：业务层 + 数据访问层（不依赖 Qt Widgets，便于命令行工具与测试复用）
# ---------------------------------------------------------------------------
add_library(library_core STATIC
    src/data/Database.cpp
    src/data/BookRepository.cpp
    src/data/ReaderRepository.cpp
    src/data/LoanRepository.cpp
    src/data/StatsRepository.cpp
    src/data/UserRepository.cpp
    src/data/ReservationRepository.cpp
    src/service/LibraryService.cpp
)
target_include_directories(library_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(library_core PUBLIC Qt6::Core Qt6::Sql)

# ---------------------------------------------------------------------------
# 界面库（界面层）：与主程序分离，便于离屏测试复用
# ---------------------------------------------------------------------------
add_library(library_ui STATIC
    ui/Page.h
    ui/MainWindow.cpp
    ui/MainWindow.h
    ui/BookPage.cpp
    ui/BookPage.h
    ui/ReaderPage.cpp
    ui/ReaderPage.h
    ui/LoanPage.cpp
    ui/LoanPage.h
    ui/QueryPage.cpp
    ui/QueryPage.h
    ui/StatsPage.cpp
    ui/StatsPage.h
    ui/LoginDialog.cpp
    ui/LoginDialog.h
    ui/MyLoansPage.cpp
    ui/MyLoansPage.h
    ui/ReservationsPage.cpp
    ui/ReservationsPage.h
    ui/MyReservationsPage.cpp
    ui/MyReservationsPage.h
)
target_include_directories(library_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/ui)
target_link_libraries(library_ui PUBLIC library_core Qt6::Widgets)

find_package(Qt6 REQUIRED COMPONENTS Test)

add_executable(campus-library src/main.cpp)
target_link_libraries(campus-library PRIVATE library_ui)

# ---------------------------------------------------------------------------
# 命令行工具
# ---------------------------------------------------------------------------
add_executable(lib-datagen   tools/datagen_main.cpp)
add_executable(lib-benchmark tools/benchmark_main.cpp)
add_executable(lib-consistency tools/consistency_main.cpp)
foreach(t lib-datagen lib-benchmark lib-consistency)
    target_link_libraries(${t} PRIVATE library_core)
endforeach()

# ---------------------------------------------------------------------------
# 单元测试
# ---------------------------------------------------------------------------
enable_testing()
add_executable(lib-tests tests/test_core.cpp)
target_link_libraries(lib-tests PRIVATE library_core Qt6::Test)
add_test(NAME core-tests COMMAND lib-tests)

# 界面离屏冒烟测试：无显示器环境也能验证 Qt 界面可正常构建
add_executable(lib-ui-tests tests/test_ui.cpp)
target_link_libraries(lib-ui-tests PRIVATE library_ui Qt6::Test)
add_test(NAME ui-tests COMMAND lib-ui-tests)
set_tests_properties(ui-tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR})

# 实验脚本的便捷目标
add_custom_target(experiments
    COMMAND ${CMAKE_COMMAND} -E echo "运行 scripts/run_experiments.sh 执行全部实验"
    VERBATIM)
