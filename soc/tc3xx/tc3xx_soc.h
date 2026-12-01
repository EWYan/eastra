/* SPDX-License-Identifier: Apache-2.0 */
#ifndef EAS_TC3XX_SOC_H
#define EAS_TC3XX_SOC_H
#include <stdint.h>
void tc3xx_soc_init(void);
uint32_t tricore_cpu_endinit_clear(void);
void tricore_cpu_endinit_set(uint32_t password);
#endif
