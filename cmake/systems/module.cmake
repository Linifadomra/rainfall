# =============================================================================
# Rainfall - Dynamic Libraries
# =============================================================================

set(MEMORY_FOLDER ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/dyn)

list(APPEND RAINFALL_SOURCES
    ${MEMORY_FOLDER}/module.cpp
    ${MEMORY_FOLDER}/module_c.cpp
)
