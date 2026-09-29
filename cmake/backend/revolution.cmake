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
        ${REVOLUTION_FOLDER}/MEM.cpp
        ${REVOLUTION_FOLDER}/GD.cpp
        ${REVOLUTION_FOLDER}/SC.cpp
        ${REVOLUTION_FOLDER}/NAND.cpp
        ${REVOLUTION_FOLDER}/WPAD.cpp
        ${REVOLUTION_FOLDER}/KPAD.cpp
        ${REVOLUTION_FOLDER}/VF.cpp
        ${REVOLUTION_FOLDER}/NWC24.cpp
)
