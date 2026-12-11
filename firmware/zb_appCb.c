/********************************************************************************************************
 * @file    zb_appCb.c
 *
 * @brief   This is the source file for zb_appCb
 *
 * @author  Zigbee Group
 * @date    2021
 *
 * @par     Copyright (c) 2021, Telink Semiconductor (Shanghai) Co., Ltd. ("TELINK")
 *			All rights reserved.
 *
 *          Licensed under the Apache License, Version 2.0 (the "License");
 *          you may not use this file except in compliance with the License.
 *          You may obtain a copy of the License at
 *
 *              http://www.apache.org/licenses/LICENSE-2.0
 *
 *          Unless required by applicable law or agreed to in writing, software
 *          distributed under the License is distributed on an "AS IS" BASIS,
 *          WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *          See the License for the specific language governing permissions and
 *          limitations under the License.
 *
 *******************************************************************************************************/
/* Modified for the B91 EZSP USB coordinator. */

#if (__PROJECT_TL_GW__)

/**********************************************************************
 * INCLUDES
 */
#include "tl_common.h"
#include "zb_api.h"
#include "zcl_include.h"
#include "bdb.h"
#include "sampleGateway.h"
#include "radio.h"
#if ZBHCI_EN
#include "zbhci.h"
#endif

/**********************************************************************
 * LOCAL CONSTANTS
 */
#define DEBUG_HEART     0

/**********************************************************************
 * TYPEDEFS
 */


/**********************************************************************
 * LOCAL FUNCTIONS
 */
void zbdemo_bdbInitCb(u8 status, u8 joinedNetwork);
void zbdemo_bdbCommissioningCb(u8 status, void *arg);
void zbdemo_bdbIdentifyCb(u8 endpoint, u16 srcAddr, u16 identifyTime);

/**********************************************************************
 * GLOBAL VARIABLES
 */
bdb_appCb_t g_zbDemoBdbCb = {
    zbdemo_bdbInitCb,
    zbdemo_bdbCommissioningCb,
    zbdemo_bdbIdentifyCb,
    NULL
};

#if ZBHCI_EN
bool sampleGw_macAssocReqIndHandler(void *arg);
mac_appIndCb_t macAppIndCbList = {
    NULL,
    NULL,
    sampleGw_macAssocReqIndHandler
};
#endif


/**********************************************************************
 * LOCAL VARIABLES
 */
static u32 heartInterval = 0;

#if DEBUG_HEART
static ev_timer_event_t *heartTimerEvt = NULL;
#endif

/**********************************************************************
 * FUNCTIONS
 */
#if DEBUG_HEART
static s32 heartTimerCb(void *arg)
{
    if (heartInterval == 0) {
        heartTimerEvt = NULL;
        return -1;
    }

    gpio_toggle(LED_POWER);

    return heartInterval;
}
#endif

/*********************************************************************
 * @fn      zbdemo_bdbInitCb
 *
 * @brief   application callback for bdb initiation
 *
 * @param   status - the status of bdb init BDB_INIT_STATUS_SUCCESS or BDB_INIT_STATUS_FAILURE
 *
 * @param   joinedNetwork  - 1: node is on a network, 0: node isn't on a network
 *
 * @return  None
 */
void zbdemo_bdbInitCb(u8 status, u8 joinedNetwork)
{
    radio_ready(status == BDB_INIT_STATUS_SUCCESS);
    printf("[BDB] bdbInitCb: status=0x%x, joinedNetwork=%d\r\n", status, joinedNetwork);

    if (status == BDB_INIT_STATUS_SUCCESS) {
        printf("[BDB] BDB init SUCCESS\r\n");
        /*
         * for a non-factory-new device:
         * steer a network
         *
         * for a factory-new device:
         * do nothing until receiving the command from host if HCI is enabled,
         * forms a central network if HCI is disabled.
         *
         */
        if (joinedNetwork) {
            printf("[BDB] device already joined network -> heartInterval=1000ms\r\n");
            heartInterval = 1000;

            /* Print current network info */
            printf("[NET] ===== Network Restored =====\r\n");
            printf("[NET] Channel: %d\r\n", DEFAULT_CHANNEL);
            printf("[NET] PAN ID: 0x%x\r\n", NIB_PAN_ID());
            printf("[NET] Short Addr: 0x%x\r\n", NIB_NETWORK_ADDRESS());
            printf("[NET] Ext PAN ID: %x %x %x %x %x %x %x %x\r\n",
                   g_zbNIB.extPANId[7], g_zbNIB.extPANId[6], g_zbNIB.extPANId[5], g_zbNIB.extPANId[4],
                   g_zbNIB.extPANId[3], g_zbNIB.extPANId[2], g_zbNIB.extPANId[1], g_zbNIB.extPANId[0]);
            printf("[NET] ===========================\r\n");
        } else {
            printf("[BDB] device NOT joined network (factory new)\r\n");
#if (!ZBHCI_EN)
            printf("[BDB] HCI disabled -> start network formation\r\n");
            bdb_networkFormationStart();
#endif
            heartInterval = 500;
        }
    } else {
        printf("[BDB] BDB init FAILURE -> heartInterval=200ms\r\n");
        heartInterval = 200;
    }

#if DEBUG_HEART
    if (heartTimerEvt) {
        TL_ZB_TIMER_CANCEL(&heartTimerEvt);
    }
    heartTimerEvt = TL_ZB_TIMER_SCHEDULE(heartTimerCb, NULL, heartInterval);
#endif
}

