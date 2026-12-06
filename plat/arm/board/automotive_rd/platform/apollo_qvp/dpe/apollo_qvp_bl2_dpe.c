/*
 * Copyright (c) 2026, Arm Limited. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */
#include <stdint.h>
#include <string.h>

#include <drivers/arm/css/sds.h>
#include <drivers/delay_timer.h>
#include <drivers/generic_delay_timer.h>
#include <drivers/measured_boot/metadata.h>
#include <drivers/measured_boot/rse/dice_prot_env.h>
#include <plat/arm/common/plat_arm.h>
#include <plat/common/platform.h>
#include <platform_def.h>
#include <tools_share/tbbr_oid.h>
#include <tools_share/zero_oid.h>
#include <dice_protection_environment.h>

#include "apollo_qvp_dpe.h"
#include <apollo_qvp_rse_comms.h>

struct dpe_metadata apollo_qvp_dpe_metadata[] = {
	{
		.id = FW_CONFIG_ID,
		.cert_id = DPE_AP_FW_CERT_ID,
		.signer_id_size = SIGNER_ID_MIN_SIZE,
		.sw_type = MBOOT_FW_CONFIG_STRING,
		.allow_new_context_to_derive = true,
		.retain_parent_context = false,
		.create_certificate = false,
		.target_locality = LOCALITY_CURRENT,
		.pk_oid = ZERO_OID
	},
	{
		.id = HW_CONFIG_ID,
		.cert_id = DPE_AP_FW_CERT_ID,
		.signer_id_size = SIGNER_ID_MIN_SIZE,
		.sw_type = MBOOT_HW_CONFIG_STRING,
		.allow_new_context_to_derive = true,
		.retain_parent_context = false,
		.create_certificate = false,
		.target_locality = LOCALITY_CURRENT,
		.pk_oid = HW_CONFIG_KEY_OID
	},
	{
		.id = BL31_IMAGE_ID,
		.cert_id = DPE_AP_FW_CERT_ID,
		.signer_id_size = SIGNER_ID_MIN_SIZE,
		.sw_type = MBOOT_BL31_IMAGE_STRING,
		.allow_new_context_to_derive = true,
		.retain_parent_context = false,
		.create_certificate = false,
		.target_locality = LOCALITY_CURRENT,
		.pk_oid = BL31_IMAGE_KEY_OID
	},
	{
		.id = BL32_IMAGE_ID,
		.cert_id =  DPE_AP_FW_CERT_ID,
		.signer_id_size = SIGNER_ID_MIN_SIZE,
		.sw_type = MBOOT_BL32_IMAGE_STRING,
		.allow_new_context_to_derive = true,
		.retain_parent_context = false,
		.create_certificate = false,
		.target_locality = LOCALITY_CURRENT,
		.pk_oid = BL32_IMAGE_KEY_OID
	},
	{
		.id = BL33_IMAGE_ID,
		.cert_id =  DPE_AP_FW_CERT_ID,
		.signer_id_size = SIGNER_ID_MIN_SIZE,
		.sw_type = MBOOT_BL33_IMAGE_STRING,
		.allow_new_context_to_derive = true, /* Allow so we can get the certificate chain */
		.retain_parent_context = false,
		.create_certificate = true,
		/*
		 * We don't need to change target locality as there will not be any DPE operations
		 * or derivations coming from another locality, this is the end of the DICE chain.
		 */
		.target_locality = LOCALITY_CURRENT,
		.pk_oid = BL33_IMAGE_KEY_OID
	},
	{
		.id = DPE_INVALID_ID
	},
};

static uint8_t bcc_handover_buf[APOLLO_QVP_BCC_HANDOVER_SIZE];

static bool skip_attest;

void plat_dpe_share_context_handle(int *ctx_handle, int *parent_ctx_handle)
{
	/*
	 * We use the default context in Aspen, so do not need to store or
	 * keep track of any context handles.
	 */
}

/*
 * Check the SCP SDS region to see if there has just been a warm reboot, if so
 * there is no need to do any attestation, and as retrieving the certificate
 * chain closes the context, attempting to call DPE functions will cause errors.
 */
static void set_attest_skippable(void)
{
	int ret;
	uint32_t reset_syndrome = 0;

	skip_attest = false;

	ret = sds_init(SDS_SCP_AP_REGION_ID);
	if (ret != SDS_OK) {
		WARN("SDS init failed (%d), continuing attestation\n", ret);
		return;
	}

	ret = sds_struct_read(SDS_SCP_AP_REGION_ID,
			      SDS_RESET_SYNDROME_STRUCT_ID,
			      SDS_RESET_SYNDROME_OFFSET,
			      &reset_syndrome,
			      SDS_RESET_SYNDROME_SIZE,
			      SDS_ACCESS_MODE_NON_CACHED);
	if (ret != SDS_OK) {
		WARN("SDS reset syndrome read failed (%d), continuing attestation\n", ret);
		return;
	}

	INFO("SDS reset syndrome = 0x%x\n", reset_syndrome);

	if ((reset_syndrome & SDS_RESET_SYNDROME_SYS_RESET_REQ_BIT) != 0U) {
		INFO("Warm reset syndrome detected, attestation will be skipped\n");
		skip_attest = true;
	}

}

bool is_attest_skippable(void)
{
	return skip_attest;
}

void plat_dpe_get_context_handle(int *ctx_handle)
{
	/* We use the default context in Aspen, so just return the default context handle */
	*ctx_handle = DEFAULT_HANDLE;
}

void bl2_plat_mboot_init(void)
{
	/* Initialize the communication channel between AP and RSE */
	int err = plat_rse_comms_init();

	set_attest_skippable();

	if (err) {
		ERROR("We failed open a communication channel between AP and RSE!");
		plat_panic_handler();
	}

	dpe_init(apollo_qvp_dpe_metadata);
}

void bl2_plat_mboot_finish(void)
{
	if (is_attest_skippable()) {
		INFO("Attestation skipped due to warm reboot, previous evidence will be reused\n");
		return;
	}

	size_t bcc_blob_actual_size;
	uintptr_t handover_base = APOLLO_QVP_BCC_HANDOVER_BASE;
	int err;

	err = bcc_get_handover_blob(DEFAULT_HANDLE,
				    bcc_handover_buf,
				    APOLLO_QVP_BCC_HANDOVER_SIZE,
				    &bcc_blob_actual_size);

	/* Zero out the reserved memory so nothing is present if there is an error */
	memset((void *)handover_base, 0, APOLLO_QVP_BCC_HANDOVER_SIZE);

	if (err) {
		ERROR("BCC creation failed - no attestation evidence will be passed to Linux!\n");
	} else {
		VERBOSE("Certificate Chain retrieved and BCC blob created - it is %lu bytes\n",
			bcc_blob_actual_size);
		if (bcc_blob_actual_size > APOLLO_QVP_BCC_HANDOVER_SIZE) {
			ERROR("BCC blob size %lu bytes exceeds reserved memory size %lu bytes!\n",
			      bcc_blob_actual_size, APOLLO_QVP_BCC_HANDOVER_SIZE);
		} else {
			/* Only write the BCC to reserved memory if there have been no errors */
			memcpy((void *)handover_base, bcc_handover_buf,
				bcc_blob_actual_size);
			VERBOSE("BCC blob written to memory address 0x%lx for retrieval in Linux\n",
				handover_base);
		}
	}

	flush_dcache_range(handover_base, APOLLO_QVP_BCC_HANDOVER_SIZE);
}
