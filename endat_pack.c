#include "endat_pack.h"
#include "endat_transport.h"

#include <stddef.h>

#define START_BITS             1U
#define PARAMETER_PAYLOAD_BITS (ENDAT_ADDRESS_BITS + ENDAT_PARAMETER_BITS)
#define CRC_MASK              ((1U << ENDAT_CRC_BITS) - 1U)
#define CRC_POLYNOMIAL         0x0BU
#define ADDRESS_MASK          ((UINT32_C(1) << ENDAT_ADDRESS_BITS) - 1U)
#define PARAMETER_MASK        ((UINT32_C(1) << ENDAT_PARAMETER_BITS) - 1U)

bool endat_is_position_22(endat_cmd_e command)
{
    return command == ENDAT_CMD_TX_POSITION_WITH_INFO ||
           command == ENDAT_CMD_TX_POSITION_SELECT_MEMORY ||
           command == ENDAT_CMD_TX_POSITION_RX_PARAMETERS ||
           command == ENDAT_CMD_TX_POSITION_TX_PARAMETERS;
}

bool endat_is_parameter_22(endat_cmd_e command)
{
    return command == ENDAT_CMD_TX_POSITION_RX_PARAMETERS ||
           command == ENDAT_CMD_TX_POSITION_TX_PARAMETERS;
}

uint16_t endat_supplement_nbits(endat_cmd_e command)
{
    switch (command) {
    case ENDAT_CMD_TX_POSITION_SELECT_MEMORY:
    case ENDAT_CMD_TX_POSITION_TX_PARAMETERS:
        return START_BITS + ENDAT_ADDRESS_BITS;
    case ENDAT_CMD_TX_POSITION_RX_PARAMETERS:
        return START_BITS + PARAMETER_PAYLOAD_BITS;
    default:
        return 0U;
    }
}

endat_status_e endat_command_lengths(endat_cmd_e command, uint16_t *tx_bits, uint16_t *rx_bits)
{
    switch (command) {
    case ENDAT_CMD_TX_POSITION:
        *tx_bits = ENDAT_COMMAND_BITS;
        *rx_bits = ENDAT_POSITION_REPLY_BITS;
        break;
    case ENDAT_CMD_TX_POSITION_WITH_INFO:
    case ENDAT_CMD_TX_POSITION_SELECT_MEMORY:
    case ENDAT_CMD_TX_POSITION_RX_PARAMETERS:
    case ENDAT_CMD_TX_POSITION_TX_PARAMETERS:
        *tx_bits = ENDAT_COMMAND_BITS;
        *rx_bits = ENDAT_POSITION_22_REPLY_BITS;
        break;
    case ENDAT_CMD_SELECT_MEMORY:
    case ENDAT_CMD_RX_PARAMETERS:
    case ENDAT_CMD_TX_PARAMETERS:
        *tx_bits = ENDAT_COMMAND_BITS + PARAMETER_PAYLOAD_BITS;
        *rx_bits = ENDAT_PARAMETER_REPLY_BITS;
        break;
    default:
        return ENDAT_ERR_UNSUPPORTED_CMD;
    }
    return ENDAT_OK;
}

int endat_mrs_channel(uint16_t mrs)
{
    switch (mrs) {
    case ENDAT_MRS_AI1_NOP:
    case ENDAT_MRS_AI1_DIAGNOSIS:
    case ENDAT_MRS_AI1_ACK_MEM_CONTENT_LSB:
    case ENDAT_MRS_AI1_ACK_MEM_CONTENT_MSB:
    case ENDAT_MRS_AI1_ACK_MRS_CODE:
    case ENDAT_MRS_AI1_TEMPERATURE_1:
    case ENDAT_MRS_AI1_NO_MORE:
        return 1;
    case ENDAT_MRS_AI2_NOP:
    case ENDAT_MRS_AI2_COMMUTATION:
    case ENDAT_MRS_AI2_ACCELERATION:
    case ENDAT_MRS_AI2_NO_MORE:
        return 2;
    default:
        return mrs >= 0x40U && mrs <= 0x5FU ? -1 : 0;
    }
}

