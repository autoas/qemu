/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * AUTOSAR Eth adapter (EthAc) for the SMSC LAN91C111 controller emulated by
 * QEMU on the ARM Versatile/PB board (-M versatilepb, -nic user,model=smc91c111).
 *
 * ref: Specification of Ethernet Driver AUTOSAR CP R23-11 (Document ID 430)
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include <string.h>

#include "Eth_Config.h"
#include "EthIf.h"
#include "Std_Debug.h"
#include "smc91c111.h"
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_ETHAC 0
#define AS_LOG_ETHACE 2

#define ETHAC_MAX_RX_PER_CALL 8u

/* QEMU user mode network (slirp) defaults */
#define ETHAC_QEMU_IP 10, 0, 2, 15
#define ETHAC_HOST_LOOPBACK 127, 0, 0, 1
#define ETHAC_HOST_GATEWAY 10, 0, 2, 2
#define ETHAC_IPV4_HDR_MIN_LEN 20u
#define ETHAC_PROTO_TCP 6u
#define ETHAC_PROTO_UDP 17u

/* gratuitous ARP reply: 14 bytes ethernet + 28 bytes ARP */
#define ETHAC_ARP_FRAME_SIZE 42u
#define ETHAC_ARP_SHA 22u
#define ETHAC_ARP_SPA 28u
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
static const EthAc_ChannelConfigType *EthAc_GetConfig(const Eth_CtrlConfigType *channelConfig);
static EthAc_ChannelContextType *EthAc_GetContext(const Eth_CtrlConfigType *channelConfig);
static void EthAc_ResetBuffers(EthAc_ChannelContextType *context);
static boolean EthAc_IsAcceptedDest(const EthAc_ChannelContextType *context, const uint8 *destMac);
static uint16 EthAc_Ipv4Checksum(const uint8 *header, uint16 length);
static void EthAc_NatHostLoopback(uint8 *frame, uint16 length);
static void EthAc_AnnounceMac(const EthAc_ChannelContextType *context);
/* ================================ [ DATAS     ] ============================================== */
static const uint8 ETHAC_BROADCAST_MAC[ETH_MAC_ADDR_LENGTH] = {0xFFu, 0xFFu, 0xFFu,
                                                               0xFFu, 0xFFu, 0xFFu}; /* Flash */
static const uint8 ethAcHostLoopback[4] = {ETHAC_HOST_LOOPBACK};
static const uint8 ethAcHostGateway[4] = {ETHAC_HOST_GATEWAY};
static const uint8 ethAcLocalIp[4] = {ETHAC_QEMU_IP};
/* ================================ [ LOCALS    ] ============================================== */
static const EthAc_ChannelConfigType *EthAc_GetConfig(const Eth_CtrlConfigType *channelConfig) {
  return (const EthAc_ChannelConfigType *)channelConfig->AcContext;
}

static EthAc_ChannelContextType *EthAc_GetContext(const Eth_CtrlConfigType *channelConfig) {
  return EthAc_GetConfig(channelConfig)->Context;
}

static void EthAc_ResetBuffers(EthAc_ChannelContextType *context) {
  context->TxBusyMask = 0u;
  context->TxPendingMask = 0u;
}

static boolean EthAc_IsAcceptedDest(const EthAc_ChannelContextType *context, const uint8 *destMac) {
  boolean accepted = FALSE;
#if (ETHAC_MAX_FILTER > 0u)
  uint8 i;
#endif

  if ((0 == memcmp(destMac, ETHAC_BROADCAST_MAC, ETH_MAC_ADDR_LENGTH)) ||
      (0 == memcmp(destMac, context->PhysAddr, ETH_MAC_ADDR_LENGTH))) {
    accepted = TRUE;
  }
#if (ETHAC_MAX_FILTER > 0u)
  else {
    for (i = 0u; i < context->FilterCount; i++) {
      if (0 == memcmp(destMac, context->FilterAddr[i], ETH_MAC_ADDR_LENGTH)) {
        accepted = TRUE;
        break;
      }
    }
  }
#endif

  return accepted;
}

