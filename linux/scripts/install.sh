#!/bin/bash
# Installazione dell'hub lampade su Linux (Armbian / Raspberry Pi OS / Debian).
# Di norma non si lancia direttamente: usa ../../banana-pi-m2-zero/install.sh o ../../raspberry-pi-zero-2w/install.sh
#
# Opzioni:
#   --board NOME        nome della scheda (mostrato nella pagina)
#   --iface IF          interfaccia di rete (default wlan0)
#   --hci N             controller Bluetooth hciN (default 0)
#   --port P            porta HTTP (default 80: necessaria per Alexa)
#   --hostname NOME     imposta il nome host (default: lampade -> http://lampade.local)
#   --no-hostname       non cambiare il nome host
#   --matter            installa anche il bridge Matter (Google Home / Nest)
#   --keep-bluetoothd   non disattivare bluetoothd (sconsigliato: l'hub ha bisogno del controller in esclusiva)
set -euo pipefail

BOARD=linux; IFACE=wlan0; HCI=0; PORT=80; HOST=lampade; MATTER=0; KEEP_BTD=0
while [ $# -gt 0 ]; do
  case "$1" in
    --board) BOARD="$2"; shift 2;;
    --iface) IFACE="$2"; shift 2;;
    --hci) HCI="$2"; shift 2;;
    --port) PORT="$2"; shift 2;;
    --hostname) HOST="$2"; shift 2;;
    --no-hostname) HOST=""; shift;;
    --matter) MATTER=1; shift;;
    --keep-bluetoothd) KEEP_BTD=1; shift;;
    *) echo "opzione sconosciuta: $1"; exit 2;;
  esac
done

[ "$(id -u)" = 0 ] || { echo "Esegui con sudo"; exit 1; }
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
say() { echo -e "\n\033[1;34m==> $*\033[0m"; }

say "Pacchetti necessari"
apt-get update -q
apt-get install -y -q build-essential cmake git pkg-config libcjson-dev avahi-daemon wireless-tools curl xz-utils

say "Controllo del Bluetooth"
if [ ! -e "/sys/class/bluetooth/hci$HCI" ]; then
  echo "ATTENZIONE: hci$HCI non trovato. Controlla il README della scheda (firmware/servizio del Bluetooth)."
  echo "            L'installazione continua: la pagina funzionerà, ma senza scansione/trasmissione."
else
  echo "hci$HCI presente."
fi

# Compilare cpp-httplib con 512 MB di RAM può esaurire la memoria: swap temporaneo se serve
MEM_KB=$(awk '/MemTotal/{m=$2} /SwapTotal/{s=$2} END{print m+s}' /proc/meminfo)
TMP_SWAP=""
if [ "$MEM_KB" -lt 1400000 ]; then
  say "Memoria scarsa ($((MEM_KB/1024)) MB tra RAM e swap): swap temporaneo da 1 GB per la compilazione"
  TMP_SWAP=/var/tmp/lamp-hub-build.swap
  fallocate -l 1G "$TMP_SWAP" 2>/dev/null || dd if=/dev/zero of="$TMP_SWAP" bs=1M count=1024 status=none
  chmod 600 "$TMP_SWAP"; mkswap -q "$TMP_SWAP"; swapon "$TMP_SWAP"
fi
cleanup() { if [ -n "$TMP_SWAP" ]; then swapoff "$TMP_SWAP" 2>/dev/null || true; rm -f "$TMP_SWAP"; fi; }
trap cleanup EXIT

say "Compilazione (sulle schede da 512 MB richiede 10-20 minuti)"
cmake -S "$REPO/linux" -B "$REPO/linux/build" -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build "$REPO/linux/build" -j 1

