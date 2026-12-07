cmake_minimum_required(VERSION 3.5)

if (NOT ${CROSS_COMPILE} STREQUAL "")
    add_definitions(-DLV_MAKE_BY_MIPS)    
    set(CMAKE_C_COMPILER ../../../../${CROSS_COMPILE})   
endif()

message(====================)
message("lvgl_8_4 COMPILER:" ${CMAKE_C_COMPILER})
message(====================)

file(GLOB_RECURSE SOURCES src/*.c)

if (NOT ${BUILD_SHARED_LIBS} STREQUAL "Off")
    add_library(lvgl SHARED ${SOURCES})
else ()
    add_library(lvgl STATIC ${SOURCES})
endif()

include_directories(${CMAKE_CURRENT_SOURCE_DIR})
add_definitions(-DLV_LVGL_H_INCLUDE_SIMPLE)
add_definitions(-DLV_CONF_INCLUDE_SIMPLE)

set(FREETYPE_LIB_PATH ${CMAKE_CURRENT_SOURCE_DIR}/../../build/lib/libfreetype.a)
set(FREETYPE_INCLUDE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/../../build/include/freetype2/)
include_directories(${FREETYPE_INCLUDE_PATH})
add_library(freetype STATIC IMPORTED)
set_property(TARGET freetype PROPERTY IMPORTED_LOCATION ${FREETYPE_LIB_PATH})
target_link_libraries(lvgl freetype)

SET(CMAKE_INSTALL_PREFIX ${CMAKE_CURRENT_SOURCE_DIR}/../../build/include/lvgl)
# 设置调试模式编译
set(CMAKE_BUILD_TYPE Debug)

# 添加调试选项
if(DEFINED MAKE_OPTIMIZE_COMPILATION)
    if(${MAKE_OPTIMIZE_COMPILATION} STREQUAL "On")
        set(CMAKE_C_FLAGS_DEBUG "-g -O3")
        message(STATUS "MAKE_OPTIMIZE_COMPILATION is On")
    else()
        set(CMAKE_C_FLAGS_DEBUG "-g -O0")
        message(STATUS "MAKE_OPTIMIZE_COMPILATION is not On")
    endif()
else()
    message(STATUS "MAKE_OPTIMIZE_COMPILATION is not defined")
endif()

# 添加屏幕分辨率宏
if(DEFINED MAKE_SCREEN_RESOLUTION)
    if(${MAKE_SCREEN_RESOLUTION} STREQUAL 1)
        add_definitions(-DMAKE_SCREEN_RESOLUTION=1)
        message(STATUS "MAKE_SCREEN_RESOLUTION is 1")
    elseif(${MAKE_SCREEN_RESOLUTION} STREQUAL 2)
        add_definitions(-DMAKE_SCREEN_RESOLUTION=2)
        message(STATUS "MAKE_SCREEN_RESOLUTION is 2")
    endif()
else()
    message(STATUS "MAKE_SCREEN_RESOLUTION is not defined")
endif()

# 添加图片缓存宏
if(DEFINED MAKE_IMG_CACHE)
    if(${MAKE_IMG_CACHE} STREQUAL "On")
        add_definitions(-DMAKE_IMG_CACHE)
        message(STATUS "MAKE_IMG_CACHE is On")
    endif()
else()
    message(STATUS "MAKE_IMG_CACHE is not defined")
endif()

# 添加vsync宏
if(DEFINED MAKE_FBIO_WAITFORVSYNC)
    if(${MAKE_FBIO_WAITFORVSYNC} STREQUAL "1")
        add_definitions(-DMAKE_FBIO_WAITFORVSYNC)
        message(STATUS "MAKE_FBIO_WAITFORVSYNC is defined")
    endif()
else()
    message(STATUS "MAKE_FBIO_WAITFORVSYNC is not defined")
endif()

install(TARGETS lvgl
        ARCHIVE DESTINATION ${CMAKE_CURRENT_SOURCE_DIR}/../../build/lib
        LIBRARY DESTINATION ${CMAKE_CURRENT_SOURCE_DIR}/../../build/lib)
install(FILES lvgl.h DESTINATION "${CMAKE_INSTALL_PREFIX}")

file(GLOB_RECURSE HEADER_FILES src/*.h)
foreach(HEADER ${HEADER_FILES})
    get_filename_component(HEADER_DIR "${HEADER}" DIRECTORY)
    file(RELATIVE_PATH RELATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}" "${HEADER_DIR}")
    install(FILES "${HEADER}" DESTINATION "${CMAKE_INSTALL_PREFIX}/${RELATIVE_PATH}")
endforeach()
