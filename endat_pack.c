#include "endat_pack.h"
#include "endat_transport.h"

#include <stddef.h>

#define START_BITS             1U
#define F1_BITS                1U
#define PARAMETER_PAYLOAD_BITS (ENDAT_ADDRESS_BITS + ENDAT_PARAMETER_BITS)
#define POSITION_PAYLOAD_BITS  (F1_BITS + ENDAT_POSITION_BITS)
#define CRC_MASK              ((1U << ENDAT_CRC_BITS) - 1U)
#define CRC_POLYNOMIAL         0x0BU
#define ADDRESS_MASK          ((UINT32_C(1) << ENDAT_ADDRESS_BITS) - 1U)
#define PARAMETER_MASK        ((UINT32_C(1) << ENDAT_PARAMETER_BITS) - 1U)

/* The first received position bit is at the high end of its captured field. */
static uint32_t decode_lsb_first(uint32_t wire_bits, unsigned int width)
{
    uint32_t value = 0U;
    for (unsigned int i = 0U; i < width; ++i) {
        value = (value << 1U) | (wire_bits & 1U);
        wire_bits >>= 1U;
    }
    return value;
}

endat_crc_status_e endat_calculate_crc(uint64_t payload, uint16_t nbits,
                                      uint16_t *crc)
{
    if (crc == NULL) {
        return ENDAT_CRC_ERR_NULL_PTR;
    }
    if (nbits == 0U || nbits > 64U) {
        return ENDAT_CRC_ERR_INVALID_LENGTH;
    }

    /*
     * Analog Devices AN-2634 programs an all-ones seed and inverts the
     * five result bits. Feed the protected bits in their wire order.
     * The leading x^5 term is implicit when the register is masked.
     */
    unsigned int remainder = CRC_MASK;
    for (unsigned int i = nbits; i > 0U; --i) {
        unsigned int bit = (unsigned int)((payload >> (i - 1U)) & 1U);
        unsigned int feedback = (remainder >> (ENDAT_CRC_BITS - 1U))
                                ^ bit;
        remainder = (remainder << 1U) & CRC_MASK;
        if (feedback != 0U) {
            remainder ^= CRC_POLYNOMIAL;
        }
    }
    *crc = (uint16_t)(remainder ^ CRC_MASK);
    return ENDAT_CRC_OK;
}

endat_status_e endat_pack(const endat_packet_t *packet, endat_transport_t *request)
{
    if (packet == NULL || request == NULL) {
        return ENDAT_ERR_NULL_PTR;
    }
    *request = (endat_transport_t){0};

    uint32_t command = (uint32_t)packet->cmd.command;
    uint16_t nbits = ENDAT_COMMAND_BITS;
    uint16_t parameter = 0U;
    switch (packet->cmd.command) {
    case ENDAT_CMD_TX_POSITION:
        request->rx_expected_nbits = ENDAT_POSITION_REPLY_BITS;
        break;
    case ENDAT_CMD_RX_PARAMETERS:
    case ENDAT_CMD_SELECT_MEMORY:
    case ENDAT_CMD_TX_PARAMETERS:
        if (packet->cmd.mrs_or_adr > ADDRESS_MASK) {
            return ENDAT_ERR_INVALID_ARGUMENT;
        }
        if (packet->cmd.command == ENDAT_CMD_RX_PARAMETERS) {
            parameter = packet->cmd.param;
        }
        command = (command << PARAMETER_PAYLOAD_BITS)
                  | ((uint32_t)packet->cmd.mrs_or_adr << ENDAT_PARAMETER_BITS)
                  | (parameter & PARAMETER_MASK);
        nbits = ENDAT_COMMAND_BITS + PARAMETER_PAYLOAD_BITS;
        request->rx_expected_nbits = ENDAT_PARAMETER_REPLY_BITS;
        break;
    default:
        return ENDAT_ERR_UNSUPPORTED_CMD;
    }

    request->tx_command = command;
    request->tx_command_nbits = nbits;
    request->command = packet->cmd.command;
    return ENDAT_OK;
}

