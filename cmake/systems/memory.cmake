# =============================================================================
# Rainfall - Memory / Save Data
# =============================================================================

set(MEMORY_FOLDER ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/memcard)

list(APPEND RAINFALL_SOURCES
    ${MEMORY_FOLDER}/card.cpp
)
