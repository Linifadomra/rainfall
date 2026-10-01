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
        ${DOLPHIN_FOLDER}/card/CARDOperation.cpp
        ${DOLPHIN_FOLDER}/card/CARDInit.cpp
        ${DOLPHIN_FOLDER}/card/CARDStat.cpp
        # thp
        ${DOLPHIN_FOLDER}/thp/THP.cpp
        # pad
        ${DOLPHIN_FOLDER}/pad/PAD.cpp
        # gx
        ${DOLPHIN_FOLDER}/gx/GXVerify.cpp
        # ai
        ${DOLPHIN_FOLDER}/ai/AI.cpp
        # mcc / fio
        ${DOLPHIN_FOLDER}/mcc/MCC.cpp
        ${DOLPHIN_FOLDER}/mcc/FIO.cpp
        # ax
        ${DOLPHIN_FOLDER}/ax/AX.cpp
        ${DOLPHIN_FOLDER}/ax/AXAlloc.cpp
        ${DOLPHIN_FOLDER}/ax/AXAux.cpp
        ${DOLPHIN_FOLDER}/ax/AXProf.cpp
        ${DOLPHIN_FOLDER}/ax/AXVPB.cpp
        ${DOLPHIN_FOLDER}/ax/AXOut.cpp
        # axfx
        ${DOLPHIN_FOLDER}/ax/fx/AXFX.cpp
        ${DOLPHIN_FOLDER}/ax/fx/chorus.cpp
        ${DOLPHIN_FOLDER}/ax/fx/delay.cpp
        ${DOLPHIN_FOLDER}/ax/fx/reverb_hi.cpp
        ${DOLPHIN_FOLDER}/ax/fx/reverb_std.cpp
)

if(RAINFALL_INCLUDE_GX_API)
    list(APPEND RAINFALL_DOLPHIN_SOURCES
        # gx
        ${DOLPHIN_FOLDER}/gx/GX.cpp
    )
endif()