static void parse_position(endat_packet_t *packet, uint64_t payload, uint16_t crc)
{
    packet->pos.err_flag1 = ((payload >> ENDAT_POSITION_BITS) & 1U) != 0U;
    packet->pos.err_flag2 = false;
    /* Single-turn arrives first, so its wire bits sit above multi-turn. */
    packet->pos.pos_one_revol = decode_lsb_first(
        (uint32_t)(payload >> ENDAT_MULTI_TURN_BITS), ENDAT_SINGLE_TURN_BITS);
    packet->pos.rev_counter = (uint16_t)decode_lsb_first(
        (uint16_t)payload, ENDAT_MULTI_TURN_BITS);
    packet->pos.crc = crc;
    packet->pos_present = true;
}

static endat_status_e parse_parameter(endat_packet_t *packet, uint64_t payload,
                                      uint16_t crc)
{
    uint16_t address = (uint16_t)((payload >> ENDAT_PARAMETER_BITS) & ADDRESS_MASK);
    if (address != packet->cmd.mrs_or_adr) {
        return ENDAT_ERR_ACK_MISMATCH;
    }
    if (packet->cmd.command == ENDAT_CMD_SELECT_MEMORY) {
        return ENDAT_OK;
    }

    uint16_t value = (uint16_t)(payload & PARAMETER_MASK);
    if (packet->cmd.command == ENDAT_CMD_RX_PARAMETERS && value != packet->cmd.param) {
        return ENDAT_ERR_ACK_MISMATCH;
    }

    packet->parameter = (endat_parameter_frame_t){address, value, crc};
    packet->parameter_present = true;
    return ENDAT_OK;
}

endat_status_e endat_unpack(endat_packet_t *packet, const endat_transport_t *response)
{
    if (packet == NULL || response == NULL) {
        return ENDAT_ERR_NULL_PTR;
    }
    packet->pos_present = false;
    packet->parameter_present = false;
    packet->add_info1_present = false;
    packet->add_info2_present = false;

    uint16_t payload_bits;
    switch (packet->cmd.command) {
    case ENDAT_CMD_TX_POSITION:
        payload_bits = POSITION_PAYLOAD_BITS;
        break;
    case ENDAT_CMD_SELECT_MEMORY:
    case ENDAT_CMD_RX_PARAMETERS:
    case ENDAT_CMD_TX_PARAMETERS:
        payload_bits = PARAMETER_PAYLOAD_BITS;
        break;
    default:
        return ENDAT_ERR_UNSUPPORTED_CMD;
    }
    if (response->command != packet->cmd.command) {
        return ENDAT_ERR_INVALID_ARGUMENT;
    }
    if (response->rx_response_nbits != START_BITS + payload_bits + ENDAT_CRC_BITS) {
        return ENDAT_ERR_INVALID_LENGTH;
    }

    uint64_t frame = response->rx_response;
    if (((frame >> (response->rx_response_nbits - 1U)) & 1U) == 0U) {
        return ENDAT_ERR_INVALID_START_BIT;
    }
    /* The start bit marks framing. The CRC protects only the reply payload. */
    uint16_t crc = (uint16_t)(frame & CRC_MASK);
    uint64_t payload = (frame >> ENDAT_CRC_BITS) & ((UINT64_C(1) << payload_bits) - 1U);
    uint16_t calculated_crc;
    if (endat_calculate_crc(payload, payload_bits, &calculated_crc) != ENDAT_CRC_OK) {
        return ENDAT_ERR_INVALID_LENGTH;
    }
    if (crc != calculated_crc) {
        return ENDAT_ERR_CRC_MISMATCH;
    }

    if (packet->cmd.command == ENDAT_CMD_TX_POSITION) {
        parse_position(packet, payload, crc);
        return ENDAT_OK;
    }
    return parse_parameter(packet, payload, crc);
}