void endat_apply_ai_selection(endat_ai_config_t *config, uint16_t mrs, int channel)
{
    if (channel == 1) {
        config->add_info1_enabled = mrs != ENDAT_MRS_AI1_NO_MORE;
        config->add_info1_mrs = config->add_info1_enabled ? mrs : 0U;
    } else if (channel == 2) {
        config->add_info2_enabled = mrs != ENDAT_MRS_AI2_NO_MORE;
        config->add_info2_mrs = config->add_info2_enabled ? mrs : 0U;
    }
}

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
    uint16_t tx_bits, rx_bits;
    endat_status_e status = endat_command_lengths(packet->cmd.command, &tx_bits, &rx_bits);
    if (status != ENDAT_OK) {
        return status;
    }
    uint16_t parameter = 0U;
    switch (packet->cmd.command) {
    case ENDAT_CMD_TX_POSITION:
    case ENDAT_CMD_TX_POSITION_WITH_INFO:
        break;
    case ENDAT_CMD_TX_POSITION_SELECT_MEMORY:
    case ENDAT_CMD_TX_POSITION_RX_PARAMETERS:
    case ENDAT_CMD_TX_POSITION_TX_PARAMETERS: {
        if (packet->cmd.mrs_or_adr > ADDRESS_MASK) {
            return ENDAT_ERR_INVALID_ARGUMENT;
        }
        uint16_t supplement_bits = endat_supplement_nbits(packet->cmd.command);
        uint32_t supplement = packet->cmd.mrs_or_adr;
        if (packet->cmd.command == ENDAT_CMD_TX_POSITION_SELECT_MEMORY) {
            int channel = endat_mrs_channel(packet->cmd.mrs_or_adr);
            if (channel < 0) {
                return ENDAT_ERR_UNSUPPORTED_MRS;
            }
            if (channel == 1) {
                request->add_info1_control = supplement == ENDAT_MRS_AI1_NO_MORE ?
                                             ENDAT_AI_DISABLE : ENDAT_AI_ENABLE;
            } else if (channel == 2) {
                request->add_info2_control = supplement == ENDAT_MRS_AI2_NO_MORE ?
                                             ENDAT_AI_DISABLE : ENDAT_AI_ENABLE;
            }
        } else if (packet->cmd.command == ENDAT_CMD_TX_POSITION_RX_PARAMETERS) {
            supplement = (supplement << ENDAT_PARAMETER_BITS) | packet->cmd.param;
        }
        request->tx_supplement = (UINT32_C(1) << (supplement_bits - 1U)) | supplement;
        request->tx_supplement_nbits = supplement_bits;
        break;
    }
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
        break;
    default:
        return ENDAT_ERR_UNSUPPORTED_CMD;
    }

    request->tx_command = command;
    request->tx_command_nbits = tx_bits;
    request->rx_expected_nbits = rx_bits;
    request->command = packet->cmd.command;
    request->intended_request = packet->cmd;
    return ENDAT_OK;
}

static void parse_position(endat_packet_t *packet, uint64_t payload, uint16_t crc, bool version22)
{
    packet->pos.err_flag1 = ((payload >> (ENDAT_POSITION_BITS + (version22 ? 1U : 0U))) & 1U) != 0U;
    packet->pos.err_flag2 = version22 && ((payload >> ENDAT_POSITION_BITS) & 1U) == 0U;
    /* Single-turn arrives first, so its wire bits sit above multi-turn. */
    packet->pos.pos_one_revol = decode_lsb_first(
        (uint32_t)(payload >> ENDAT_MULTI_TURN_BITS), ENDAT_SINGLE_TURN_BITS);
    packet->pos.rev_counter = (uint16_t)decode_lsb_first(
        (uint16_t)payload, ENDAT_MULTI_TURN_BITS);
    packet->pos.crc = crc;
    packet->pos_present = true;
}

