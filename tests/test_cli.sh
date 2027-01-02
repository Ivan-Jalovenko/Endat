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
        while [ "$i" -lt 52 ]; do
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
Total logical clocks: 113
Confirmed value: 0x4321 (17185)
AI1: DIAGNOSIS (0x41)
AI2: ACCELERATION (0x52)
Encoder session: ACTIVE
Trace: OFF
Manual stepping: OFF
END_EXPECTED

[ "$(printf '%s\n' "$output" | grep -c 'CLK   MASTER_TX ENCODER_TX DATA PHASE')" -eq 1 ]
[ "$(printf '%s\n' "$output" | grep -o 'Press Enter for the next clock' | wc -l)" -eq 52 ]
[ "$(printf '%s\n' "$output" | grep -c 'Confirmed value: 0x4321')" -eq 3 ]
printf 'position\n' | ./endat_sim >/dev/null
printf 'quit\n' | ./endat_sim >/dev/null
# Verify three-state DATA and driver ownership in the opening and turnaround.
trace=$(printf '000111\nexit\n' | ./endat_sim --trace --response-delay 5)
actual=$(printf '%s\n' "$trace" | awk '/^[0-9][0-9][0-9] / && $1 <= 17 {print $1, $2, $3, $4, $5}')
expected=$(cat <<'END_TRACE'
001 0 0 Z INITIAL
002 1 0 - TURNAROUND
003 1 0 0 COMMAND
004 1 0 0 COMMAND
005 1 0 0 COMMAND
006 1 0 1 COMMAND
007 1 0 1 COMMAND
008 1 0 1 COMMAND
009 0 0 Z TURNAROUND
010 0 1 - TURNAROUND
011 0 1 0 START
012 0 1 0 START
013 0 1 0 START
014 0 1 0 START
015 0 1 0 START
016 0 1 1 START
017 0 1 0 POSITION
END_TRACE
)
[ "$actual" = "$expected" ]
printf '%s\n' "$trace" | grep -qF 'Total logical clocks: 57'

trace=$(printf 'select22 0x41\nselect22 0x52\ntrace on\nselect22 0xA1\nexit\n' | ./endat_sim)
printf '%s\n' "$trace" | awk '
    $1 == "053" && $2 == 0 && $3 == 1 && $5 == "POSITION" { endpos=1 }
    $1 == "054" && $2 == 0 && $3 == 1 && $4 == 0 && $5 == "AI2" { ai2=1 }
    $1 == "084" && $2 == 0 && $3 == 1 && $4 == 0 && $5 == "AI1" { ai1=1 }
    $1 == "114" && $2 == 0 && $3 == 0 && $4 == "Z" && $5 == "TURNAROUND" { released=1 }
    $1 == "115" && $2 == 1 && $3 == 0 && $5 == "TURNAROUND" { master=1 }
    $1 == "116" && $2 == 1 && $3 == 0 && $4 == 1 && $5 == "SUPPLEMENT" { supp=1 }
    END { exit !(endpos && ai2 && ai1 && released && master && supp) }
'
if output=$(printf 'position\nexit\n' | ./endat_sim --no-start); then
    echo 'Missing start unexpectedly succeeded' >&2
    exit 1
fi
printf '%s\n' "$output" | grep -qF 'Transaction status: ENDAT_ERR_START_TIMEOUT'
printf 'Redirected CLI integration tests passed.\n'
