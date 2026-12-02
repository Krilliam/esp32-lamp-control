#!/bin/bash
# Rimuove servizi e programma. La configurazione (/var/lib/lamp-hub*) resta, a meno di --purge.
set -e
[ "$(id -u)" = 0 ] || { echo "Esegui con sudo"; exit 1; }
systemctl disable --now lamp-hub-matter.service 2>/dev/null || true
systemctl disable --now lamp-hub.service 2>/dev/null || true
rm -f /etc/systemd/system/lamp-hub.service /etc/systemd/system/lamp-hub-matter.service
systemctl daemon-reload
rm -rf /opt/lamp-hub
rm -f /etc/NetworkManager/conf.d/lamp-hub-wifi-powersave.conf
[ "${1:-}" = "--purge" ] && rm -rf /var/lib/lamp-hub /var/lib/lamp-hub-matter
echo "Rimosso. Per riattivare il Bluetooth di sistema: sudo systemctl enable --now bluetooth"
