cmake_minimum_required(VERSION 3.21)

project(ImgLabel VERSION 1.1.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(imglabel_core STATIC
    src/capture.cpp
    src/capture_fixture.cpp
    src/model.cpp
    src/overlay.cpp
    src/paint.cpp
    src/toolbar.cpp)
target_include_directories(imglabel_core PUBLIC src)
target_compile_definitions(imglabel_core PUBLIC
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
target_compile_options(imglabel_core PUBLIC
    $<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/utf-8>)
target_link_libraries(imglabel_core PUBLIC
    shell32 advapi32 comctl32 d2d1 dwrite ole32 windowscodecs shcore dwmapi imm32
    uuid gdi32 user32)

add_executable(ImgLabel WIN32 src/main.cpp src/app.rc)
target_link_libraries(ImgLabel PRIVATE imglabel_core)
target_link_options(ImgLabel PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/MANIFEST:NO>)
install(TARGETS ImgLabel RUNTIME DESTINATION .)

include(CTest)
if(BUILD_TESTING)
    add_custom_target(imglabel_tests)
    foreach(test_name IN ITEMS capture_test model_test paint_test toolbar_test)
        add_executable(${test_name} "tests/${test_name}.cpp")
        target_link_libraries(${test_name} PRIVATE imglabel_core)
        target_compile_options(${test_name} PRIVATE
            $<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/UNDEBUG>)
        add_test(NAME ${test_name} COMMAND ${test_name})
        add_dependencies(imglabel_tests ${test_name})
    endforeach()
endif()
