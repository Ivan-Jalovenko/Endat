#include "endat_transport.h"
#include "endat_io.h"

#include <stddef.h>

typedef struct {
    uint16_t tx_bits, rx_bits, supplement_bits;
    bool ai1_expected, ai2_expected;
} endat_transfer_plan_t;

static endat_ai_config_t active_ai;
static endat_transport_state_t state;

void endat_transport_reset(void)
{
    active_ai = (endat_ai_config_t){0};
    state = (endat_transport_state_t){0};
}

endat_ai_config_t endat_transport_ai_config(void) { return active_ai; }

endat_transport_state_t endat_transport_state(void)
{
    endat_transport_state_t current = state;
    current.busy_current &= active_ai.add_info1_enabled || active_ai.add_info2_enabled;
    return current;
}

static endat_status_e determine_transfer_plan(const endat_transport_t *request,
                                              endat_transfer_plan_t *plan)
{
    endat_cmd_e command = request->command;
    endat_status_e status = endat_command_lengths(command, &plan->tx_bits, &plan->rx_bits);
    if (status != ENDAT_OK) return status;

    plan->supplement_bits = endat_supplement_nbits(command);
    plan->ai1_expected = endat_is_position_22(command) && active_ai.add_info1_enabled;
    plan->ai2_expected = endat_is_position_22(command) && active_ai.add_info2_enabled;

    if (request->tx_command_nbits != plan->tx_bits || request->rx_expected_nbits != plan->rx_bits)
        return ENDAT_ERR_INVALID_LENGTH;
    if (request->tx_supplement_nbits != plan->supplement_bits)
        return ENDAT_ERR_INVALID_SUPPLEMENT;

    /* Only the fixed, verified widths are used for shifts or capture. */
    endat_device_frame_t original = request->intended_request;
    unsigned int payload_bits = plan->tx_bits - ENDAT_COMMAND_BITS;
    if (original.command != command || (request->tx_command >> payload_bits) != (uint32_t)command)
        return ENDAT_ERR_INVALID_ARGUMENT;
    if (payload_bits != 0U &&
        (((request->tx_command >> ENDAT_PARAMETER_BITS) & 0xFFU) != original.mrs_or_adr ||
         (uint16_t)request->tx_command != (command == ENDAT_CMD_RX_PARAMETERS ? original.param : 0U)))
        return ENDAT_ERR_INVALID_ARGUMENT;

    uint32_t supplement = request->tx_supplement;
    if (plan->supplement_bits == 0U)
        return supplement == 0U ? ENDAT_OK : ENDAT_ERR_INVALID_SUPPLEMENT;

    bool write = command == ENDAT_CMD_TX_POSITION_RX_PARAMETERS;
    if ((supplement >> (plan->supplement_bits - 1U)) != 1U ||
        ((supplement >> (write ? ENDAT_PARAMETER_BITS : 0U)) & 0xFFU) != original.mrs_or_adr ||
        (write && (uint16_t)supplement != original.param))
        return ENDAT_ERR_INVALID_SUPPLEMENT;
    return ENDAT_OK;
}

/* Encoder releases on the first clock, master enables on the second. */
static endat_status_e handoff_to_master(endat_io_phase_e first_phase)
{
    endat_status_e status = endat_io_set_tx_enable(false, first_phase);
    if (status == ENDAT_OK) status = endat_io_clock_pulse();
    if (status == ENDAT_OK) status = endat_io_set_tx_enable(true, ENDAT_IO_TURNAROUND);
    if (status == ENDAT_OK) status = endat_io_clock_pulse();
    return status;
}

static endat_status_e wait_for_start_bit(endat_rx_t *rx)
{
    endat_status_e status = endat_io_set_tx_enable(false, ENDAT_IO_START);
    for (unsigned int i = 0U; i < ENDAT_MAX_START_CLOCKS && status == ENDAT_OK; ++i) {
        endat_io_sample_e sample;
        status = endat_io_clock_and_sample_line(&sample);
        if (status != ENDAT_OK) return status;
        /* DATA is low during calculation. Only a driven high starts capture. */
        if (sample == ENDAT_IO_DATA_HIGH) {
            rx->response = 1U;
            rx->response_nbits = 1U;
            return ENDAT_OK;
        }
        ++rx->start_wait_clocks;
    }
    return status == ENDAT_OK ? ENDAT_ERR_START_TIMEOUT : status;
}

