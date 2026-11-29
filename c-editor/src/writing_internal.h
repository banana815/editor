#ifndef CE_WRITING_INTERNAL_H
#define CE_WRITING_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static inline int64_t writing_utc_day(int64_t seconds) {
    return seconds / 86400 - (seconds % 86400 < 0);
}

/* Validate recognized writing sidecars in a workspace bundle before committing
 * its contents. Other relative paths belong to their respective owners. */
bool ce_writing_validate_sidecar(const char *relative,const char *bytes,size_t size,char *error,size_t capacity);

#endif
