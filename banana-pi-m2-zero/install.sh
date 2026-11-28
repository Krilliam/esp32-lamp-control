#!/bin/bash
# Installazione su Banana Pi BPI-M2 Zero (Armbian). Opzioni aggiuntive: vedi linux/scripts/install.sh
#   sudo ./banana-pi-m2-zero/install.sh            solo hub (pagina, API, Alexa)
#   sudo ./banana-pi-m2-zero/install.sh --matter   + bridge Matter per Google Home / Nest
cd "$(dirname "$0")/.." && exec ./linux/scripts/install.sh --board banana-pi-m2-zero --iface wlan0 "$@"
