/*
 * Copyright (c) 2025-2026, Arm Limited. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#if CSS_SYSTEM_GRACEFUL_RESET
#include <string.h>
#include <drivers/arm/css/sds.h>
#include <drivers/auth/crypto_mod.h>
#include <lib/psa/measured_boot.h>
#include <psa/crypto_types.h>
#include <psa/crypto_values.h>
#endif

#include <drivers/measured_boot/metadata.h>
#include <drivers/measured_boot/rse/rse_measured_boot.h>
#include <plat/arm/common/plat_arm.h>
#include <tools_share/tbbr_oid.h>
#include <tools_share/zero_oid.h>

#include "rdaspen_rse_comms.h"

/*
 * Platform specific table with image IDs and metadata. Intentionally not a
 * const struct, some members might set by bootloaders during trusted boot.
 */
struct rse_mboot_metadata rdaspen_rse_mboot_metadata[] = {
	{
		.id = FW_CONFIG_ID,
		.slot = U(8),
		.signer_id_size = SIGNER_ID_MIN_SIZE,
		.sw_type = MBOOT_FW_CONFIG_STRING,
		.lock_measurement = true,
		.pk_oid = ZERO_OID
	},
	{
		.id = HW_CONFIG_ID,
		.slot = U(9),
		.signer_id_size = SIGNER_ID_MIN_SIZE,
		.sw_type = MBOOT_HW_CONFIG_STRING,
		.lock_measurement = true,
		.pk_oid = HW_CONFIG_KEY_OID
	},
	{
		.id = BL31_IMAGE_ID,
		.slot = U(10),
		.signer_id_size = SIGNER_ID_MIN_SIZE,
		.sw_type = MBOOT_BL31_IMAGE_STRING,
		.lock_measurement = true,
		.pk_oid = BL31_IMAGE_KEY_OID
	},
	{
		.id = BL32_IMAGE_ID,
		.slot = U(11),
		.signer_id_size = SIGNER_ID_MIN_SIZE,
		.sw_type = MBOOT_BL32_IMAGE_STRING,
		.lock_measurement = true,
		.pk_oid = BL32_IMAGE_KEY_OID
	},
	{
		.id = BL33_IMAGE_ID,
		.slot = U(12),
		.signer_id_size = SIGNER_ID_MIN_SIZE,
		.sw_type = MBOOT_BL33_IMAGE_STRING,
		.lock_measurement = true,
		.pk_oid = BL33_IMAGE_KEY_OID
	},
	{
		.id = RSE_MBOOT_INVALID_ID
	}
};

#if CSS_SYSTEM_GRACEFUL_RESET
/* The native Aspen RSE uses SHA-256 for its zero-initialized extension bank. */
#define RDASPEN_RSE_DIGEST_SIZE		32U

static bool ap_warm_reset;
static sds_region_desc_t scp_ap_sds[] = {
	{ .base = PLAT_ARM_SDS_MEM_BASE },
};

sds_region_desc_t *plat_sds_get_regions(unsigned int *count)
{
	*count = ARRAY_SIZE(scp_ap_sds);
	return scp_ap_sds;
}

static bool rdaspen_ap_warm_reset(void)
{
	uint32_t syndrome = 0U;

	if ((sds_init(0U) != SDS_OK) ||
	    (sds_struct_read(0U, SDS_RESET_SYNDROME_STRUCT_ID,
			     SDS_RESET_SYNDROME_OFFSET, &syndrome, sizeof(syndrome),
			     SDS_ACCESS_MODE_NON_CACHED) != SDS_OK)) {
		WARN("SDS reset syndrome unavailable; recording cold measurements\n");
		return false;
	}

	INFO("SDS reset syndrome = 0x%x\n", syndrome);
	return (syndrome & SDS_RESET_SYNDROME_SYS_RESET_REQ_BIT) != 0U;
}

