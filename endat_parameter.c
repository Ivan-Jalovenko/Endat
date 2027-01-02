#include "endat_parameter.h"
#include "endat_io.h"

#include <stddef.h>

#define ENDAT_ACK_REPLY_LIMIT 16U

static endat_pending_parameter_t pending = {.status = ENDAT_ERR_INCOMPLETE_CMD};

endat_pending_parameter_t endat_parameter_result(void) { return pending; }

void endat_parameter_reset(void)
{
    pending = (endat_pending_parameter_t){.status = ENDAT_ERR_INCOMPLETE_CMD};
}

static endat_status_e spend_reply(void)
{
    if (--pending.replies_left == 0U) {
        pending.status = ENDAT_ERR_ACK_MISSING;
        return pending.status;
    }
    return ENDAT_OK;
}

static endat_status_e observe_ack(const endat_packet_t *reply, uint16_t range)
{
    const endat_add_info_t *ai = &reply->add_info1;
    bool busy = (reply->add_info1_present && ai->busy) ||
                (reply->add_info2_present && reply->add_info2.busy);
    if (!busy && reply->add_info1_present && (ai->info == 5U || ai->info == 6U)) {
        bool msb = ai->info == 6U;
        unsigned int shift = msb ? 8U : 0U;
        bool write = pending.command == ENDAT_CMD_TX_POSITION_RX_PARAMETERS;
        bool duplicate = msb ? pending.msb_received : pending.lsb_received;
        uint16_t expected = write ? pending.expected_value : pending.received_value;
        if (range != pending.range || ai->adr_or_data != pending.address ||
            ((write || duplicate) && ai->data != ((expected >> shift) & 0xFFU))) {
            pending.status = ENDAT_ERR_ACK_MISMATCH;
            return pending.status;
        }
        pending.received_value |= (uint16_t)((uint16_t)ai->data << shift);
        if (msb) pending.msb_received = true;
        else pending.lsb_received = true;
        if (pending.lsb_received && pending.msb_received) {
            pending.status = ENDAT_OK;
            return ENDAT_OK;
        }
    }
    return spend_reply();
}

endat_status_e endat_parameter_transfer(endat_transport_t *transport)
{
    if (transport == NULL) return ENDAT_ERR_NULL_PTR;
    endat_cmd_e command = transport->command;
    bool awaiting_ack = pending.status == ENDAT_ERR_ACK_PENDING;
    bool changes_range = command == ENDAT_CMD_SELECT_MEMORY ||
        (command == ENDAT_CMD_TX_POSITION_SELECT_MEMORY &&
         endat_mrs_channel(transport->intended_request.mrs_or_adr) == 0);
    if (awaiting_ack && (changes_range || endat_is_parameter_22(command) ||
        command == ENDAT_CMD_RX_PARAMETERS || command == ENDAT_CMD_TX_PARAMETERS)) {
        transport->rx = (endat_rx_t){.transfer_attempted = true};
        endat_io_reset_exchange_clock();
        return ENDAT_ERR_ACK_PENDING;
    }

    endat_status_e status = endat_transfer(transport);
    endat_transport_state_t state = endat_transport_state();
    if (status != ENDAT_OK) {
        if (awaiting_ack && state.needs_restart) pending.status = ENDAT_ERR_INCOMPLETE_CMD;
        if (awaiting_ack && command == ENDAT_CMD_TX_POSITION_WITH_INFO &&
            (status == ENDAT_ERR_CRC_MISMATCH || status == ENDAT_ERR_AI1_CRC_MISMATCH ||
             status == ENDAT_ERR_AI2_CRC_MISMATCH) && !state.needs_restart) (void)spend_reply();
        return status;
    }

    if (endat_is_parameter_22(command)) {
        /* The reply arrived before this request's supplement. Its AI cannot
         * acknowledge the new operation. Start tracking with the next reply.
         */
        pending = (endat_pending_parameter_t){
            .status = ENDAT_ERR_ACK_PENDING, .command = command, .range = state.range,
            .address = transport->intended_request.mrs_or_adr,
            .expected_value = transport->intended_request.param, .replies_left = ENDAT_ACK_REPLY_LIMIT
        };
    } else if (awaiting_ack && endat_is_position_22(command)) {
        endat_packet_t reply = {.cmd = transport->intended_request};
        status = endat_unpack(&reply, transport);
        if (status == ENDAT_OK) status = observe_ack(&reply, state.range);
    }
    return status;
}
