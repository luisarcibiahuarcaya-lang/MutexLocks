#!/bin/bash
set -e

echo "=========================================================="
echo "  DESPLIEGUE AUTOMATIZADO - P8 CACHE & SYNC OFFLINE (SO)  "
echo "=========================================================="

# 1. Verificar ejecucion como root
if [ "$EUID" -ne 0 ]; then
  echo "[ERROR] Por favor ejecuta este script con sudo: sudo ./scripts/setup.sh"
  exit 1
fi

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
APP_DIR="/opt/cache_p8"
SERVICE_NAME="cache_p8.service"

echo "[1/5] Instalando dependencias de compilacion (gcc, make, ufw)..."
apt-get update -qq
apt-get install -y -qq gcc make ufw

echo "[2/5] Preparando directorio de instalacion en $APP_DIR..."
mkdir -p "$APP_DIR"
chmod 750 "$APP_DIR"
cp -r "$REPO_DIR"/src/* "$APP_DIR/"

echo "[3/5] Compilando microservicio en C con soporte POSIX Threads (-lpthread)..."
cd "$APP_DIR"
gcc -O2 -Wall -Wextra main.c cache.c journal.c cJSON.c -o cache_server -lpthread
chmod 750 "$APP_DIR/cache_server"

# Crear archivo de journal con permisos POSIX restringidos (640)
touch "$APP_DIR/offline_journal.log"
chmod 640 "$APP_DIR/offline_journal.log"

echo "[4/5] Configurando reglas de Firewall (UFW)..."
ufw allow OpenSSH comment "Administracion remota segura SSH"
ufw allow 3007/tcp comment "G7 AylluPlay Integracion"
ufw allow 3013/tcp comment "G13 ChatMod Wydovibe Integracion"
# El puerto 8080 escucha solo en loopback (127.0.0.1) y no se abre en el firewall
ufw --force enable

echo "[5/5] Instalando y arrancando demonio en systemd..."
cp "$REPO_DIR/systemd/$SERVICE_NAME" "/etc/systemd/system/$SERVICE_NAME"
systemctl daemon-reload
systemctl enable "$SERVICE_NAME"
systemctl restart "$SERVICE_NAME"

echo "=========================================================="
echo "  DESPLIEGUE COMPLETADO CON EXITO"
echo "  Verifica el estado con: sudo systemctl status $SERVICE_NAME"
echo "=========================================================="
