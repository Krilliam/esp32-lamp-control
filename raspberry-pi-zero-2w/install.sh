#!/bin/bash
# Installazione su Raspberry Pi Zero 2 W (Raspberry Pi OS Lite). Opzioni aggiuntive: vedi linux/scripts/install.sh
#   sudo ./raspberry-pi-zero-2w/install.sh            solo hub (pagina, API, Alexa)
#   sudo ./raspberry-pi-zero-2w/install.sh --matter   + bridge Matter per Google Home / Nest
cd "$(dirname "$0")/.." && exec ./linux/scripts/install.sh --board raspberry-pi-zero-2w --iface wlan0 "$@"
