cmake_minimum_required(VERSION 3.16)
project(simnow_ctp_demo LANGUAGES CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)  # 导出 compile_commands.json，让 IDE/clangd 识别 CTP 头文件路径

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# CTP SPI 回调里有不少未使用形参，统一忽略。
add_compile_options(-Wall -Wextra -Wno-unused-parameter)

find_package(Threads REQUIRED)

# ---- 第三方路径 ----
set(CTP_DIR ${CMAKE_SOURCE_DIR}/third_party/ctp)
set(CTP_INC ${CTP_DIR}/include)
set(CTP_LIB ${CTP_DIR}/lib)

add_executable(simnow_ctp_demo
  src/main.cpp
  src/Config.cpp
  src/MdHandler.cpp
  src/TraderHandler.cpp
  src/PositionManager.cpp
  src/Strategy.cpp
)

target_include_directories(simnow_ctp_demo PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CTP_INC}
  ${CMAKE_SOURCE_DIR}/third_party/json/include
)

# CTP 的 .so 既没有 lib 前缀、也没有 SONAME：
#  - 用 -l:<文件名> 按精确文件名链接（绕过 lib 前缀约定）
#  - 这样 DT_NEEDED 只记录纯文件名（无路径），运行时由下面绝对路径的 RUNPATH 解析
target_link_directories(simnow_ctp_demo PRIVATE ${CTP_LIB})
target_link_libraries(simnow_ctp_demo PRIVATE
  "-l:thostmduserapi_se.so"
  "-l:thosttraderapi_se.so"
  Threads::Threads
)

# 运行时让程序找到 third_party/ctp/lib 下的 .so（绝对路径 rpath）。
set_target_properties(simnow_ctp_demo PROPERTIES
  BUILD_RPATH   "${CTP_LIB}"
  INSTALL_RPATH "${CTP_LIB}"
)

# ---- Strategy 算法单元测试（纯 C++，不依赖 CTP）----
enable_testing()
add_executable(test_strategy tests/test_strategy.cpp src/Strategy.cpp)
target_include_directories(test_strategy PRIVATE ${CMAKE_SOURCE_DIR}/src)
add_test(NAME strategy_logic COMMAND test_strategy)

add_executable(test_position_logic tests/test_position_logic.cpp src/PositionManager.cpp)
target_include_directories(test_position_logic PRIVATE ${CMAKE_SOURCE_DIR}/src ${CTP_INC})
add_test(NAME position_logic COMMAND test_position_logic)
