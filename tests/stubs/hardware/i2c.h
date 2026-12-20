/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
typedef struct i2c_inst i2c_inst_t;
int i2c_write_timeout_us(i2c_inst_t *, uint8_t, const uint8_t *, size_t, bool, unsigned);