say "Installazione in /opt/lamp-hub"
systemctl stop lamp-hub 2>/dev/null || true
install -d /opt/lamp-hub/bin /opt/lamp-hub/www /var/lib/lamp-hub
install -m 755 "$REPO/linux/build/lamp-hub" /opt/lamp-hub/bin/lamp-hub
rm -rf /opt/lamp-hub/www/*
cp -r "$REPO/data/." /opt/lamp-hub/www/
chmod 700 /var/lib/lamp-hub

if [ "$KEEP_BTD" = 0 ] && systemctl list-unit-files bluetooth.service >/dev/null 2>&1; then
  say "Disattivo bluetoothd (l'hub usa il chip Bluetooth in esclusiva)"
  systemctl disable --now bluetooth.service 2>/dev/null || true
fi

# Il risparmio energetico del Wi-Fi (attivo di serie sul Pi) blocca SSH e pagina per secondi interi,
# ancora di più quando il Bluetooth condivide il chip: lo disattiviamo, ora e ai prossimi avvii.
if [ -d "/sys/class/net/$IFACE/wireless" ]; then
  say "Wi-Fi $IFACE: risparmio energetico disattivato"
  iw dev "$IFACE" set power_save off 2>/dev/null || true
  if [ -d /etc/NetworkManager/conf.d ]; then
    printf '[connection]\nwifi.powersave = 2\n' > /etc/NetworkManager/conf.d/lamp-hub-wifi-powersave.conf
  fi
fi

if [ -n "$HOST" ] && [ "$(hostname)" != "$HOST" ]; then
  say "Nome host -> $HOST (http://$HOST.local)"
  hostnamectl set-hostname "$HOST"
  sed -i "s/^127\.0\.1\.1.*/127.0.1.1\t$HOST/" /etc/hosts || true
  grep -q "127.0.1.1" /etc/hosts || echo -e "127.0.1.1\t$HOST" >> /etc/hosts
  systemctl restart avahi-daemon || true
fi

say "Servizio systemd lamp-hub"
ARGS="--board $BOARD --iface $IFACE --hci $HCI --port $PORT"
sed "s|@ARGS@|$ARGS|" "$REPO/linux/systemd/lamp-hub.service" > /etc/systemd/system/lamp-hub.service
systemctl daemon-reload
systemctl enable --now lamp-hub.service

if [ "$MATTER" = 1 ]; then
  say "Bridge Matter (Node.js + matter.js)"
  NODE=$(command -v node || true)
  NODE_MAJOR=0
  [ -n "$NODE" ] && NODE_MAJOR=$("$NODE" -p 'process.versions.node.split(".")[0]')
  if [ "$NODE_MAJOR" -lt 20 ]; then
    case "$(uname -m)" in
      aarch64) NARCH=arm64;; armv7l) NARCH=armv7l;; x86_64) NARCH=x64;;
      *) echo "Architettura $(uname -m) non supportata da Node.js 22: installa Node >= 20 a mano"; exit 1;;
    esac
    FILE=$(curl -fsSL https://nodejs.org/dist/latest-v22.x/SHASUMS256.txt | awk '{print $2}' | grep "linux-$NARCH.tar.xz$")
    echo "Scarico $FILE"
    curl -fsSL "https://nodejs.org/dist/latest-v22.x/$FILE" -o /tmp/node.tar.xz
    rm -rf /opt/lamp-hub/node && mkdir -p /opt/lamp-hub/node
    tar -xJf /tmp/node.tar.xz -C /opt/lamp-hub/node --strip-components=1
    rm -f /tmp/node.tar.xz
    NODE=/opt/lamp-hub/node/bin/node
  fi
  echo "Node.js: $NODE ($("$NODE" --version))"
  rm -rf /opt/lamp-hub/matter-bridge && mkdir -p /opt/lamp-hub/matter-bridge /var/lib/lamp-hub-matter
  cp "$REPO/linux/matter-bridge/package.json" "$REPO/linux/matter-bridge/bridge.mjs" /opt/lamp-hub/matter-bridge/
  (cd /opt/lamp-hub/matter-bridge && PATH="$(dirname "$NODE"):$PATH" npm install --omit=dev --no-audit --no-fund)
  sed -e "s|@NODE@|$NODE|" -e "s|@PORT@|$PORT|" "$REPO/linux/systemd/lamp-hub-matter.service" > /etc/systemd/system/lamp-hub-matter.service
  systemctl daemon-reload
  systemctl enable lamp-hub-matter.service
  systemctl restart lamp-hub-matter.service
fi

IP=$(hostname -I | awk '{print $1}')
say "Fatto!"
echo "Pagina:  http://${HOST:-$(hostname)}.local$([ "$PORT" = 80 ] || echo ":$PORT")   oppure   http://$IP$([ "$PORT" = 80 ] || echo ":$PORT")"
echo "Log:     journalctl -u lamp-hub -f"
[ "$MATTER" = 1 ] && echo "Matter:  journalctl -u lamp-hub-matter -f   (codice di abbinamento anche nella scheda 'Alexa / Google')"
echo
systemctl --no-pager --lines=8 status lamp-hub.service || true
