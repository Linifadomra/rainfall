#include <stdint.h>

#include "revolution/tpl.h"
#include "revolution/os.h"

void TPLBind(TPLPalettePtr ptr) {
    u16 i;

    if (ptr->versionNumber != 2142000) {
        OSPanic(__FILE__, 0x19, "invalid version number for texture palette");
    }

    ptr->descriptorArray = (TPLDescriptorPtr)((uintptr_t)ptr->descriptorArray + (uintptr_t)ptr);

    for (i = 0; i < ptr->numDescriptors; i++) {
        if (ptr->descriptorArray[i].textureHeader) {
            ptr->descriptorArray[i].textureHeader = (TPLHeaderPtr)((uintptr_t)ptr->descriptorArray[i].textureHeader + (uintptr_t)ptr);

            if (!ptr->descriptorArray[i].textureHeader->unpacked) {
                ptr->descriptorArray[i].textureHeader->data = (char*)((uintptr_t)ptr->descriptorArray[i].textureHeader->data + (uintptr_t)ptr);
                ptr->descriptorArray[i].textureHeader->unpacked = 1;
            }
        }

        if (ptr->descriptorArray[i].CLUTHeader) {
            ptr->descriptorArray[i].CLUTHeader = (TPLClutHeaderPtr)((uintptr_t)ptr->descriptorArray[i].CLUTHeader + (uintptr_t)ptr);

            if (!ptr->descriptorArray[i].CLUTHeader->unpacked) {
                ptr->descriptorArray[i].CLUTHeader->data = (char*)((uintptr_t)ptr->descriptorArray[i].CLUTHeader->data + (uintptr_t)ptr);
                ptr->descriptorArray[i].CLUTHeader->unpacked = 1;
            }
        }
    }
}

TPLDescriptorPtr TPLGet(TPLPalettePtr ptr, u32 id) {
    id %= ptr->numDescriptors;
    return &ptr->descriptorArray[id];
}
