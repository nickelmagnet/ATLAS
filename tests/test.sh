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

    run "" add "Mehnat" -c acad -t dl -s 1 --end "2030-05-10" -T 4
    run "" add "Pord" -c proj -t fixed -s 2 --start "2030-05-05 10:00" --end "2030-05-05 11:00"
    run "" add "Gim" -c life -t chill -s 4 -T 1.5
    run "" list
    run "" next -n 2
    run "" add "Deadline" -c life -t dl --end "2016-01-01"
    run "" add "Slurp" -c proj -t fixed --start "2016-01-01 10:00" --end "2030-01-01 11:00"
    run "" add "Bad" -c proj -t fixed --start "2030-05-05 12:00" --end "2030-05-05 11:00"
    run "" add "Chillllll potato" -c life -t chill --end "2030-05-05"
    run "" add "Blast boiii" -c gaming -t chill
    run "" work 1 1.5
    run "n" work 1 2.5
    run "" list
    run "" edit 1 --title "OS Lab Final" -s 2
    run "" edit 2 -t chill
    run "" edit 2
    run "" list
    run "" done 1
    run "" list pending
    run "" list done
    run "" list all
    run "" delete 2
    run "" done 999
    run "" delete 999
)