static uint16 EthAc_Ipv4Checksum(const uint8 *header, uint16 length) {
  uint32 sum = 0u;
  uint16 i;

  for (i = 0u; (i + 1u) < length; i += 2u) {
    sum += (uint32)(((uint16)header[i] << 8) | (uint16)header[i + 1u]);
  }
  while (0u != (sum >> 16)) {
    sum = (sum & 0xFFFFu) + (sum >> 16);
  }

  return (uint16)(~sum);
}

/* RFC 1624 incremental checksum update for the pseudo-header source address change
 * 127.0.0.1 -> 10.0.2.2, applied to UDP/TCP checksums (nonzero for UDP). */
static void EthAc_UpdateNatTransportChecksum(uint8 *segment, uint16 cksumOffset, uint16 length) {
  uint16 oldCksum;
  uint16 newCksum;
  uint32 sum;

  if (length < (cksumOffset + 2u)) {
    return;
  }
  oldCksum = (uint16)(((uint16)segment[cksumOffset] << 8) | (uint16)segment[cksumOffset + 1u]);
  if (0u == oldCksum) {
    return; /* RFC 768: zero UDP checksum means no checksum was generated */
  }
  sum = (uint32)(uint16)(~oldCksum);
  sum += ((uint32)ethAcHostGateway[0] << 8) | (uint32)ethAcHostGateway[1];
  sum += ((uint32)ethAcHostGateway[2] << 8) | (uint32)ethAcHostGateway[3];
  sum += (uint32)(uint16)(~(((uint16)ethAcHostLoopback[0] << 8) | (uint16)ethAcHostLoopback[1]));
  sum += (uint32)(uint16)(~(((uint16)ethAcHostLoopback[2] << 8) | (uint16)ethAcHostLoopback[3]));
  while (0u != (sum >> 16)) {
    sum = (sum & 0xFFFFu) + (sum >> 16);
  }
  newCksum = (uint16)(~sum);
  if (0u == newCksum) {
    newCksum = 0xFFFFu;
  }
  segment[cksumOffset] = (uint8)(newCksum >> 8);
  segment[cksumOffset + 1u] = (uint8)(newCksum & 0xFFu);
}

/* Packets sent by a host tester bound to 127.0.0.1 arrive in the guest with source address
 * 127.0.0.1, which slirp can not route back to. Translate it to the slirp gateway alias
 * 10.0.2.2 on reception (see doc/CN/BL-DoIP-QEMU.md section 3.3(3)). */
static void EthAc_NatHostLoopback(uint8 *frame, uint16 length) {
  uint8 *ip;
  uint16 ipHeaderLen;
  uint16 checksum;
  uint16 segLen;

  if (length < (ETHAC_HEADER_LENGTH + ETHAC_IPV4_HDR_MIN_LEN)) {
    /* too short to carry an IPv4 header */
  } else if ((0x08 != frame[12]) || (0x00 != frame[13])) {
    /* not an IPv4 frame */
  } else {
    ip = &frame[ETHAC_HEADER_LENGTH];
    if ((0x45 != ip[0]) || (0 != memcmp(&ip[12], ethAcHostLoopback, sizeof(ethAcHostLoopback)))) {
      /* only translate plain IPv4 frames from host loopback */
    } else {
      ipHeaderLen = (uint16)((ip[0] & 0x0Fu) * 4u);
      segLen = (uint16)(length - ETHAC_HEADER_LENGTH - ipHeaderLen);
      if (ETHAC_PROTO_UDP == ip[9]) {
        EthAc_UpdateNatTransportChecksum(&ip[ipHeaderLen], 6u, segLen);
      } else if (ETHAC_PROTO_TCP == ip[9]) {
        EthAc_UpdateNatTransportChecksum(&ip[ipHeaderLen], 16u, segLen);
      }
      memcpy(&ip[12], ethAcHostGateway, sizeof(ethAcHostGateway));
      ip[10] = 0u;
      ip[11] = 0u;
      checksum = EthAc_Ipv4Checksum(ip, ipHeaderLen);
      ip[10] = (uint8)(checksum >> 8);
      ip[11] = (uint8)(checksum & 0xFFu);
    }
  }
}