/*********************************************************************
 * @fn      zbdemo_bdbCommissioningCb
 *
 * @brief   application callback for bdb commissioning
 *
 * @param   status - the status of bdb commissioning
 *
 * @param   arg
 *
 * @return  None
 */
void zbdemo_bdbCommissioningCb(u8 status, void *arg)
{
    radio_formation_status(status);
    printf("[BDB] bdbCommissioningCb: status=0x%x\r\n", status);

    if (status == BDB_COMMISSION_STA_SUCCESS) {
        printf("[BDB] Commissioning SUCCESS!\r\n");
        heartInterval = 1000;
    } else if (status == BDB_COMMISSION_STA_IN_PROGRESS) {
        printf("[BDB] Commissioning IN PROGRESS...\r\n");
    } else if (status == BDB_COMMISSION_STA_NOT_AA_CAPABLE) {
        printf("[BDB] Commissioning: NOT AA CAPABLE\r\n");
    } else if (status == BDB_COMMISSION_STA_NO_NETWORK) {
        printf("[BDB] Commissioning: NO NETWORK\r\n");
    } else if (status == BDB_COMMISSION_STA_TARGET_FAILURE) {
        printf("[BDB] Commissioning: TARGET FAILURE\r\n");
    } else if (status == BDB_COMMISSION_STA_FORMATION_FAILURE) {
        printf("[BDB] Commissioning: FORMATION FAILURE\r\n");
    } else if (status == BDB_COMMISSION_STA_NO_IDENTIFY_QUERY_RESPONSE) {
        printf("[BDB] Commissioning: NO IDENTIFY QUERY RESPONSE\r\n");
    } else if (status == BDB_COMMISSION_STA_BINDING_TABLE_FULL) {
        printf("[BDB] Commissioning: BINDING TABLE FULL\r\n");
    } else if (status == BDB_COMMISSION_STA_NO_SCAN_RESPONSE) {
        printf("[BDB] Commissioning: NO SCAN RESPONSE\r\n");
    } else if (status == BDB_COMMISSION_STA_NOT_PERMITTED) {
        printf("[BDB] Commissioning: NOT PERMITTED\r\n");
    } else if (status == BDB_COMMISSION_STA_TCLK_EX_FAILURE) {
        printf("[BDB] Commissioning: TCLK EXCHANGE FAILURE\r\n");
    } else if (status == BDB_COMMISSION_STA_FORMATION_DONE) {
        printf("[BDB] Commissioning: FORMATION DONE\r\n");
#if ZBHCI_EN

#else
        /* If comment out the channel setting,
         * it will automatically select a channel,
         * which is from the result of the energy scan.
         */
        tl_zbMacChannelSet(DEFAULT_CHANNEL);  //set default channel
#endif
        heartInterval = 1000;

        /* Print network info after formation */
        printf("[NET] ===== Network Created =====\r\n");
        printf("[NET] Channel: %d\r\n", DEFAULT_CHANNEL);
        printf("[NET] PAN ID: 0x%x\r\n", NIB_PAN_ID());
        printf("[NET] Short Addr: 0x%x\r\n", NIB_NETWORK_ADDRESS());
        printf("[NET] Ext PAN ID: %x %x %x %x %x %x %x %x\r\n",
               g_zbNIB.extPANId[7], g_zbNIB.extPANId[6], g_zbNIB.extPANId[5], g_zbNIB.extPANId[4],
               g_zbNIB.extPANId[3], g_zbNIB.extPANId[2], g_zbNIB.extPANId[1], g_zbNIB.extPANId[0]);
        printf("[NET] ===========================\r\n");
    } else {
        printf("[BDB] Commissioning: unknown status=0x%x\r\n", status);
    }
}


