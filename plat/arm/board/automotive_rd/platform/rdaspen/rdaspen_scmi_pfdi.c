/*
 * Copyright (c) 2025-2026, Arm Limited and Contributors. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <assert.h>
#include <common/debug.h>
#include <drivers/arm/css/css_mhu_doorbell.h>
#include <drivers/arm/css/scmi.h>
#include <services/pfdi.h>

#include "scmi_private.h"

#define PFDI_PROTOCOL_ID	U(0x90)
#define PFDI_OOR_STATUS		U(3)
#define PFDI_ONL_STATUS		U(4)
#define PFDI_SMT_STRIDE		U(40)
#define PFDI_PBX_BASE		UL(0x40110000)

static scmi_channel_plat_info_t info[PLATFORM_CORE_COUNT];
static scmi_channel_t channels[PLATFORM_CORE_COUNT];
static scmi_lock_t locks[PLATFORM_CORE_COUNT];

static int check_version(scmi_channel_t *ch)
{
	uint32_t version;
	int ret = scmi_proto_version(ch, PFDI_PROTOCOL_ID, &version);

	if (ret != SCMI_E_SUCCESS ||
	    !is_scmi_version_compatible(MAKE_SCMI_VERSION(2, 0), version)) {
		return -1;
	}
	return 0;
}

static void report_test(pfdi_status_t status, uint64_t start, uint64_t end,
			uint64_t mode, uint64_t *ft_id)
{
	scmi_channel_t *ch = &channels[plat_my_core_pos()];
	mailbox_mem_t *mbx = (mailbox_mem_t *)ch->info->scmi_mbx_mem;
	unsigned int id = mode == PFDI_OOR_MODE ? PFDI_OOR_STATUS : PFDI_ONL_STATUS;
	int32_t response;

	scmi_get_channel(ch);
	mbx->msg_header = SCMI_MSG_CREATE(PFDI_PROTOCOL_ID, id, 0);
	mbx->len = 2 * sizeof(uint32_t);
	mbx->flags = SCMI_FLAG_RESP_POLL;
	SCMI_PAYLOAD_ARG1(mbx->payload, status);
	scmi_send_sync_command(ch);
	SCMI_PAYLOAD_RET_VAL1(mbx->payload, response);
	scmi_put_channel(ch);
	if (response != SCMI_E_SUCCESS) {
		ERROR("PFDI Monitor rejected CPU %u status (%d)\n", plat_my_core_pos(), response);
		panic();
	}
}

void rdaspen_scmi_pfdi_setup(void)
{
	static const struct plat_pfdi_func_desc desc = { .post_run = report_test };

	NOTICE("Initializing SCMI PFDI Monitor driver\n");
	for (unsigned int i = 0; i < PLATFORM_CORE_COUNT; i++) {
		info[i].scmi_mbx_mem = CSS_SCMI_PAYLOAD_BASE + CSS_SCMI_PAYLOAD_SIZE_MAX +
				       i * PFDI_SMT_STRIDE;
		info[i].db_reg_addr = PFDI_PBX_BASE + MHU_V3_SENDER_REG_SET(i);
		info[i].db_preserve_mask = ~1U;
		info[i].db_modify_mask = 1U;
		info[i].ring_doorbell = mhu_ring_doorbell;
		channels[i].info = &info[i];
		channels[i].lock = &locks[i];
		if (scmi_init(&channels[i], check_version) == NULL) {
			ERROR("PFDI Monitor initialization failed on channel %u\n", i);
			panic();
		}
	}
	pfdi_register_plat_func_desc(&desc);
}