/* Gratuitous ARP reply so slirp learns the guest MAC before the first frame arrives. */
static void EthAc_AnnounceMac(const EthAc_ChannelContextType *context) {
  uint8 frame[ETHAC_ARP_FRAME_SIZE];
  uint8 *ip = &frame[ETHAC_ARP_SPA];

  memset(frame, 0, sizeof(frame));
  memset(&frame[0], 0xFFu, ETH_MAC_ADDR_LENGTH);
  memcpy(&frame[6], context->PhysAddr, ETH_MAC_ADDR_LENGTH);
  memcpy(&frame[ETHAC_ARP_SHA], context->PhysAddr, ETH_MAC_ADDR_LENGTH);
  frame[12] = 0x08u;
  frame[13] = 0x06u; /* ARP */
  frame[14] = 0x00u;
  frame[15] = 0x01u; /* Ethernet */
  frame[16] = 0x08u;
  frame[17] = 0x00u; /* IPv4 */
  frame[18] = ETH_MAC_ADDR_LENGTH;
  frame[19] = 4u;
  frame[20] = 0x00u;
  frame[21] = 0x02u; /* ARP reply */
  memcpy(&ip[0], ethAcLocalIp, sizeof(ethAcLocalIp));
  memcpy(&ip[4], ethAcLocalIp, sizeof(ethAcLocalIp));
  (void)smc91c111_send(frame, (uint16)sizeof(frame));
}
/* ================================ [ FUNCTIONS ] ============================================== */
void Eth_AcInit(const Eth_CtrlConfigType *configPtr) {
  const EthAc_ChannelConfigType *ethConfig = EthAc_GetConfig(configPtr);
  EthAc_ChannelContextType *context = ethConfig->Context;

  smc91c111_init();
  smc91c111_get_mac(context->PhysAddr);
  context->LinkUp = FALSE;
  EthAc_ResetBuffers(context);
#if (ETHAC_MAX_FILTER > 0u)
  context->FilterCount = 0u;
#endif
  ASLOG(ETHAC, ("MAC %02X:%02X:%02X:%02X:%02X:%02X\n", context->PhysAddr[0], context->PhysAddr[1],
                context->PhysAddr[2], context->PhysAddr[3], context->PhysAddr[4],
                context->PhysAddr[5]));
}

void Eth_AcSetControllerMode(const Eth_CtrlConfigType *configPtr, Eth_ModeType mode) {
  const EthAc_ChannelConfigType *ethConfig = EthAc_GetConfig(configPtr);
  EthAc_ChannelContextType *context = ethConfig->Context;

  if (ETH_MODE_ACTIVE == mode) {
    context->LinkUp = TRUE;
    EthAc_AnnounceMac(context);
  } else {
    context->LinkUp = FALSE;
    EthAc_ResetBuffers(context);
  }
}

void Eth_AcGetControllerMode(const Eth_CtrlConfigType *configPtr, Eth_ModeType *modePtr) {
  EthAc_ChannelContextType *context = EthAc_GetContext(configPtr);

  if (TRUE == context->LinkUp) {
    *modePtr = ETH_MODE_ACTIVE;
  } else {
    *modePtr = ETH_MODE_DOWN;
  }
}

void Eth_AcGetPhysAddr(const Eth_CtrlConfigType *configPtr, uint8 *physAddrPtr) {
  EthAc_ChannelContextType *context = EthAc_GetContext(configPtr);

  memcpy(physAddrPtr, context->PhysAddr, ETH_MAC_ADDR_LENGTH);
}