extern void sampleGW_zclIdentifyCmdHandler(u8 endpoint, u16 srcAddr, u16 identifyTime);
void zbdemo_bdbIdentifyCb(u8 endpoint, u16 srcAddr, u16 identifyTime)
{
    printf("[BDB] bdbIdentifyCb: endpoint=%d, srcAddr=0x%x, identifyTime=%d\r\n", endpoint, srcAddr, identifyTime);
    sampleGW_zclIdentifyCmdHandler(endpoint, srcAddr, identifyTime);
}



/*********************************************************************
 * @fn      sampleGW_devAnnHandler
 *
 * @brief   Handler for ZDO Device Announce message. When this function be called means
 *          there is new node join PAN or a node rejoin the PAN.
 *
 * @param   pDevAnnceReq - parameter of device announce indication
 *
 * @return  None
 */
void sampleGW_devAnnHandler(zdo_device_annce_req_t *pDevAnnceReq)
{
    printf("[DEV_ANN] Device Announce: nwkAddr=0x%x, ieeeAddr=",
           pDevAnnceReq->nwk_addr_local);
    for (int i = 0; i < 8; i++) {
        printf("%x ", pDevAnnceReq->ieee_addr_local[7 - i]);
    }
    printf(", macCap=0x%x\r\n", pDevAnnceReq->mac_capability);
#if ZBHCI_EN
    u8 array[64];
    memset(array, 0, 64);

    u8 *pBuf = array;

    *pBuf++ = HI_UINT16(pDevAnnceReq->nwk_addr_local);
    *pBuf++ = LO_UINT16(pDevAnnceReq->nwk_addr_local);
    memcpy(pBuf, pDevAnnceReq->ieee_addr_local, 8);
    ZB_LEBESWAP(pBuf, 8);
    pBuf += 8;
    memcpy(pBuf, (u8 *)&(pDevAnnceReq->mac_capability), 1);
    pBuf++;

    zbhciTx(ZBHCI_CMD_NODES_DEV_ANNCE_IND, pBuf - array, array);
#endif
}

/*********************************************************************
 * @fn      sampleGW_leaveCnfHandler
 *
 * @brief   Handler for ZDO Leave Confirm message.
 *
 * @param   pLeaveCnf - parameter of leave confirm
 *
 * @return  None
 */
void sampleGW_leaveCnfHandler(nlme_leave_cnf_t *pLeaveCnf)
{
    printf("[LEAVE] leaveCnf: status=0x%x\r\n", pLeaveCnf->status);
}

/*********************************************************************
 * @fn      sampleGW_leaveIndHandler
 *
 * @brief   Handler for ZDO leave indication message.
 *
 * @param   pLeaveInd - parameter of leave indication
 *
 * @return  None
 */
void sampleGW_leaveIndHandler(nlme_leave_ind_t *pLeaveInd)
{
    radio_leave(pLeaveInd->deviceAddr, pLeaveInd->rejoin);
    printf("[LEAVE] leaveInd: rejoin=%d, deviceAddr=", pLeaveInd->rejoin);
    for (int i = 0; i < 8; i++) {
        printf("%x ", pLeaveInd->deviceAddr[7 - i]);
    }
    printf("\r\n");
#if ZBHCI_EN
    static u16 leaveNodeCnt = 0;
    zbhci_nodeLeaveInd_t ind;
    ind.totalCnt = leaveNodeCnt++;
    memcpy(ind.macAddr, pLeaveInd->deviceAddr, 8);
    zbhciAppNodeLeaveIndPush((void *)&ind);
#endif
}

void sampleGW_dataSendConfirm(void *arg)
{
    apsdeDataConf_t *pApsDataCnf = (apsdeDataConf_t *)arg;
    printf("[DATA] dataSendConfirm: dstAddr=0x%x, dstEp=%d, srcEp=%d, status=0x%x\r\n",
           pApsDataCnf->dstAddr.addr_short, pApsDataCnf->dstEndpoint,
           pApsDataCnf->srcEndpoint, pApsDataCnf->status);
#if ZBHCI_EN
    zbhciAppDataSendConfirmPush((void *)pApsDataCnf);
#endif
}