static endat_status_e parse_ai(uint32_t frame, uint16_t nbits, endat_add_info_t *info,
                               endat_status_e crc_error)
{
    if (nbits != ENDAT_AI_BLOCK_BITS || (frame >> ENDAT_AI_BLOCK_BITS) != 0U) {
        return ENDAT_ERR_AI_LENGTH;
    }
    if ((frame >> (ENDAT_AI_BLOCK_BITS - 1U)) != 0U) {
        return ENDAT_ERR_AI_LEADING_BIT;
    }
    uint32_t payload = frame >> ENDAT_CRC_BITS;
    uint16_t crc;
    if (endat_calculate_crc(payload, ENDAT_AI_PAYLOAD_BITS, &crc) != ENDAT_CRC_OK ||
        crc != (frame & CRC_MASK)) {
        return crc_error;
    }
    info->wrn = ((payload >> 23U) & 1U) != 0U;
    info->rm = ((payload >> 22U) & 1U) != 0U;
    info->busy = ((payload >> 21U) & 1U) != 0U;
    info->info = (uint16_t)((payload >> 16U) & 0x1FU);
    info->adr_or_data = (uint16_t)((payload >> 8U) & 0xFFU);
    info->data = (uint16_t)(payload & 0xFFU);
    info->crc = crc;
    return ENDAT_OK;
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
    if (response->rx.transfer_attempted && !response->rx.transaction_complete) {
        return ENDAT_ERR_INCOMPLETE_CMD;
    }

    bool version22 = endat_is_position_22(packet->cmd.command);
    uint16_t tx_bits, rx_bits;
    endat_status_e layout = endat_command_lengths(packet->cmd.command, &tx_bits, &rx_bits);
    if (layout != ENDAT_OK) return layout;
    if (response->command != packet->cmd.command) {
        return ENDAT_ERR_INVALID_ARGUMENT;
    }
    if (response->rx.response_nbits != rx_bits) {
        return ENDAT_ERR_INVALID_LENGTH;
    }

    uint64_t frame = response->rx.response;
    if (((frame >> (response->rx.response_nbits - 1U)) & 1U) == 0U) {
        return ENDAT_ERR_INVALID_START_BIT;
    }
    /* The start bit marks framing. The CRC protects only the reply payload. */
    uint16_t payload_bits = (uint16_t)(rx_bits - START_BITS - ENDAT_CRC_BITS);
    uint16_t crc = (uint16_t)(frame & CRC_MASK);
    uint64_t payload = (frame >> ENDAT_CRC_BITS) & ((UINT64_C(1) << payload_bits) - 1U);
    uint16_t calculated_crc;
    if (endat_calculate_crc(payload, payload_bits, &calculated_crc) != ENDAT_CRC_OK) {
        return ENDAT_ERR_INVALID_LENGTH;
    }
    if (crc != calculated_crc) {
        return ENDAT_ERR_CRC_MISMATCH;
    }

    if (version22) {
        if (response->rx.add_info1_expected != response->rx.add_info1_present ||
            response->rx.add_info2_expected != response->rx.add_info2_present ||
            (!response->rx.add_info1_present && response->rx.add_info1_nbits != 0U) ||
            (!response->rx.add_info2_present && response->rx.add_info2_nbits != 0U)) {
            return ENDAT_ERR_AI_LENGTH;
        }
        endat_add_info_t ai1 = {0}, ai2 = {0};
        endat_status_e status;
        if (response->rx.add_info2_present) {
            status = parse_ai(response->rx.add_info2, response->rx.add_info2_nbits,
                              &ai2, ENDAT_ERR_AI2_CRC_MISMATCH);
            if (status != ENDAT_OK) {
                return status;
            }
            if (ai2.info < 0x10U) {
                return ENDAT_ERR_PHASE;
            }
        }
        if (response->rx.add_info1_present) {
            status = parse_ai(response->rx.add_info1, response->rx.add_info1_nbits,
                              &ai1, ENDAT_ERR_AI1_CRC_MISMATCH);
            if (status != ENDAT_OK) {
                return status;
            }
            if (ai1.info >= 0x10U) {
                return ENDAT_ERR_PHASE;
            }
        }
        packet->add_info1 = ai1;
        packet->add_info2 = ai2;
        packet->add_info1_present = response->rx.add_info1_present;
        packet->add_info2_present = response->rx.add_info2_present;
    }
    if (version22 || packet->cmd.command == ENDAT_CMD_TX_POSITION) {
        parse_position(packet, payload, crc, version22);
        return ENDAT_OK;
    }
    return parse_parameter(packet, payload, crc);
}
