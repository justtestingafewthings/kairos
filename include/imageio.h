#pragma once

#include <stddef.h>

/* Reject non-regular inputs, directory or block device outputs, and outputs that refer to the input. */
int kairos_check_paths(const char *input, const char *output);

/* Regular outputs are replaced only after the complete buffer has been written. */
int kairos_write_image(const char *input, const char *output,
    const void *data, size_t size);