#if ZBHCI_EN
bool sampleGw_macAssocReqIndHandler(void *arg)
{
    zb_mlme_associate_ind_t *ind = (zb_mlme_associate_ind_t *)arg;

    printf("[MAC] assocReqInd: devAddr=");
    for (int i = 0; i < 8; i++) {
        printf("%x ", ind->devAddress[7 - i]);
    }
    printf("\r\n");
    return zbhciMacAddrGetPush(ind->devAddress);
}
#endif

/*********************************************************************
 *
 * @brief   Receive notification of PAN ID conflict.
 *
 * @param   pNwkUpdateCmd - Conflicting PAN ID information
 *
 * @return  TRUE  - Allow PAN ID conflict handling
 *          FALSE - Truncate the execution of PAN ID conflict handling
 */
bool sampleGW_nwkUpdateIndicateHandler(nwkCmd_nwkUpdate_t *pNwkUpdateCmd)
{
    return FALSE;
}

/*********************************************************************
 *
 * @brief   Notification of trust center join.
 *
 * @param   pTcJoinInd - address information
 *
 * @return  TRUE  - Allow delivery of transport key
 *          FALSE - Truncate delivery transport key
 */
bool sampleGW_tcJoinIndHandler(zdo_tc_join_ind_t *pTcJoinInd)
{
    return radio_tc_join(pTcJoinInd);
}

/*********************************************************************
 *
 * @brief   Notification of frame counter near limit.
 *          The function will be called when the truster center detects
 *          the frame counter for any device in its neighbor table is
 *          grater than 0x80000000, or its outgoing frame counter
 *          reaches 0x80000000.
 *
 * @param   None
 *
 * @return  None
 */
void sampleGW_tcFrameCntReachedHandler(void)
{
    printf("[TC] tcFrameCntReached: frame counter near limit!\r\n");
    /*
     * Disable the feature of update network key by default.
     * If you need to support this feature, define it as 1.
     */
#if 0
    ss_tcUpdateNwkKey_t updateNwkKey;

    /* Broadcast NWK key updates. */
    ZB_IEEE_ADDR_ZERO(updateNwkKey.dstAddr);
    drv_generateRandomData(updateNwkKey.key, CCM_KEY_SIZE);

    zb_tcUpdateNwkKey(&updateNwkKey);
#endif
}

/*********************************************************************
 *
 * @brief   Notification of permit join request.
 *
 * @param   pPermitJoinReq - permit join duration
 *
 * @return  None
 */
void sampleGW_permitJoinIndHandler(nlme_permitJoining_req_t *pPermitJoinReq)
{
    printf("[PERMIT] permitJoinInd: duration=%d\r\n", pPermitJoinReq->permitDuration);
    /* When received a permit join request, check the allowRemoteTcPolicyChange and
     * local status of permit join. If the allowRemoteTcPolicyChange is FALSE, and the
     * local status of permit join is FALSE too, the TC may broadcast a Mgmt_permit_join_req
     * with permitDuration = 0 to close the network. */
    if (SS_ALLOW_REMOTE_TC_POLICY_CHANGE == FALSE) {
        if (zb_getMacAssocPermit() == FALSE) {
            printf("[PERMIT] remote policy change blocked, close network\r\n");
            u8 sn = 0;
            zb_mgmtPermitJoinReq(0xfffc, 0, 0x01, &sn, NULL);
        }
    }
}

/*********************************************************************
 * @fn      sampleGW_nwkStatusIndHandler
 *
 * @brief   Handler for NWK status indication message.
 *
 * @param   pInd - parameter of NWK status indication
 *
 * @return  None
 */
void sampleGW_nwkStatusIndHandler(zdo_nwk_status_ind_t *pNwkStatusInd)
{
    if (pNwkStatusInd->status == NWK_COMMAND_STATUS_MANY_TO_ONE_ROUTE_FAILURE ||
        pNwkStatusInd->status == NWK_COMMAND_STATUS_SOURCE_ROUTE_FAILURE) radio_route_error(false);
    printf("[NWK] nwkStatusInd: addr=0x%x, status=0x%x\r\n", pNwkStatusInd->shortAddr, pNwkStatusInd->status);
}

#endif  /* __PROJECT_TL_GW__ */
