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

    run "" add "Gym" -c life -t fixed -s 2 --start "2030-05-05 06:00" --end "2030-05-05 06:45" -e 1w -p 10101
    run "" add "Weekly Review" -c acad -t dl -s 1 --end "2030-05-10 22:00" -T 2 -e 1w
    run "" add "Truncate Test" -c proj -t dl -s 3 --end "2030-05-08 20:00" -e 3d -p 101111
    run "" list
    run "" next -n 3

    run "" add "Bad Chill" -c life -t chill -e 2d
    run "" add "No End" -c life -t dl -e 2d
    run "" add "No Every" -c life -t dl --end "2030-05-10" -p 101
    run "" add "Dead Mask" -c life -t dl --end "2030-05-10" -e 3d -p 0001
    run "" add "Bad Unit" -c life -t dl --end "2030-05-10" -e 2y

    run "" edit 1 -e 4d
    run "" list
    run "" edit 1 --no-repeat -e 2d
    run "" edit 1 --no-repeat
    run "" edit 2 --end "2030-05-11 22:00"
    run "" edit 3 -p 110
    run "" list

    run "" add "Fast Cycle" -c acad -t dl -s 1 --end "2026-12-16 18:00" -T 2 -e 4d -p 1010
    run "" add "Blocked Task" -c acad -t dl -s 2 --end "2030-05-20"
    run "" dep add 5 4
    run "" work 4 1.5
    run "" done 4
    run "" list all

    if command -v sqlite3 >/dev/null 2>&1; then
        printf "\n>>> [sqlite3] backdating #4 end_time by 2 days to trigger sync_recurring\n"
        sqlite3 atlas.db "UPDATE tasks SET end_time = end_time - 172800 WHERE id = 4;"
        run "" list
        run "" next -n 3
    else
        printf "\n>>> [skip] sqlite3 not in PATH; backdate #4 end_time manually to test roll-forward\n"
    fi

    run "" delete 4
    run "" list
)
