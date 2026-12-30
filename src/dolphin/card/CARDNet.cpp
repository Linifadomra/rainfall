#include "__card.hpp"

s32 CARDGetSerialNo(s32 chan, u64* serialNo) {
    return rainfall::card::internal::getSerialNo(chan, serialNo);
}