void Eth_AcSetPhysAddr(const Eth_CtrlConfigType *configPtr, const uint8 *physAddrPtr) {
  EthAc_ChannelContextType *context = EthAc_GetContext(configPtr);

  memcpy(context->PhysAddr, physAddrPtr, ETH_MAC_ADDR_LENGTH);
}

Std_ReturnType Eth_AcUpdatePhysAddrFilter(const Eth_CtrlConfigType *configPtr,
                                          const uint8 *physAddrPtr, Eth_FilterActionType action) {
  Std_ReturnType ret = E_NOT_OK;
  EthAc_ChannelContextType *context = EthAc_GetContext(configPtr);
#if (ETHAC_MAX_FILTER > 0u)
  uint8 i;

  if (ETH_ADD_TO_FILTER == action) {
    ret = E_OK;
    if (context->FilterCount >= ETHAC_MAX_FILTER) {
      ret = E_NOT_OK;
    } else {
      for (i = 0u; i < context->FilterCount; i++) {
        if (0 == memcmp(context->FilterAddr[i], physAddrPtr, ETH_MAC_ADDR_LENGTH)) {
          ret = E_OK;
          break;
        }
      }
      if (E_OK == ret) {
        if (i >= context->FilterCount) {
          memcpy(context->FilterAddr[context->FilterCount], physAddrPtr, ETH_MAC_ADDR_LENGTH);
          context->FilterCount++;
        }
      }
    }
  } else {
    ret = E_NOT_OK;
    for (i = 0u; i < context->FilterCount; i++) {
      if (0 == memcmp(context->FilterAddr[i], physAddrPtr, ETH_MAC_ADDR_LENGTH)) {
        context->FilterCount--;
        if (i < context->FilterCount) {
          memcpy(context->FilterAddr[i], context->FilterAddr[context->FilterCount],
                 ETH_MAC_ADDR_LENGTH);
        }
        ret = E_OK;
        break;
      }
    }
  }
#else
  (void)physAddrPtr;
  (void)action;
  ret = E_OK;
#endif

  return ret;
}

BufReq_ReturnType Eth_AcProvideTxBuffer(const Eth_CtrlConfigType *configPtr, uint8 priority,
                                        Eth_BufIdxType *bufIdxPtr, uint8 **bufPtr,
                                        uint16 *lenBytePtr) {
  BufReq_ReturnType ret = BUFREQ_E_BUSY;
  EthAc_ChannelContextType *context = EthAc_GetContext(configPtr);
  uint8 bufIdx;
  uint16 maxLen = ETHAC_MAX_FRAME_LENGTH - ETHAC_HEADER_LENGTH;

  (void)priority;
  for (bufIdx = 0u; bufIdx < ETHAC_MAX_TX_BUFFERS; bufIdx++) {
    if (0u == (context->TxBusyMask & (1u << bufIdx))) {
      break;
    }
  }
  if (bufIdx >= ETHAC_MAX_TX_BUFFERS) {
    ret = BUFREQ_E_BUSY;
  } else if (*lenBytePtr > maxLen) {
    *lenBytePtr = maxLen;
    ret = BUFREQ_E_OVFL;
  } else {
    context->TxBusyMask |= (uint8)(1u << bufIdx);
    *bufIdxPtr = bufIdx;
    *bufPtr = &context->TxFrame[bufIdx][ETHAC_HEADER_LENGTH];
    ret = BUFREQ_OK;
  }

  return ret;
}