static endat_status_e transmit_bits(uint32_t field, uint16_t width, endat_io_phase_e phase)
{
    endat_status_e status = endat_io_set_tx_enable(true, phase);
    for (unsigned int i = width; i > 0U && status == ENDAT_OK; --i) {
        endat_io_write_bit(((field >> (i - 1U)) & 1U) != 0U);
        status = endat_io_clock_pulse();
    }
    return status;
}

static endat_status_e receive_bits(uint64_t *field, uint16_t *captured, uint16_t width,
                                   endat_io_phase_e phase)
{
    endat_status_e status = endat_io_set_tx_enable(false, phase);
    while (*captured < width && status == ENDAT_OK) {
        bool bit;
        status = endat_io_clock_and_read_bit(&bit);
        if (status == ENDAT_OK) {
            *field = (*field << 1U) | (bit ? 1U : 0U);
            ++*captured;
        }
    }
    return status == ENDAT_ERR_INCOMPLETE_CMD ? ENDAT_ERR_INVALID_LENGTH : status;
}

static endat_status_e receive_ai(uint32_t *field, uint16_t *captured, bool *present,
                                 endat_io_phase_e phase)
{
    uint64_t bits = 0U;
    endat_status_e status = receive_bits(&bits, captured, ENDAT_AI_BLOCK_BITS, phase);
    *field = (uint32_t)bits;
    *present = status == ENDAT_OK;
    return status == ENDAT_ERR_INVALID_LENGTH ? ENDAT_ERR_AI_LENGTH : status;
}

static endat_status_e validate_reply(const endat_transport_t *request, bool *busy)
{
    endat_transport_t capture = *request;
    capture.rx.transfer_attempted = false; /* Check the reply before any supplement. */
    endat_packet_t reply = {.cmd = request->intended_request};
    endat_status_e status = endat_unpack(&reply, &capture);
    if (status != ENDAT_OK) return status;

    uint16_t mrs = active_ai.add_info1_mrs;
    const endat_add_info_t *ai1 = &reply.add_info1, *ai2 = &reply.add_info2;
    bool unavailable_ack = (mrs == ENDAT_MRS_AI1_ACK_MEM_CONTENT_LSB ||
                            mrs == ENDAT_MRS_AI1_ACK_MEM_CONTENT_MSB) &&
                           ai1->info == 0U && ai1->adr_or_data == 0U && ai1->data == 0U;
    if ((reply.add_info1_present && ai1->info != (mrs & 0x1FU) && !unavailable_ack) ||
        (reply.add_info2_present && ai2->info != (active_ai.add_info2_mrs & 0x1FU)))
        return ENDAT_ERR_PHASE;

    *busy = (reply.add_info1_present && ai1->busy) || (reply.add_info2_present && ai2->busy);
    if (reply.add_info1_present || reply.add_info2_present) {
        state.busy_observed = state.busy_current = true;
        state.busy = *busy;
    }
    return ENDAT_OK;
}

