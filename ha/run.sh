#!/bin/sh
# Home Assistant App entrypoint for doorbell-mqtt-unifi.
set -eu

SCRIPT_DIR=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
# shellcheck source=lib/translate_config.sh
. "${SCRIPT_DIR}/lib/translate_config.sh"

ha_prepare_runtime || exit 1

APP_BIN="${HA_APP_BIN:-/app/doorbell-mqtt-unifi}"
if [ ! -x "$APP_BIN" ]; then
    ha_log_error "Application binary '${APP_BIN}' was not found or is not executable."
    exit 1
fi

ha_log_info "Starting doorbell-mqtt-unifi..."
exec "$APP_BIN"
