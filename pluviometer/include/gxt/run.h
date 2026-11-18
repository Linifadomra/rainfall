#ifndef GXT_RUN_H
#define GXT_RUN_H

#include "gxt.h"

static void gxt_run(const GxtTest* test) {
    gxt_baseline();
    test->draw();
}

#endif
