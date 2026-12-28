/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef YLP_PD_SERVICE_H
#define YLP_PD_SERVICE_H
#include "registry.h"
#include "fastrpc-ylp.h"
int gyro_prepare(struct fastrpc_ylp_next *next, const struct fastrpc_invoke *msg);
int gyro_import(const struct fastrpc_ylp_next *next);
int snapshot_load(const char *file);
int answer(struct exchange *x);
void counts(void);
#endif
