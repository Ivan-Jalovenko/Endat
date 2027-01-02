#ifndef ENDAT_PACK_H
#define ENDAT_PACK_H

#include <stdint.h>
#include <stdbool.h>

#define ENDAT_COMMAND_BITS       6U
#define ENDAT_ADDRESS_BITS       8U
#define ENDAT_PARAMETER_BITS    16U
#define ENDAT_SINGLE_TURN_BITS  19U
#define ENDAT_MULTI_TURN_BITS   16U
#define ENDAT_POSITION_BITS     (ENDAT_SINGLE_TURN_BITS + ENDAT_MULTI_TURN_BITS)
#define ENDAT_CRC_BITS           5U
#define ENDAT_POSITION_REPLY_BITS  (2U + ENDAT_POSITION_BITS + ENDAT_CRC_BITS)
#define ENDAT_PARAMETER_REPLY_BITS (1U + ENDAT_ADDRESS_BITS + ENDAT_PARAMETER_BITS + ENDAT_CRC_BITS)
#define ENDAT_POSITION_22_REPLY_BITS (ENDAT_POSITION_REPLY_BITS + 1U)
#define ENDAT_AI_PAYLOAD_BITS   24U
#define ENDAT_AI_BLOCK_BITS     (1U + ENDAT_AI_PAYLOAD_BITS + ENDAT_CRC_BITS)

/* ------------------------------------------------------------------ */
/* Commands                                                           */
/* ------------------------------------------------------------------ */

typedef enum {
    /* EnDat 2.1 commands (also supported by EnDat 2.2) */
    ENDAT_CMD_TX_POSITION                       = 0x07,
    ENDAT_CMD_SELECT_MEMORY                     = 0x0E,
    ENDAT_CMD_RX_PARAMETERS                     = 0x1C,
    ENDAT_CMD_TX_PARAMETERS                     = 0x23,
    ENDAT_CMD_RESET                             = 0x2A,
    ENDAT_CMD_TX_TEST_VALUES                    = 0x15,
    ENDAT_CMD_RX_TEST_COMMAND                   = 0x31,

    /* EnDat 2.2 commands */
    ENDAT_CMD_TX_POSITION_WITH_INFO             = 0x38,
    ENDAT_CMD_TX_POSITION_SELECT_MEMORY         = 0x09,
    ENDAT_CMD_TX_POSITION_RX_PARAMETERS         = 0x1B,
    ENDAT_CMD_TX_POSITION_TX_PARAMETERS         = 0x24,
    ENDAT_CMD_TX_POSITION_RESET_ERRORS          = 0x2D,
    ENDAT_CMD_TX_POSITION_RX_TEST_COMMAND       = 0x36,
    ENDAT_CMD_RX_COMMUNICATION_COMMAND          = 0x12
} endat_cmd_e;

/* ------------------------------------------------------------------ */
/* MRS codes (memory range selection / additional info selection)     */
/* ------------------------------------------------------------------ */

typedef enum {
    /* Additional information 1 (C7..C0 = 0100 xxxx) */
    ENDAT_MRS_AI1_NOP                           = 0x40,
    ENDAT_MRS_AI1_DIAGNOSIS                     = 0x41,
    ENDAT_MRS_AI1_POS2_WORD1_LSB                = 0x42,
    ENDAT_MRS_AI1_POS2_WORD2                    = 0x43,
    ENDAT_MRS_AI1_POS2_WORD3_MSB                = 0x44,
    ENDAT_MRS_AI1_ACK_MEM_CONTENT_LSB           = 0x45,
    ENDAT_MRS_AI1_ACK_MEM_CONTENT_MSB           = 0x46,
    ENDAT_MRS_AI1_ACK_MRS_CODE                  = 0x47,
    ENDAT_MRS_AI1_ACK_TEST_COMMAND              = 0x48,
    ENDAT_MRS_AI1_TEST_VALUES_WORD1_LSB         = 0x49,
    ENDAT_MRS_AI1_TEST_VALUES_WORD2             = 0x4A,
    ENDAT_MRS_AI1_TEST_VALUES_WORD3_MSB         = 0x4B,
    ENDAT_MRS_AI1_TEMPERATURE_1                 = 0x4C,
    ENDAT_MRS_AI1_TEMPERATURE_2                 = 0x4D,
    ENDAT_MRS_AI1_ADDITIONAL_SENSORS            = 0x4E,
    ENDAT_MRS_AI1_NO_MORE                       = 0x4F,

    /* Additional information 2 (C7..C0 = 0101 xxxx) */
    ENDAT_MRS_AI2_NOP                           = 0x50,
    ENDAT_MRS_AI2_COMMUTATION                   = 0x51,
    ENDAT_MRS_AI2_ACCELERATION                  = 0x52,
    ENDAT_MRS_AI2_COMMUTATION_ACCELERATION      = 0x53,
    ENDAT_MRS_AI2_LIMIT_POSITION                = 0x54,
    ENDAT_MRS_AI2_LIMIT_POSITION_ACCELERATION   = 0x55,
    ENDAT_MRS_AI2_ASYNC_POS_WORD1_LSB           = 0x56,
    ENDAT_MRS_AI2_ASYNC_POS_WORD2               = 0x57,
    ENDAT_MRS_AI2_ASYNC_POS_WORD3_MSB           = 0x58,
    ENDAT_MRS_AI2_OPERATING_STATUS_ERR_SRC      = 0x59,
    /* 0x5A..0x5E: not used at present */
    ENDAT_MRS_AI2_NO_MORE                       = 0x5F
} endat_mrs_e;

