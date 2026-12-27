/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of Ethernet Driver AUTOSAR CP R23-11 (Document ID 430)
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "Eth_Config.h"
/* ================================ [ MACROS    ] ============================================== */
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
static Eth_CtrlContextType ethContext0;
static EthAc_ChannelContextType ethAcContext0;

/* Overridden by smc91c111_get_mac() during Eth_AcInit(); QEMU user mode networking
 * assigns 52:54:00:12:34:56 by default and TcpIpV2_Cfg.c uses the same address. */
static const uint8 ethPhysAddr0[ETH_MAC_ADDR_LENGTH] = {0x52u, 0x54u, 0x00u,
                                                        0x12u, 0x34u, 0x56u}; /* Flash */

static const EthAc_ChannelConfigType ethAcConfig0 = {0u, &ethAcContext0, TRUE};

static const Eth_CtrlConfigType ethCtrlConfigs[] = {
  {0u, &ethContext0, (void *)&ethAcConfig0, ethPhysAddr0,
   1u}}; /* CtrlIdx, Context, AcContext, PhysAddr, NumOfRxQueues */

const Eth_ConfigType Eth_Config = {1u, ethCtrlConfigs}; /* NumOfControllers, CtrlConfigs */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