static int verify_retained_measurement(unsigned int id, const image_info_t *image)
{
	const struct rse_mboot_metadata *m = rdaspen_rse_mboot_metadata;
	uint8_t signer[SIGNER_ID_MAX_SIZE], version[VERSION_MAX_SIZE];
	uint8_t type[SW_TYPE_MAX_SIZE];
	uint8_t retained[MEASUREMENT_VALUE_MAX_SIZE], expected[CRYPTO_MD_MAX_SIZE];
	uint8_t extend[RDASPEN_RSE_DIGEST_SIZE + CRYPTO_MD_MAX_SIZE] = { 0 };
	size_t signer_len, version_len, type_len, retained_len;
	uint32_t algo;
	bool locked;
	int rc;

	while ((m->id != RSE_MBOOT_INVALID_ID) && (m->id != id)) {
		m++;
	}
	if (m->id == RSE_MBOOT_INVALID_ID) {
		return 0;
	}

	rc = rse_measured_boot_read_measurement(m->slot, signer, sizeof(signer), &signer_len,
			version, sizeof(version), &version_len, &algo,
			type, sizeof(type), &type_len,
			retained, sizeof(retained), &retained_len, &locked);
	if (rc != PSA_SUCCESS) {
		return rc;
	}

	/* The first extend locks each dedicated AP slot: H(zero digest || H(image)). */
	CASSERT(MBOOT_DIGEST_SIZE == RDASPEN_RSE_DIGEST_SIZE, aspen_image_hash_must_be_sha256);
	if (!locked || (algo != PSA_ALG_SHA_256) ||
	    (retained_len != RDASPEN_RSE_DIGEST_SIZE) ||
	    (signer_len != m->signer_id_size) || (memcmp(signer, m->signer_id, signer_len) != 0) ||
	    (version_len != m->version_size) || (memcmp(version, m->version, version_len) != 0) ||
	    (type_len + 1U != m->sw_type_size) || (memcmp(type, m->sw_type, type_len) != 0)) {
		return PSA_ERROR_BAD_STATE;
	}
	rc = crypto_mod_calc_hash(CRYPTO_MD_SHA256, (void *)image->image_base,
				  image->image_size, extend + RDASPEN_RSE_DIGEST_SIZE);
	if (rc != 0) {
		return rc;
	}
	rc = crypto_mod_calc_hash(CRYPTO_MD_SHA256, extend, 2U * RDASPEN_RSE_DIGEST_SIZE, expected);
	if (rc != 0) {
		return rc;
	}
	return (memcmp(expected, retained, retained_len) == 0) ? 0 : PSA_ERROR_BAD_STATE;
}

#endif

void bl2_plat_mboot_init(void)
{
	/* Initialize the communication channel between AP and RSE */
	(void)plat_rse_comms_init();

#if CSS_SYSTEM_GRACEFUL_RESET
	ap_warm_reset = rdaspen_ap_warm_reset();
#endif
	rse_measured_boot_init(rdaspen_rse_mboot_metadata);
}

void bl2_plat_mboot_finish(void)
{
	/* Nothing to do. */
}

int plat_mboot_measure_image(unsigned int image_id, image_info_t *image_data)
{
	int err;

#if CSS_SYSTEM_GRACEFUL_RESET
	if (ap_warm_reset) {
		err = verify_retained_measurement(image_id, image_data);
		if (err != 0) {
			ERROR("Retained measurement mismatch for image %u (%d)\n", image_id, err);
		}
		return err;
	}

#endif

	/* Calculate image hash and record data in RSE */
	err = rse_mboot_measure_and_record(rdaspen_rse_mboot_metadata,
					   image_data->image_base,
					   image_data->image_size,
					   image_id);
	if (err != 0) {
		ERROR("Measure and record failed for image id %u, err (%i)\n",
		      image_id, err);
	}

	return err;
}

int plat_mboot_measure_key(const void *pk_oid, const void *pk_ptr,
			   size_t pk_len)
{
	return rse_mboot_set_signer_id(rdaspen_rse_mboot_metadata, pk_oid, pk_ptr,
				       pk_len);
}
