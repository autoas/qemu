/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of Ethernet Driver AUTOSAR CP R23-11 (Document ID 430)
 */
#ifndef ETH_CONFIG_H
#define ETH_CONFIG_H
/* ================================ [ INCLUDES  ] ============================================== */
#include "Eth.h"
#ifdef __cplusplus
extern "C" {
#endif
/* ================================ [ MACROS    ] ============================================== */
#define ETHAC_MAX_TX_BUFFERS 4u
#define ETHAC_HEADER_LENGTH 14u
#define ETHAC_MAX_FRAME_LENGTH 1514u
#define ETHAC_MAX_FILTER 4u
/* ================================ [ TYPES     ] ============================================== */
typedef struct {
  uint8 State; /* Eth_PrivStateType: UNINIT / DOWN / ACTIVE, 1 byte RAM per controller */
} Eth_CtrlContextType;

typedef struct {
  uint8 CtrlIdx;                       /* AUTOSAR CtrlIdx, used for EthIf_* indications */
  uint8 PhysAddr[ETH_MAC_ADDR_LENGTH]; /* MAC read back from SMSC 91C111 */
  boolean LinkUp;
  uint8 TxFrame[ETHAC_MAX_TX_BUFFERS][ETHAC_MAX_FRAME_LENGTH];
  uint8 TxBusyMask;
  uint8 TxPendingMask;
  Std_ReturnType TxResult[ETHAC_MAX_TX_BUFFERS];
#if (ETHAC_MAX_FILTER > 0u)
  uint8 FilterAddr[ETHAC_MAX_FILTER][ETH_MAC_ADDR_LENGTH];
  uint8 FilterCount;
#endif
} EthAc_ChannelContextType;

typedef struct {
  uint8 CtrlIdx;
  EthAc_ChannelContextType *Context;
  boolean Promiscuous;
} EthAc_ChannelConfigType;

typedef struct Eth_CtrlConfig_s {
  uint8 CtrlIdx;                /* hardware controller id */
  Eth_CtrlContextType *Context; /* general AUTOSAR private context */
  void *AcContext;              /* opaque board adapter config */
  const uint8 *PhysAddr;        /* initial MAC in Flash/const */
  uint8 NumOfRxQueues;
} Eth_CtrlConfigType;

struct Eth_Config_s {
  uint8 NumOfControllers;
  const Eth_CtrlConfigType *CtrlConfigs;
};
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
extern const Eth_ConfigType Eth_Config;
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
#ifdef __cplusplus
}
#endif
#endif /* ETH_CONFIG_H */
