/*
 * Copyright (c) 2026, Arm Limited and Contributors. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef APOLLO_QVP_DPE_H
#define APOLLO_QVP_DPE_H

#include <common/debug.h>

/* Certificate ID used for AP measurements, includes: FW_CONF - BL33 */
#define DPE_AP_FW_CERT_ID		0x300

/* Common definition */
#define DPE_CERT_ID_SAME_AS_PARENT	0xFFFFFFFF

/*
 * Target Locality:
 *    The goal is to specify that a certain component is expected to run and
 *    thereby send DPE commands from a given security domain. RSE is capable of
 *    distinguishing the client's locality based on the MHU channel used for
 *    communication.
 *    Defines here must match with RSE side:
 */
#define LOCALITY_CURRENT       -1
#define LOCALITY_NONE		0
#define LOCALITY_AP_S		3
#define LOCALITY_AP_NS		4

/* Check if we can skip DICE attestation due to warm boot */
bool is_attest_skippable(void);

#endif /* APOLLO_QVP_DPE_H */
