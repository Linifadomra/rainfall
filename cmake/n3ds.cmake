set(HAS_SDL3 FALSE)
set(HAS_SDL3_GPU FALSE)
set(HAS_SHADERCROSS FALSE)
set(HAS_OPENGL FALSE)

if(NOT DEFINED DEVKITPRO AND DEFINED ENV{DEVKITPRO})
    set(DEVKITPRO $ENV{DEVKITPRO})
endif()

find_program(RAINFALL_PICASSO_EXE picasso
    HINTS ${DEVKITPRO}/tools/bin)
find_program(RAINFALL_BIN2S_EXE bin2s
    HINTS ${DEVKITPRO}/tools/bin)

if(NOT RAINFALL_PICASSO_EXE OR NOT RAINFALL_BIN2S_EXE)
    message(FATAL_ERROR
        "RAINFALL_3DS_BUILD requires devkitPro's picasso and bin2s")
endif()

if(NOT TARGET rainfall_ctr_sdk)
    add_library(rainfall_ctr_sdk INTERFACE)
    find_path(RAINFALL_CTRU_INCLUDE_DIR 3ds.h
        HINTS ${DEVKITPRO}/libctru/include
        NO_CMAKE_FIND_ROOT_PATH)
    find_library(RAINFALL_CITRO3D_LIB citro3d
        HINTS ${DEVKITPRO}/libctru/lib
        NO_CMAKE_FIND_ROOT_PATH)
    find_library(RAINFALL_CTRU_LIB ctru
        HINTS ${DEVKITPRO}/libctru/lib
        NO_CMAKE_FIND_ROOT_PATH)
    if(NOT RAINFALL_CTRU_INCLUDE_DIR OR NOT RAINFALL_CITRO3D_LIB
       OR NOT RAINFALL_CTRU_LIB)
        message(FATAL_ERROR
            "RAINFALL_3DS_BUILD requires libctru and citro3d")
    endif()
    target_include_directories(rainfall_ctr_sdk INTERFACE
        ${RAINFALL_CTRU_INCLUDE_DIR})
    target_link_libraries(rainfall_ctr_sdk INTERFACE
        ${RAINFALL_CITRO3D_LIB} ${RAINFALL_CTRU_LIB})
endif()
