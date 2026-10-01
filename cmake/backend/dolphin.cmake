# =============================================================================
# Rainfall - Dolphin SDK
# =============================================================================

set(DOLPHIN_FOLDER ${CMAKE_CURRENT_SOURCE_DIR}/src/dolphin)

set(RAINFALL_DOLPHIN_SOURCES
        ${DOLPHIN_FOLDER}/dolphin_pc.cpp
        ${DOLPHIN_FOLDER}/os_pc.cpp
        ${DOLPHIN_FOLDER}/dvd.cpp
        # os
        ${DOLPHIN_FOLDER}/os/OS.cpp
        ${DOLPHIN_FOLDER}/os/OSAlloc.cpp
        ${DOLPHIN_FOLDER}/os/OSContext.cpp
        ${DOLPHIN_FOLDER}/os/OSInterrupt.cpp
        ${DOLPHIN_FOLDER}/os/OSThread.cpp
        ${DOLPHIN_FOLDER}/os/OSMemory.cpp
        ${DOLPHIN_FOLDER}/os/OSLink.cpp
        # mtx
        ${DOLPHIN_FOLDER}/mtx/mtx.cpp
        ${DOLPHIN_FOLDER}/mtx/quat.cpp
        # vi
        ${DOLPHIN_FOLDER}/vi/vi.cpp
        # ar
        ${DOLPHIN_FOLDER}/ar/ar.cpp
        ${DOLPHIN_FOLDER}/ar/arq.cpp
        # si
        ${DOLPHIN_FOLDER}/si/SISamplingRate.cpp
        # card
        ${DOLPHIN_FOLDER}/card/CARDBios.cpp
        ${DOLPHIN_FOLDER}/card/CARDCheck.cpp
        ${DOLPHIN_FOLDER}/card/CARDCreate.cpp
        ${DOLPHIN_FOLDER}/card/CARDDelete.cpp
        ${DOLPHIN_FOLDER}/card/CARDMount.cpp
        ${DOLPHIN_FOLDER}/card/CARDNet.cpp
        ${DOLPHIN_FOLDER}/card/CARDOpen.cpp
        ${DOLPHIN_FOLDER}/card/CARDWrite.cpp
        ${DOLPHIN_FOLDER}/card/CARDInit.cpp
        ${DOLPHIN_FOLDER}/card/CARDStat.cpp
        # thp
        ${DOLPHIN_FOLDER}/thp/THP.cpp
        # pad
        ${DOLPHIN_FOLDER}/pad/PAD.cpp
        # gx
        ${DOLPHIN_FOLDER}/gx/GXVerify.cpp
)

if(NOT (RAINFALL_INCLUDE_AUDIO AND (RAINFALL_3DS_BUILD OR RAINFALL_SWITCH_BUILD)))
    list(APPEND RAINFALL_DOLPHIN_SOURCES
        ${DOLPHIN_FOLDER}/ai/AI.cpp
    )
endif()

if(RAINFALL_INCLUDE_GX_API)
    list(APPEND RAINFALL_DOLPHIN_SOURCES
        # gx
        ${DOLPHIN_FOLDER}/gx/GX.cpp
    )
endif()