Std_ReturnType Eth_AcTransmit(const Eth_CtrlConfigType *configPtr, Eth_BufIdxType bufIdx,
                              Eth_FrameType frameType, boolean txConfirmation, uint16 lenByte,
                              const uint8 *physAddrPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const EthAc_ChannelConfigType *ethConfig = EthAc_GetConfig(configPtr);
  EthAc_ChannelContextType *context = ethConfig->Context;
  uint16 frameLen = ETHAC_HEADER_LENGTH + lenByte;
  uint8 *frame = NULL;

  if (bufIdx >= ETHAC_MAX_TX_BUFFERS) {
    ret = E_NOT_OK;
  } else {
    frame = context->TxFrame[bufIdx];
    memcpy(&frame[0], physAddrPtr, ETH_MAC_ADDR_LENGTH);
    memcpy(&frame[6], context->PhysAddr, ETH_MAC_ADDR_LENGTH);
    frame[12] = (uint8)((frameType >> 8) & 0xFFu);
    frame[13] = (uint8)(frameType & 0xFFu);
    if (FALSE == context->LinkUp) {
      ret = E_NOT_OK;
    } else if (FALSE == smc91c111_send(frame, frameLen)) {
      ret = E_NOT_OK;
    } else {
      ret = E_OK;
    }
    context->TxResult[bufIdx] = ret;
    if (TRUE == txConfirmation) {
      context->TxPendingMask |= (uint8)(1u << bufIdx);
    } else {
      context->TxBusyMask &= (uint8)(~(1u << bufIdx));
    }
  }

  return ret;
}

void Eth_AcReceive(const Eth_CtrlConfigType *configPtr) {
  const EthAc_ChannelConfigType *ethConfig = EthAc_GetConfig(configPtr);
  EthAc_ChannelContextType *context = ethConfig->Context;
  uint8 frame[ETHAC_MAX_FRAME_LENGTH];
  uint8 count = 0u;
  uint16 frameLen;
  Eth_FrameType frameType;
  boolean isBroadcast;

  if (TRUE == context->LinkUp) {
    while (count < ETHAC_MAX_RX_PER_CALL) {
      frameLen = smc91c111_recv(frame, (uint16)sizeof(frame));
      if (0u == frameLen) {
        break;
      }
      EthAc_NatHostLoopback(frame, frameLen);
      if (TRUE == EthAc_IsAcceptedDest(context, &frame[0])) {
        frameType = (Eth_FrameType)(((uint16)frame[12] << 8) | (uint16)frame[13]);
        if (0 == memcmp(&frame[0], ETHAC_BROADCAST_MAC, ETH_MAC_ADDR_LENGTH)) {
          isBroadcast = TRUE;
        } else {
          isBroadcast = FALSE;
        }
        EthIf_RxIndication(ethConfig->CtrlIdx, frameType, isBroadcast, &frame[6],
                           &frame[ETHAC_HEADER_LENGTH], frameLen - ETHAC_HEADER_LENGTH);
      }
      count++;
    }
  }
}

Std_ReturnType Eth_AcTxConfirmation(const Eth_CtrlConfigType *configPtr, Eth_BufIdxType *bufIdxPtr,
                                    Std_ReturnType *resultPtr) {
  Std_ReturnType ret = E_NOT_OK;
  EthAc_ChannelContextType *context = EthAc_GetContext(configPtr);
  uint8 bufIdx;

  for (bufIdx = 0u; bufIdx < ETHAC_MAX_TX_BUFFERS; bufIdx++) {
    if (0u != (context->TxPendingMask & (1u << bufIdx))) {
      context->TxPendingMask &= (uint8)(~(1u << bufIdx));
      context->TxBusyMask &= (uint8)(~(1u << bufIdx));
      *bufIdxPtr = bufIdx;
      *resultPtr = context->TxResult[bufIdx];
      ret = E_OK;
      break;
    }
  }

  return ret;
}

Std_ReturnType Eth_AcGetLinkState(const Eth_CtrlConfigType *configPtr, boolean *linkUpPtr) {
  EthAc_ChannelContextType *context = EthAc_GetContext(configPtr);

  *linkUpPtr = context->LinkUp;

  return E_OK;
}