endat_status_e endat_transfer(endat_transport_t *transport)
{
    if (transport == NULL) return ENDAT_ERR_NULL_PTR;
    transport->rx = (endat_rx_t){.transfer_attempted = true};
    endat_io_reset_exchange_clock();

    endat_transfer_plan_t plan;
    endat_status_e status = determine_transfer_plan(transport, &plan);
    if (status != ENDAT_OK) return status;
    if (state.needs_restart || !endat_io_is_ready()) return ENDAT_ERR_TRANSPORT;

    endat_cmd_e command = transport->command;
    uint16_t mrs = transport->intended_request.mrs_or_adr;
    int channel = command == ENDAT_CMD_TX_POSITION_SELECT_MEMORY ? endat_mrs_channel(mrs) : 0;
    if (channel < 0) return ENDAT_ERR_UNSUPPORTED_MRS;
    bool select_range = command == ENDAT_CMD_SELECT_MEMORY ||
                        (command == ENDAT_CMD_TX_POSITION_SELECT_MEMORY && channel == 0);
    bool memory_access = select_range || endat_is_parameter_22(command) ||
                         command == ENDAT_CMD_RX_PARAMETERS || command == ENDAT_CMD_TX_PARAMETERS;
    /* AI selection and position polling remain available to refresh BUSY. */
    if (state.busy && memory_access) return ENDAT_ERR_BUSY;

    endat_rx_t *rx = &transport->rx;
    rx->add_info1_expected = plan.ai1_expected;
    rx->add_info2_expected = plan.ai2_expected;
    state.busy_current = false;
    endat_io_begin_exchange(select_range && command == ENDAT_CMD_TX_POSITION_SELECT_MEMORY);

    status = handoff_to_master(ENDAT_IO_INITIAL);
    rx->initial_clocks = endat_io_clock_count();
    if (status != ENDAT_OK) goto failed;

    unsigned int before = endat_io_clock_count();
    status = transmit_bits(transport->tx_command, plan.tx_bits, ENDAT_IO_COMMAND);
    rx->command_bits_sent = endat_io_clock_count() - before;
    if (status != ENDAT_OK) goto failed;

    /* For 2.1 parameter commands, release DATA only after the address and value. */
    before = endat_io_clock_count();
    status = endat_io_set_tx_enable(false, ENDAT_IO_TURNAROUND);
    if (status == ENDAT_OK) status = endat_io_clock_pulse(); /* Master releases. */
    if (status == ENDAT_OK) status = endat_io_clock_pulse(); /* Encoder enables. */
    rx->turnaround_clocks = endat_io_clock_count() - before;
    if (status != ENDAT_OK) goto failed;

    status = wait_for_start_bit(rx);
    if (status != ENDAT_OK) goto failed;

    bool position_reply = command == ENDAT_CMD_TX_POSITION || endat_is_position_22(command);
    status = receive_bits(&rx->response, &rx->response_nbits, plan.rx_bits,
                          position_reply ? ENDAT_IO_POSITION : ENDAT_IO_PARAMETER);
    if (status != ENDAT_OK) goto failed;
    if (plan.ai2_expected) {
        status = receive_ai(&rx->add_info2, &rx->add_info2_nbits, &rx->add_info2_present, ENDAT_IO_AI2);
        if (status != ENDAT_OK) goto failed;
    }
    if (plan.ai1_expected) {
        status = receive_ai(&rx->add_info1, &rx->add_info1_nbits, &rx->add_info1_present, ENDAT_IO_AI1);
        if (status != ENDAT_OK) goto failed;
    }

    bool busy;
    status = validate_reply(transport, &busy);
    if (status != ENDAT_OK) {
        bool crc_error = status == ENDAT_ERR_CRC_MISMATCH || status == ENDAT_ERR_AI1_CRC_MISMATCH ||
                         status == ENDAT_ERR_AI2_CRC_MISMATCH;
        if (position_reply && plan.supplement_bits == 0U && crc_error && endat_io_finish_exchange() == ENDAT_OK)
            return status;
        goto failed;
    }
    if (memory_access && busy) {
        status = endat_io_finish_exchange();
        if (status == ENDAT_OK) return ENDAT_ERR_BUSY;
        goto failed;
    }
    if (plan.supplement_bits != 0U) {
        /* Return DATA ownership to the master after the main reply and AI. */
        before = endat_io_clock_count();
        status = handoff_to_master(ENDAT_IO_TURNAROUND);
        rx->turnaround_clocks += endat_io_clock_count() - before;
        if (status != ENDAT_OK) goto failed;

        before = endat_io_clock_count();
        status = transmit_bits(transport->tx_supplement, plan.supplement_bits, ENDAT_IO_SUPPLEMENT);
        rx->supplement_bits_sent = endat_io_clock_count() - before;
        if (status != ENDAT_OK) goto failed;
        status = endat_io_set_tx_enable(false, ENDAT_IO_TURNAROUND);
        if (status != ENDAT_OK) goto failed;
    }
    status = endat_io_finish_exchange();
    if (status != ENDAT_OK) goto failed;

    /* A selection affects subsequent replies, after its exchange finishes. */
    if (select_range) state.range = mrs;
    if (channel != 0) endat_apply_ai_selection(&active_ai, mrs, channel);
    rx->transaction_complete = true;
    return ENDAT_OK;

failed:
    rx->other_clocks = endat_io_clock_count() -
        (rx->initial_clocks + rx->turnaround_clocks + rx->start_wait_clocks +
         rx->command_bits_sent + rx->response_nbits + rx->add_info1_nbits +
         rx->add_info2_nbits + rx->supplement_bits_sent);
    state.needs_restart = true;
    return status;
}
