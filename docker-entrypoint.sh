#!/bin/sh
set -eu

# Seed default Christmas profile and config.json on first installation
# (only when the persistent config file does not exist).
# Uses atomic staging so an interrupted first initialization recovers cleanly
# without overwriting pre-existing user assets or skipping required seeding.
seed_first_run_defaults() {
  _defaults_dir="$1"
  _config_path="$2"
  _profiles_dir="$3"
  _puid="${4:-}"
  _pgid="${5:-}"

  if [ -f "$_config_path" ]; then
    return 0
  fi

  _src_christmas="${_defaults_dir}/profiles/christmas"
  _dst_christmas="${_profiles_dir}/christmas"
  if [ -d "$_src_christmas" ]; then
    for _stale in "${_profiles_dir}"/.christmas.tmp.*; do
      if [ -e "$_stale" ] || [ -L "$_stale" ]; then
        rm -rf "$_stale"
      fi
    done

    if [ -e "$_dst_christmas" ] || [ -L "$_dst_christmas" ]; then
      echo "[INFO] Existing profile '${_dst_christmas}' detected, preserving user files"
    else
      _tmp_christmas="${_profiles_dir}/.christmas.tmp.$$"
      echo "[INFO] Seeding default Christmas profile into ${_dst_christmas}"
      if ! cp -R "$_src_christmas" "$_tmp_christmas"; then
        rm -rf "$_tmp_christmas"
        echo "[ERROR] Failed to seed default Christmas profile" >&2
        return 1
      fi
      if [ -n "$_puid" ] && [ -n "$_pgid" ]; then
        chown -R "$_puid:$_pgid" "$_tmp_christmas" || true
      fi
      if ! mv "$_tmp_christmas" "$_dst_christmas"; then
        rm -rf "$_tmp_christmas"
        echo "[ERROR] Failed to finalize default Christmas profile" >&2
        return 1
      fi
    fi
  fi

  _config_dir=$(dirname "$_config_path")
  for _stale_cfg in "${_config_dir}"/.config.json.tmp.*; do
    if [ -e "$_stale_cfg" ] || [ -L "$_stale_cfg" ]; then
      rm -f "$_stale_cfg"
    fi
  done

  _tmp_cfg="${_config_dir}/.config.json.tmp.$$"
  echo "[INFO] No config.json found, copying default"
  if ! cp "${_defaults_dir}/config.json" "$_tmp_cfg"; then
    rm -f "$_tmp_cfg"
    echo "[ERROR] Failed to copy default config.json" >&2
    return 1
  fi
  if [ -n "$_puid" ] && [ -n "$_pgid" ]; then
    chown "$_puid:$_pgid" "$_tmp_cfg" || true
  fi
  if ! mv "$_tmp_cfg" "$_config_path"; then
    rm -f "$_tmp_cfg"
    echo "[ERROR] Failed to install default config.json" >&2
    return 1
  fi
}

if [ "${DOORBELL_ENTRYPOINT_LIB_ONLY:-0}" = "1" ]; then
  return 0 2>/dev/null || exit 0
fi

PUID="${PUID:-10001}"
PGID="${PGID:-10001}"

APP_USER="appuser"
APP_GROUP="appgroup"

# Create group/user if needed
if ! getent group "$APP_GROUP" >/dev/null 2>&1; then
  addgroup --gid "$PGID" "$APP_GROUP" >/dev/null 2>&1 || true
fi

if ! id "$APP_USER" >/dev/null 2>&1; then
  adduser --disabled-password --gecos "" --uid "$PUID" --gid "$PGID" "$APP_USER" >/dev/null 2>&1 || true
fi

CONFIG_PATH="${DOORBELL_CONFIG_PATH:-/config/config.json}"
CONFIG_DIR=$(dirname "$CONFIG_PATH")
PROFILES_DIR="${DOORBELL_PROFILES_DIR:-/profiles}"
DEFAULTS_DIR="${DOORBELL_DEFAULTS_DIR:-/defaults}"

# Ensure dirs exist
mkdir -p "$CONFIG_DIR" "$PROFILES_DIR" /tmp/doorbell-mqtt-unifi

# Fix ownership (only on dirs we expect to be writable)
chown -R "$PUID:$PGID" "$CONFIG_DIR" "$PROFILES_DIR" /tmp/doorbell-mqtt-unifi || true

seed_first_run_defaults "$DEFAULTS_DIR" "$CONFIG_PATH" "$PROFILES_DIR" "$PUID" "$PGID"

# Drop privileges and exec
exec gosu "$PUID:$PGID" /app/doorbell-mqtt-unifi
