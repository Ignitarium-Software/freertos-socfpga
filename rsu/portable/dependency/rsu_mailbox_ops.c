/*
 * SPDX-FileCopyrightText: Copyright (C) 2025 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * HAL layer for RSU mail box operations
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <errno.h>
#include <unistd.h>
#include "socfpga_cache.h"

#include "RSU_OSAL_types.h"
#include "hal/RSU_plat_mailbox.h"
#include <utils/RSU_logging.h>
#include "socfpga_sip_handler.h"
#include "socfpga_mbox_client.h"

#define RESP_STATUS              0U
#define RSU_GET_SPT      0x420000EAU
#define RSU_GET_STATUS   0x420000EBU
#define RSU_NOTIFY       0x420000ECU
#define RSU_UPDATE       0xC200000CUL
#define RSU_GET_SPT_ADDR_RESP    3U
#define RSU_GET_STATUS_RESP      9U
#define RSU_NOTIFY_RESP          1U
#define SMC_REG_COUNT            12U
sdm_client_handle_t rsu_client = NULL;
osal_semaphore_t rsu_sem;

void rsu_callback(uint64_t *resp_data)
{
    (void)resp_data;
    osal_semaphore_post(rsu_sem);
}

RSU_OSAL_INT plat_mbox_get_rsu_status(struct mbox_status_info *data)
{
    uint64_t rsu_status_resp[RSU_GET_STATUS_RESP] = {0};
    int ret = 0;
    if (rsu_client == NULL)
    {
        RSU_LOG_ERR("Mailbox is not initialized!!");
        return -1;
    }
    if (data == NULL)
    {
        return -EINVAL;
    }
    cache_force_invalidate(rsu_status_resp, sizeof(rsu_status_resp));
    ret = sip_svc_send(rsu_client, RSU_GET_STATUS, NULL, 0,
            rsu_status_resp, sizeof(rsu_status_resp));
    if (ret)
    {
        RSU_LOG_ERR("Failed to get the mailbox status");
        return ret;
    }
    ret = osal_semaphore_wait(rsu_sem, OSAL_TIMEOUT_WAIT_FOREVER);
    if ((ret == pdTRUE) && (rsu_status_resp[RESP_STATUS] == 0))
    {
        cache_force_invalidate(rsu_status_resp, sizeof(rsu_status_resp));
        data->current_image   =  rsu_status_resp[1];
        data->fail_image      =  rsu_status_resp[2];
        data->state           =  rsu_status_resp[3];
        data->version         =  rsu_status_resp[4];
        data->error_location  =  rsu_status_resp[6];
        data->error_details   =  rsu_status_resp[7];
        data->retry_counter   =  rsu_status_resp[8];
        return 0;
    }
    return -1;
}

static RSU_OSAL_INT plat_mbox_send_rsu_update(RSU_OSAL_U64 addr)
{
    int ret;
    uint64_t smc_regs[SMC_REG_COUNT] = {0};

    smc_regs[0] = addr;
    cache_force_write_back(smc_regs, sizeof(smc_regs));
    ret = smc_call(RSU_UPDATE, smc_regs);
    if (ret)
    {
        RSU_LOG_ERR("Failed to send mailbox command");
        return ret;
    }
    return 0;
}

static RSU_OSAL_INT plat_mbox_get_spt_addresses(
        struct mbox_data_rsu_spt_address *data)
{
    uint64_t spt_addr_resp[RSU_GET_SPT_ADDR_RESP] = {0};
    int ret = 0;
    if (rsu_client == NULL)
    {
        RSU_LOG_ERR("Mailbox is not initialized!!");
        return -1;
    }
    if (data == NULL)
    {
        return -EINVAL;
    }
    cache_force_write_back(spt_addr_resp, sizeof(spt_addr_resp));
    ret = sip_svc_send(rsu_client, RSU_GET_SPT, NULL, 0,
            spt_addr_resp, sizeof(spt_addr_resp));
    if (ret)
    {
        RSU_LOG_ERR("Failed to get the mailbox status");
        return ret;
    }
    ret = osal_semaphore_wait(rsu_sem, OSAL_TIMEOUT_WAIT_FOREVER);
    if ((ret == pdTRUE) && (spt_addr_resp[RESP_STATUS] == 0))
    {
        cache_force_invalidate(spt_addr_resp, sizeof(spt_addr_resp));
        data->spt0_address =  spt_addr_resp[1];
        data->spt1_address =  spt_addr_resp[2];
        return 0;
    }
    return -1;
}

static RSU_OSAL_INT plat_mbox_rsu_notify(RSU_OSAL_U32 notify)
{
    int32_t ret;
    uint64_t rsu_notify_arg[1] = {0};
    uint64_t rsu_notify_resp[RSU_NOTIFY_RESP] = {0};
    if (rsu_client == NULL)
    {
        RSU_LOG_ERR("Mailbox is not initialized!!");
        return -1;
    }
    rsu_notify_arg[0] = notify;
    cache_force_invalidate(rsu_notify_arg, sizeof(rsu_notify_arg));
    ret = sip_svc_send(rsu_client, RSU_NOTIFY, rsu_notify_arg,
            sizeof(rsu_notify_arg), rsu_notify_resp,
            sizeof(rsu_notify_resp));
    if (ret)
    {
        RSU_LOG_ERR("Failed to get the mailbox status");
        return ret;
    }
    ret = osal_semaphore_wait(rsu_sem, OSAL_TIMEOUT_WAIT_FOREVER);
    if ((ret == pdTRUE) && (rsu_notify_resp[RESP_STATUS] == 0))
    {
        return 0;
    }
    return -1;
}

static RSU_OSAL_INT plat_mbox_terminate(RSU_OSAL_VOID)
{
    int32_t ret;

    ret = mbox_close_client(rsu_client);
    if (ret)
    {
        RSU_LOG_ERR("Failed to close mailbox");
        return -1;
    }
    mbox_deinit();
    return 0;
}

RSU_OSAL_INT plat_mbox_init(struct mbox_ll_intf *mbox,
        RSU_OSAL_CHAR *config_file)
{
    (void)config_file;

    mbox_init();

    rsu_client = mbox_open_client();
    if (rsu_client == NULL)
    {
        RSU_LOG_ERR("Failure in opening mailbox client handle");
        return -EFAULT;
    }

    if (mbox_set_callback(rsu_client, rsu_callback ) != 0)
    {
        RSU_LOG_ERR("Failed to set mailbox callback");
        return -EFAULT;
    }
    rsu_sem = osal_semaphore_create(NULL);
    mbox->get_rsu_status = plat_mbox_get_rsu_status;
    mbox->send_rsu_update = plat_mbox_send_rsu_update;
    mbox->get_spt_addresses = plat_mbox_get_spt_addresses;
    mbox->rsu_notify = plat_mbox_rsu_notify;
    mbox->terminate = plat_mbox_terminate;

    return 0;
}
