# =============================================================================
# Rainfall - Revolution SDK
# =============================================================================

set(REVOLUTION_FOLDER ${CMAKE_CURRENT_SOURCE_DIR}/src/revolution)

set(RAINFALL_REVOLUTION_SOURCES
        # tpl
        ${REVOLUTION_FOLDER}/TPL.cpp
        # arc
        ${REVOLUTION_FOLDER}/ARC.cpp
        # wenc
        ${REVOLUTION_FOLDER}/WENC.cpp
        # mtx
        ${REVOLUTION_FOLDER}/MTXTrig.cpp
        ${REVOLUTION_FOLDER}/MTX44.cpp
        ${REVOLUTION_FOLDER}/QUATMtx.cpp
        # rso
        ${REVOLUTION_FOLDER}/RSO.cpp
)
