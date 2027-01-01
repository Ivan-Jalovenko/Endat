#!/bin/sh
set -eu

output=$(
    {
        printf '%0130d\n' 0
        cat <<'END_COMMANDS'
write 0x100 1
select22 0x42
001110
001110 0b10100001
011100 0x96 0xABCD
read 150
select22 0x41
select22 0x52
111000
write22 150 0x4321
read22 0x96
pending
status
trace on
position
trace off
step on
position
END_COMMANDS
        i=0
        while [ "$i" -lt 48 ]; do
            printf '\n'
            i=$((i + 1))
        done
        printf 'step off\nposition\nstatus\nexit\n'
    } | ./endat_sim
)

while IFS= read -r expected; do
    if ! printf '%s\n' "$output" | grep -qF "$expected"; then
        printf 'Missing CLI output: %s\n' "$expected" >&2
        exit 1
    fi
done <<'END_EXPECTED'
Input line is too long
MRS or address must be between
ENDAT_ERR_UNSUPPORTED_MRS
Selected MRS: 0xA1
Usage: select <mrs>
Master -> encoder command (30 bits): 001110101000010000000000000000
Encoder -> master reply (30 bits): 110100001000000000000000011100
Master -> encoder command (6 bits): 000111
Master -> encoder supplement (9 bits): 101000001
Encoder -> master AI2 (30 bits):
Encoder -> master AI1 (30 bits):
Received value: 0xABCD (43981)
Logical clocks: 109
Confirmed value: 0x4321 (17185)
AI1: DIAGNOSIS (0x41)
AI2: ACCELERATION (0x52)
Encoder session: ACTIVE
Trace: OFF
Manual stepping: OFF
END_EXPECTED

[ "$(printf '%s\n' "$output" | grep -c 'CLOCK   TRANSMITTER')" -eq 1 ]
[ "$(printf '%s\n' "$output" | grep -o 'Press Enter for the next clock' | wc -l)" -eq 48 ]
[ "$(printf '%s\n' "$output" | grep -c 'Confirmed value: 0x4321')" -eq 3 ]
printf 'position\n' | ./endat_sim >/dev/null
printf 'quit\n' | ./endat_sim >/dev/null
printf 'Redirected CLI integration tests passed.\n'
