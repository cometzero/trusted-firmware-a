/*
 * Copyright (c) 2026, Arm Limited. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */
#include <stdint.h>

#include <qcbor/qcbor_encode.h>

#include <common/debug.h>
#include <dice_protection_environment.h>
#include <drivers/measured_boot/rse/dice_prot_env.h>

static uint8_t cert_chain_buf[DICE_CERT_CHAIN_SIZE];
static size_t cert_chain_actual_size;

/*
 *    BccHandover = {
 *      1 : bstr .size 32,   ; CDI_Attest [Empty]
 *      2 : bstr .size 32,   ; CDI_Seal [Empty]
 *      3 : Bcc,             ; Certificate chain
 *    }
 */
static QCBORError create_bcc_handover_blob(uint8_t *handover_blob_buf,
					   size_t handover_blob_buf_size,
					   size_t *handover_blob_actual_size,
					   uint8_t *certificate_chain_buf,
					   size_t certificate_chain_size)
{
	QCBORError qcbor_err;
	QCBOREncodeContext encode_ctx;
	UsefulBuf encode_buf = { handover_blob_buf, handover_blob_buf_size };
	/*
	 * We do not have a use for the CDIs in Linux, so zero them out to
	 * increase security whilst keeping the BCC blob format.
	 */
	uint8_t empty_cdi_array[DICE_CDI_SIZE] = { 0 };
	UsefulBufC empty_cdi = { empty_cdi_array, DICE_CDI_SIZE };
	UsefulBufC encoded_buf;

	QCBOREncode_Init(&encode_ctx, encode_buf);

	QCBOREncode_OpenMap(&encode_ctx);
	QCBOREncode_AddBytesToMapN(&encode_ctx, DPE_LABEL_CDI_ATTEST,
				   empty_cdi);
	QCBOREncode_AddBytesToMapN(&encode_ctx, DPE_LABEL_CDI_SEAL, empty_cdi);
	QCBOREncode_AddEncodedToMapN(&encode_ctx, DPE_LABEL_CERT_CHAIN,
				     (UsefulBufC){ certificate_chain_buf,
						   certificate_chain_size });
	QCBOREncode_CloseMap(&encode_ctx);

	qcbor_err = QCBOREncode_Finish(&encode_ctx, &encoded_buf);

	if (qcbor_err == QCBOR_SUCCESS)
		*handover_blob_actual_size = encoded_buf.len;
	else
		*handover_blob_actual_size = 0;

	return qcbor_err;
}

int bcc_get_handover_blob(int ctx_handle,
			  uint8_t *handover_blob_buf,
			  size_t handover_blob_buf_size,
			  size_t *handover_blob_actual_size)
{
	int ret;
	QCBORError qcbor_err;
	int new_context_handle;

	ret = dpe_get_certificate_chain(ctx_handle, false, false,
					cert_chain_buf, DICE_CERT_CHAIN_SIZE,
					&cert_chain_actual_size,
					&new_context_handle);
	if (ret) {
		ERROR("Failed to get the Certificate Chain from DPE!\n");
		return ret;
	}

	qcbor_err = create_bcc_handover_blob(handover_blob_buf,
					     handover_blob_buf_size,
					     handover_blob_actual_size,
					     cert_chain_buf,
					     cert_chain_actual_size);
	if (qcbor_err != QCBOR_SUCCESS) {
		ERROR("Failed to create a BCC blob from the Certificate Chain!\n");
		return qcbor_err;
	}

	return 0;
}
