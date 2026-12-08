/*
 * SPDX-FileCopyrightText: Copyright (C) 2025 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * HAL layer for RSU miscellaneous operations
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <errno.h>

#include "socfpga_flash.h"
#include "socfpga_mbox_client.h"
#include "socfpga_cache.h"
#include "hal/RSU_plat_misc.h"
#include "hal/RSU_plat_mailbox.h"
#include <utils/RSU_logging.h>
#include "RSU_OSAL_types.h"

#define FIELD_EXTRACT(reg, start, end) \
    ((reg >> start) & ((1U << (end - start + 1U)) - 1U))

#define RSU_VERSION_DCMF_IDX(val)    FIELD_EXTRACT(val, 28, 31)
#define RSU_MAX_RETRY_LIMIT (3UL)
#define DCMF_SIZE               0x080000
#define DCMF0_VERSION_OFFSET    0x000420
#define DCMF1_VERSION_OFFSET    0x080420
#define DCMF2_VERSION_OFFSET    0x100420
#define DCMF3_VERSION_OFFSET    0x180420
#define DCIO_MAX_RETRY_OFFSET   0x20018C

char buf_a[DCMF_SIZE] = {0};
char buf_b[DCMF_SIZE] = {0};

extern sdm_client_handle_t rsu_client;
extern flash_handle_t rsu_rtos_qspi_handle;
extern osal_semaphore_t rsu_sem;

extern RSU_OSAL_INT plat_mbox_get_rsu_status(struct mbox_status_info *data);

static RSU_OSAL_INT rsu_get_dcmf_status(struct rsu_dcmf_status *data)
{
    struct mbox_status_info status_info;
    uint32_t crt_dcmf, idx;
    int ret;
    if (data == NULL)
    {
        return -EINVAL;
    }
    /*Use the mailbox driver to get the status info*/
    if (rsu_client == NULL)
    {
        RSU_LOG_ERR("Failure in opening RSU client handle\r\n");
        return -1;
    }
    cache_force_invalidate(&status_info, sizeof(status_info));
    ret = plat_mbox_get_rsu_status(&status_info);
    if (ret != 0)
    {
        RSU_LOG_ERR("Failed to get the mailbox status");
        return ret;
    }
    cache_force_invalidate(&status_info, sizeof(status_info));
    crt_dcmf =  RSU_VERSION_DCMF_IDX((uint32_t)status_info.version);

    if (rsu_rtos_qspi_handle == NULL)
    {
        RSU_LOG_ERR("Failed to open the flash");
        return -EFAULT;
    }
    ret = flash_read_sync(rsu_rtos_qspi_handle, crt_dcmf * DCMF_SIZE,
            (uint8_t *)buf_a, DCMF_SIZE);
    if (ret != 0)
    {
        RSU_LOG_ERR("Failed to get DCMF status from flash");
        return -EFAULT;
    }

    for (idx = 0; idx < 4; idx++)
    {
        data->dcmf[idx] = 0;
        if (idx == crt_dcmf)
        {
            continue;
        }
        ret = flash_read_sync(rsu_rtos_qspi_handle, idx * DCMF_SIZE,
                (uint8_t *)buf_b, DCMF_SIZE);
        if (ret != 0)
        {
            RSU_LOG_ERR("Failed to get DCMF status from flash");
            return -EFAULT;
        }
        for (int i = 0; i < DCMF_SIZE; i++)
        {
            if (buf_a[i] != buf_b[i])
            {
                data->dcmf[idx] = 1;
                break;
            }
        }
    }
    return 0;
}

static RSU_OSAL_INT rsu_get_dcmf_version(struct rsu_dcmf_version *version)
{
    int status;
    if (version == NULL)
    {
        return -EINVAL;
    }

    if (rsu_rtos_qspi_handle == NULL)
    {
        RSU_LOG_ERR("Failed to open the flash handle");
        return -EFAULT;
    }
    uint32_t value = 0;

    status = flash_read_sync(rsu_rtos_qspi_handle, DCMF0_VERSION_OFFSET,
            (uint8_t *)&value, 4);
    if (status != 0)
    {
        RSU_LOG_ERR("Failed to read dcmf0 from flash");
        return status;
    }
    version->dcmf[0] = (RSU_OSAL_U32)value;

    status = flash_read_sync(rsu_rtos_qspi_handle, DCMF1_VERSION_OFFSET,
            (uint8_t *)&value, 4);
    if (status != 0)
    {
        RSU_LOG_ERR("Failed to read dcmf1 from flash");
        return status;
    }
    version->dcmf[1] = (RSU_OSAL_U32)value;


    status = flash_read_sync(rsu_rtos_qspi_handle, DCMF2_VERSION_OFFSET,
            (uint8_t *)&value, 4);
    if (status != 0)
    {
        RSU_LOG_ERR("Failed to read dcmf2 from flash");
        return status;
    }
    version->dcmf[2] = (RSU_OSAL_U32)value;


    status = flash_read_sync(rsu_rtos_qspi_handle, DCMF3_VERSION_OFFSET,
            (uint8_t *)&value, 4);
    if (status != 0)
    {
        RSU_LOG_ERR("Failed to read dcmf3 from flash");
        return status;
    }
    version->dcmf[3] = (RSU_OSAL_U32)value;
    return 0;
}

static RSU_OSAL_INT rsu_get_max_retry_count(RSU_OSAL_U8 *rsu_max_retry)
{
    if (rsu_max_retry == NULL)
    {
        return -EINVAL;
    }

    int status;
    uint8_t max_retry_count;

    if (rsu_rtos_qspi_handle == NULL)
    {
        RSU_LOG_ERR("Failed to open the flash handle");
        return -EFAULT;
    }
    status = flash_read_sync(rsu_rtos_qspi_handle,DCIO_MAX_RETRY_OFFSET,
            &max_retry_count, 1);
    if (status != 0)
    {
        RSU_LOG_ERR("Failed to read from the flash");
        return -EFAULT;
    }

    *rsu_max_retry = max_retry_count;

    return 0;
}

static RSU_OSAL_INT terminate(RSU_OSAL_VOID)
{
    return 0;
}

RSU_OSAL_INT plat_rsu_misc_init(struct rsu_ll_misc *misc_intf,
        RSU_OSAL_CHAR *config_file)
{
    (void)config_file;

    if (!misc_intf)
    {
        return -EINVAL;
    }

    misc_intf->rsu_get_dcmf_status = rsu_get_dcmf_status;
    misc_intf->rsu_get_dcmf_version = rsu_get_dcmf_version;
    misc_intf->rsu_get_max_retry_count = rsu_get_max_retry_count;
    misc_intf->terminate = terminate;

    return 0;
}