/* ------------------------------------------------------------------ */
/* Status codes                                                       */
/* ------------------------------------------------------------------ */

typedef enum {
    ENDAT_OK = 0,
    ENDAT_ERR_INCOMPLETE_CMD,
    ENDAT_ERR_UNSUPPORTED_CMD,
    ENDAT_ERR_MISSING_PARAMS,
    ENDAT_ERR_NULL_PTR,
    ENDAT_ERR_GENERIC,
    ENDAT_ERR_INVALID_ARGUMENT,
    ENDAT_ERR_INVALID_LENGTH,
    ENDAT_ERR_INVALID_START_BIT,
    ENDAT_ERR_CRC_MISMATCH,
    ENDAT_ERR_ACK_MISMATCH,
    ENDAT_ERR_TRANSPORT,
    ENDAT_ERR_AI_LENGTH,
    ENDAT_ERR_AI_LEADING_BIT,
    ENDAT_ERR_AI1_CRC_MISMATCH,
    ENDAT_ERR_AI2_CRC_MISMATCH,
    ENDAT_ERR_INVALID_SUPPLEMENT,
    ENDAT_ERR_UNSUPPORTED_MRS,
    ENDAT_ERR_PHASE,
    ENDAT_ERR_BUSY,
    ENDAT_ERR_ACK_PENDING,
    ENDAT_ERR_ACK_MISSING,
    ENDAT_ERR_START_TIMEOUT
} endat_status_e;

typedef enum {
    ENDAT_CRC_OK = 0,
    ENDAT_CRC_ERR_NULL_PTR,
    ENDAT_CRC_ERR_GENERIC,
    ENDAT_CRC_ERR_INVALID_LENGTH
} endat_crc_status_e;

/* ------------------------------------------------------------------ */
/* Frames                                                             */
/* ------------------------------------------------------------------ */

typedef struct {
    endat_cmd_e command;
    uint16_t    mrs_or_adr;
    uint16_t    param;
} endat_device_frame_t;

typedef struct {
    /* Normalized errors. F1 is active-high and F2 is active-low on DATA. */
    bool err_flag1;
    bool err_flag2;
    uint32_t pos_one_revol;
    uint16_t rev_counter;
    uint16_t crc;
} endat_position_frame_t;

typedef struct {
    uint16_t address;
    uint16_t value;
    uint16_t crc;
} endat_parameter_frame_t;

typedef struct {
    bool wrn;
    bool rm;
    bool busy;
    uint16_t info;
    uint16_t adr_or_data;
    uint16_t data;
    uint16_t crc;
} endat_add_info_t;

typedef struct {
    endat_device_frame_t   cmd;
    endat_position_frame_t pos;
    endat_add_info_t       add_info1;
    endat_add_info_t       add_info2;

    bool                   pos_present;
    bool                   add_info1_present;
    bool                   add_info2_present;

    endat_parameter_frame_t parameter;
    bool                    parameter_present;
} endat_packet_t;

/* Include endat_transport.h to allocate or access a transport object. */
typedef struct endat_transport endat_transport_t;

/* ------------------------------------------------------------------ */
/* API                                                                */
/* ------------------------------------------------------------------ */

/**
 * @brief  Packs an EnDat 2.1 request for the transport.
 *
 * @param[in]  packet  Initialized packet containing the command and its parameters.
 * @param[out] request Transmission-ready transport data.
 *
 * @return ENDAT_OK on success, otherwise an ENDAT_ERR_* code.
 */
endat_status_e endat_pack(const endat_packet_t *packet, endat_transport_t *request);

/**
 * @brief  Parses an EnDat 2.1 reply captured by the transport.
 *
 * @param[in,out] packet  Packet holding the previously sent command; filled with the reply.
 * @param[in]     response  Captured reply, its actual bit count and the original command.
 *
 * @return ENDAT_OK on success, otherwise an ENDAT_ERR_* code.
 */
endat_status_e endat_unpack(endat_packet_t *packet, const endat_transport_t *response);

/**
 * @brief  Calculates the CRC of right-aligned payload bits.
 *
 * @param[in]  payload  Protected bits in wire order, with the first bit at nbits - 1.
 * @param[in]  nbits    Number of bits to include, from 1 through 64.
 * @param[out] crc    Resulting CRC.
 *
 * @return ENDAT_CRC_OK on success, otherwise an ENDAT_CRC_ERR_* code.
 */
endat_crc_status_e endat_calculate_crc(uint64_t payload, uint16_t nbits, uint16_t *crc);


#endif /* ENDAT_PACK_H */
