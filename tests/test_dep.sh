#!/usr/bin/env bash

(
    cd bin || exit 1
    rm -f atlas.db

    run() {
        local input="$1"
        shift
        printf "\n>>> atlas %s\n" "$*"
        if [[ -n "$input" ]]; then
            printf "%b\n" "$input" | ./atlas.exe "$@"
        else
            ./atlas.exe "$@" < /dev/null
        fi
    }

    run "" add "Install toolchain" -c proj -t chill -s 5
    run "" add "Write parser" -c proj -t chill -s 4
    run "" add "Ship v0.3 release" -c proj -t dl -s 1 --end "2030-05-01" -T 3
    run "" list

    run "" dep add 2 1
    run "" dep add 3 2
    run "" list
    run "" next

    run "" dep add 1 1
    run "" dep add 1 3
    run "" dep add 2 1
    run "" dep add 999 1

    run "" done 1
    run "" list
    run "" next

    run "" done 2
    run "" next

    run "" add "Dummy prereq" -c life -t chill -s 5
    run "" add "Dummy blocked" -c life -t dl -s 1 --end "2030-05-01"
    run "" dep add 5 4
    run "" list

    run "" dep rm 5 4
    run "" list

    run "" dep add 5 4
    run "" delete 4
    run "" list
    run "" dep rm 5 4
)
