# =============================================================================
# Rainfall - Dynamic Libraries
# =============================================================================

set(MEMORY_FOLDER ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/dyn)

if(RAINFALL_3DS_BUILD)
    set(RAINFALL_MODULE_SOURCES)
else()
set(RAINFALL_MODULE_SOURCES
    ${MEMORY_FOLDER}/module.cpp
    ${MEMORY_FOLDER}/module_c.cpp
)
endif()
