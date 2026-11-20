#ifndef GXT_API_H
#define GXT_API_H

#ifdef GEKKO
#include "ogc_map.h"
#else
#include <dolphin/gx.h>
#endif

#define GXT_WIDTH 640
#define GXT_HEIGHT 480
#define GXT_WARMUP_FRAMES 3

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char* name;
    void (*draw)(void);
    int displayList;
} GxtTest;

extern const GxtTest* const gxt_all[];
extern const int gxt_all_count;

#ifdef __cplusplus
}
#endif

#define GXT_TEST(area, test_name) const GxtTest gxt_test_##area##_##test_name = {#area "/" #test_name, draw, 1}
#define GXT_TEST_NO_DISPLAY_LIST(area, test_name) \
    const GxtTest gxt_test_##area##_##test_name = {#area "/" #test_name, draw, 0}

#endif
