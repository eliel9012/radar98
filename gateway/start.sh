#!/bin/sh
# Sobe o gateway do Radar 98 se ainda não estiver rodando (para o crontab: @reboot e a cada 5 min).
DIR=$(dirname "$(readlink -f "$0")")
exec /usr/bin/flock -n "$DIR/.lock" /usr/bin/python3 -I "$DIR/radar98.py" >>"$DIR/radar98.log" 2>&1
