#!/bin/sh
# Home Assistant App configuration translation and runtime initialization library.
# Sourced by ha/run.sh (and by offline tests). Must remain POSIX sh compatible.

ha_log() {
    _level="$1"
    shift
    printf '%s [%s] ha-wrapper: %s\n' "$(date '+%Y-%m-%d %H:%M:%S')" "$_level" "$*" >&2
}

ha_log_info()  { ha_log "INFO " "$@"; }
ha_log_warn()  { ha_log "WARN " "$@"; }
ha_log_error() { ha_log "ERROR" "$@"; }
ha_log_debug() {
    if [ "${HA_WRAPPER_DEBUG:-0}" = "1" ]; then
        ha_log "DEBUG" "$@"
    fi
}

ha_is_uint_in_range() {
    _val="$1"
    _min="$2"
    _max="$3"
    case "$_val" in
        ''|*[!0-9]*) return 1 ;;
    esac
    if [ "$_val" -lt "$_min" ] || [ "$_val" -gt "$_max" ]; then
        return 1
    fi
    return 0
}

ha_is_bool_str() {
    case "$1" in
        true|false) return 0 ;;
        *) return 1 ;;
    esac
}

ha_trim_spaces() {
    printf '%s' "$1" | sed 's/^[[:space:]]*//; s/[[:space:]]*$//'
}

# Resolve default_assets.directory safely under DOORBELL_PROFILES_DIR when relative.
ha_resolve_default_assets_dir() {
    _raw_dir="$1"
    _profiles_dir="$2"

    if [ -z "$_raw_dir" ]; then
        printf '%s/default-assets' "$_profiles_dir"
        return 0
    fi

    case "$_raw_dir" in
        /*)
            printf '%s' "$_raw_dir"
            return 0
            ;;
        *)
            # Reject any '..' path component in relative directory paths.
            case "/$_raw_dir/" in
                */../*)
                    ha_log_error "Invalid default_assets.directory '${_raw_dir}': relative path cannot contain '..'."
                    return 1
                    ;;
            esac
            _trimmed_rel=$(printf '%s' "$_raw_dir" | sed 's#^/*##; s#/*$##')
            if [ -z "$_trimmed_rel" ] || [ "$_trimmed_rel" = "." ]; then
                printf '%s/default-assets' "$_profiles_dir"
            else
                printf '%s/%s' "$_profiles_dir" "$_trimmed_rel"
            fi
            return 0
            ;;
    esac
}

# Query Home Assistant Supervisor MQTT service discovery API.
# Populates HA_DISCOVERED_MQTT_{HOST,PORT,SSL,USERNAME,PASSWORD}.
ha_discover_supervisor_mqtt() {
    _supervisor_url="${HA_SUPERVISOR_URL:-http://supervisor}"
    _token="${SUPERVISOR_TOKEN:-}"

    if [ -z "$_token" ]; then
        ha_log_error "mqtt_auto_discover is enabled, but SUPERVISOR_TOKEN is not set. Run inside Home Assistant Supervisor or disable mqtt_auto_discover and set mqtt_host manually."
        return 1
    fi

    _resp_file=$(mktemp "${HA_TMP_DIR:-/tmp}/ha-mqtt-service.XXXXXX") || {
        ha_log_error "Failed to create temporary file for Supervisor MQTT discovery."
        return 1
    }
    chmod 0600 "$_resp_file"

    _curl_rc=0
    _http_code=$(curl -sS --max-time 10 \
        -o "$_resp_file" \
        -w '%{http_code}' \
        -H "Authorization: Bearer ${_token}" \
        -H "Accept: application/json" \
        "${_supervisor_url}/services/mqtt" 2>/dev/null) || _curl_rc=$?

    if [ "$_curl_rc" -ne 0 ]; then
        rm -f "$_resp_file"
        ha_log_error "Unable to reach Home Assistant Supervisor MQTT discovery API (curl exit ${_curl_rc}). Verify Supervisor connectivity or disable mqtt_auto_discover and configure mqtt_host manually."
        return 1
    fi

    case "$_http_code" in
        200)
            ;;
        403)
            rm -f "$_resp_file"
            ha_log_error "Home Assistant Supervisor denied access to /services/mqtt (HTTP 403). Verify App permissions or disable mqtt_auto_discover and configure mqtt_host manually."
            return 1
            ;;
        404)
            rm -f "$_resp_file"
            ha_log_error "No MQTT broker service is registered with Home Assistant Supervisor (HTTP 404). Install and start the Mosquitto broker App, or disable mqtt_auto_discover and configure mqtt_host manually."
            return 1
            ;;
        *)
            rm -f "$_resp_file"
            ha_log_error "Home Assistant Supervisor MQTT discovery returned unexpected HTTP ${_http_code}. Check Supervisor logs or configure mqtt_host manually."
            return 1
            ;;
    esac

    if ! jq -e '.result == "ok" and (.data | type == "object")' "$_resp_file" >/dev/null 2>&1; then
        rm -f "$_resp_file"
        ha_log_error "Home Assistant Supervisor returned an invalid MQTT service payload. Check the MQTT broker App or configure mqtt_host manually."
        return 1
    fi

    HA_DISCOVERED_MQTT_HOST=$(jq -r '.data.host // ""' "$_resp_file")
    HA_DISCOVERED_MQTT_PORT=$(jq -r 'if .data.port == null then "1883" else (.data.port | tostring) end' "$_resp_file")
    HA_DISCOVERED_MQTT_SSL=$(jq -r 'if .data.ssl == true then "true" else "false" end' "$_resp_file")
    HA_DISCOVERED_MQTT_USERNAME=$(jq -r '.data.username // ""' "$_resp_file")
    HA_DISCOVERED_MQTT_PASSWORD=$(jq -r '.data.password // ""' "$_resp_file")

    rm -f "$_resp_file"

    if [ -z "$HA_DISCOVERED_MQTT_HOST" ]; then
        ha_log_error "Home Assistant Supervisor MQTT service response did not include a broker host. Check the MQTT broker App or configure mqtt_host manually."
        return 1
    fi

    if ! ha_is_uint_in_range "$HA_DISCOVERED_MQTT_PORT" 1 65535; then
        ha_log_error "Home Assistant Supervisor MQTT service returned an invalid port '${HA_DISCOVERED_MQTT_PORT}'."
        return 1
    fi

    _auth_state="anonymous"
    if [ -n "$HA_DISCOVERED_MQTT_USERNAME" ] || [ -n "$HA_DISCOVERED_MQTT_PASSWORD" ]; then
        _auth_state="authenticated"
    fi
    ha_log_info "Discovered MQTT broker via Home Assistant Supervisor: host='${HA_DISCOVERED_MQTT_HOST}' port=${HA_DISCOVERED_MQTT_PORT} tls=${HA_DISCOVERED_MQTT_SSL} auth=${_auth_state}."
    return 0
}

# Ensure persistent directories exist without touching or overwriting existing user files.
ha_init_storage() {
    _data_dir="${HA_DATA_DIR:-/data}"
    _config_dir="${HA_CONFIG_DIR:-/config}"
    _tmp_dir="${HA_TMP_DIR:-/tmp/doorbell-mqtt-unifi}"

    DOORBELL_CONFIG_PATH="${_data_dir}/config.json"
    DOORBELL_PROFILES_DIR="${_config_dir}/profiles"
    DOORBELL_SOUNDS_DIR="${_config_dir}/sounds"
    DOORBELL_STATE_DIR="${_config_dir}/state"

    mkdir -p "$_data_dir" "$DOORBELL_PROFILES_DIR" "$DOORBELL_SOUNDS_DIR" "$DOORBELL_STATE_DIR" "$_tmp_dir" || {
        ha_log_error "Failed to initialize persistent storage directories under '${_config_dir}' and '${_data_dir}'."
        return 1
    }

    export DOORBELL_CONFIG_PATH DOORBELL_PROFILES_DIR DOORBELL_SOUNDS_DIR DOORBELL_STATE_DIR
    return 0
}

# Seed bundled default example profiles on first installation (when DOORBELL_CONFIG_PATH
# does not yet exist). Uses atomic staging so interrupted initialization recovers cleanly
# without overwriting pre-existing user profiles.
ha_seed_default_profiles() {
    _defaults_dir="${HA_DEFAULTS_DIR:-/defaults}"
    _src_christmas="${_defaults_dir}/profiles/christmas"
    _dst_christmas="${DOORBELL_PROFILES_DIR}/christmas"

    if [ ! -d "$_src_christmas" ]; then
        ha_log_debug "Bundled default profile '${_src_christmas}' not present; skipping default profile seeding."
        return 0
    fi

    for _stale in "${DOORBELL_PROFILES_DIR}"/.christmas.tmp.*; do
        if [ -e "$_stale" ] || [ -L "$_stale" ]; then
            rm -rf "$_stale"
        fi
    done

    if [ -e "$_dst_christmas" ] || [ -L "$_dst_christmas" ]; then
        ha_log_info "Existing profile directory '${_dst_christmas}' found during first initialization; preserving existing files."
        return 0
    fi

    _tmp_christmas="${DOORBELL_PROFILES_DIR}/.christmas.tmp.$$"
    if ! cp -R "$_src_christmas" "$_tmp_christmas"; then
        rm -rf "$_tmp_christmas"
        ha_log_error "Failed to seed default 'christmas' profile into '${DOORBELL_PROFILES_DIR}'."
        return 1
    fi

    if ! mv "$_tmp_christmas" "$_dst_christmas"; then
        rm -rf "$_tmp_christmas"
        ha_log_error "Failed to finalize default 'christmas' profile at '${_dst_christmas}'."
        return 1
    fi

    ha_log_info "Seeded default 'christmas' profile into '${_dst_christmas}'."
    return 0
}

# Translate /data/options.json into /data/config.json (0600, no secrets) and runtime env vars.
ha_prepare_runtime() {
    _options_path="${HA_OPTIONS_PATH:-/data/options.json}"
    _system_ca="${HA_SYSTEM_CA_FILE:-/etc/ssl/certs/ca-certificates.crt}"

    ha_init_storage || return 1

    if [ ! -f "$_options_path" ] || [ ! -r "$_options_path" ]; then
        ha_log_error "Home Assistant options file '${_options_path}' was not found or is not readable."
        return 1
    fi

    if ! jq -e 'type == "object"' "$_options_path" >/dev/null 2>&1; then
        ha_log_error "Home Assistant options file '${_options_path}' is not a valid JSON object."
        return 1
    fi

    # 1. Log level (set early so wrapper debug logs align with user preference)
    _raw_log_level=$(jq -r '.log_level // "info"' "$_options_path")
    _lc_log_level=$(printf '%s' "$_raw_log_level" | tr '[:upper:]' '[:lower:]')
    case "$_lc_log_level" in
        debug)
            LOG_LEVEL="DEBUG"
            HA_WRAPPER_DEBUG=1
            ;;
        info)
            LOG_LEVEL="INFO"
            HA_WRAPPER_DEBUG=0
            ;;
        warn|warning)
            LOG_LEVEL="WARN"
            HA_WRAPPER_DEBUG=0
            ;;
        error)
            LOG_LEVEL="ERROR"
            HA_WRAPPER_DEBUG=0
            ;;
        *)
            ha_log_error "Invalid log_level '${_raw_log_level}'. Supported values: debug, info, warn, error."
            return 1
            ;;
    esac

    ha_log_debug "Loaded options file '${_options_path}' (log_level=${LOG_LEVEL})."
    if [ -d "${HA_MEDIA_DIR:-/media}" ]; then
        ha_log_debug "Home Assistant media directory is available at '${HA_MEDIA_DIR:-/media}'."
    fi

    # 2. Doorbell / SSH settings
    _doorbell_host=$(ha_trim_spaces "$(jq -r '.doorbell_host // ""' "$_options_path")")
    if [ -z "$_doorbell_host" ]; then
        ha_log_error "Missing required setting 'doorbell_host'. Set your UniFi G4 Doorbell Pro IP address or hostname in the App Configuration tab and restart."
        return 1
    fi

    _recovery_code=$(jq -r '.unifi_recovery_code // ""' "$_options_path")
    if [ -z "$_recovery_code" ]; then
        ha_log_error "Missing required setting 'unifi_recovery_code'. Set your UniFi Protect recovery code in the App Configuration tab and restart."
        return 1
    fi

    _doorbell_port=$(jq -r 'if .doorbell_port == null then "22" else (.doorbell_port | tostring) end' "$_options_path")
    if ! ha_is_uint_in_range "$_doorbell_port" 1 65535; then
        ha_log_error "Invalid doorbell_port '${_doorbell_port}'. Must be an integer between 1 and 65535."
        return 1
    fi

    _doorbell_user=$(ha_trim_spaces "$(jq -r '.doorbell_username // "ubnt"' "$_options_path")")
    if [ -z "$_doorbell_user" ]; then
        _doorbell_user="ubnt"
    fi

    # 3. UniFi apply method
    _apply_method=$(printf '%s' "$(jq -r '.apply_method // "ipc"' "$_options_path")" | tr '[:upper:]' '[:lower:]')
    case "$_apply_method" in
        ipc|legacy) ;;
        *)
            ha_log_error "Invalid apply_method '${_apply_method}'. Supported values: ipc, legacy."
            return 1
            ;;
    esac

    # 4. MQTT broker resolution (Supervisor auto-discovery vs manual)
    _mqtt_auto=$(jq -r 'if has("mqtt_auto_discover") and .mqtt_auto_discover != null then (.mqtt_auto_discover | tostring) else "true" end' "$_options_path")
    if ! ha_is_bool_str "$_mqtt_auto"; then
        ha_log_error "Invalid mqtt_auto_discover value '${_mqtt_auto}'. Must be true or false."
        return 1
    fi

    _manual_mqtt_host=$(ha_trim_spaces "$(jq -r '.mqtt_host // ""' "$_options_path")")
    _manual_mqtt_port=$(jq -r 'if .mqtt_port == null then "" else (.mqtt_port | tostring) end' "$_options_path")
    _manual_mqtt_user=$(jq -r '.mqtt_username // ""' "$_options_path")
    _manual_mqtt_pass=$(jq -r '.mqtt_password // ""' "$_options_path")
    _manual_mqtt_tls=$(jq -r 'if .mqtt_tls_enabled == null then "" else (.mqtt_tls_enabled | tostring) end' "$_options_path")

    if [ -n "$_manual_mqtt_tls" ] && ! ha_is_bool_str "$_manual_mqtt_tls"; then
        ha_log_error "Invalid mqtt_tls_enabled value '${_manual_mqtt_tls}'. Must be true or false."
        return 1
    fi

    _eff_mqtt_host=""
    _eff_mqtt_port="1883"
    _eff_mqtt_user=""
    _eff_mqtt_pass=""
    _eff_mqtt_tls="false"

    if [ "$_mqtt_auto" = "true" ] && [ -n "$_manual_mqtt_host" ]; then
        ha_log_warn "Both mqtt_auto_discover and a manual mqtt_host are configured; using the explicit manual MQTT broker settings."
        _eff_mqtt_host="$_manual_mqtt_host"
        _eff_mqtt_port="${_manual_mqtt_port:-1883}"
        _eff_mqtt_user="$_manual_mqtt_user"
        _eff_mqtt_pass="$_manual_mqtt_pass"
        _eff_mqtt_tls="${_manual_mqtt_tls:-false}"
    elif [ "$_mqtt_auto" = "true" ]; then
        ha_discover_supervisor_mqtt || return 1
        _eff_mqtt_host="$HA_DISCOVERED_MQTT_HOST"
        _eff_mqtt_port="$HA_DISCOVERED_MQTT_PORT"
        _eff_mqtt_user="$HA_DISCOVERED_MQTT_USERNAME"
        _eff_mqtt_pass="$HA_DISCOVERED_MQTT_PASSWORD"
        _eff_mqtt_tls="$HA_DISCOVERED_MQTT_SSL"
        if [ -n "$_manual_mqtt_tls" ]; then
            _eff_mqtt_tls="$_manual_mqtt_tls"
        fi
    else
        if [ -z "$_manual_mqtt_host" ]; then
            ha_log_error "mqtt_auto_discover is disabled and mqtt_host is empty. Enable mqtt_auto_discover or set mqtt_host in the App Configuration tab."
            return 1
        fi
        _eff_mqtt_host="$_manual_mqtt_host"
        _eff_mqtt_port="${_manual_mqtt_port:-1883}"
        _eff_mqtt_user="$_manual_mqtt_user"
        _eff_mqtt_pass="$_manual_mqtt_pass"
        _eff_mqtt_tls="${_manual_mqtt_tls:-false}"
        ha_log_info "Using manually configured MQTT broker: host='${_eff_mqtt_host}' port=${_eff_mqtt_port} tls=${_eff_mqtt_tls}."
    fi

    if [ "${#_eff_mqtt_host}" -gt 39 ]; then
        ha_log_error "MQTT host '${_eff_mqtt_host}' is ${#_eff_mqtt_host} characters long, exceeding the 39-character limit supported by doorbell-mqtt-unifi v0.3.0. Use an IP address or shorter hostname."
        return 1
    fi

    if ! ha_is_uint_in_range "$_eff_mqtt_port" 1 65535; then
        ha_log_error "Invalid MQTT port '${_eff_mqtt_port}'. Must be an integer between 1 and 65535."
        return 1
    fi

    # 5. MQTT namespacing, protocol, and TLS options
    _mqtt_prefix=$(ha_trim_spaces "$(jq -r '.mqtt_prefix // "chrishansentech"' "$_options_path")")
    if [ -z "$_mqtt_prefix" ]; then
        _mqtt_prefix="chrishansentech"
    fi

    _device_instance=$(ha_trim_spaces "$(jq -r '.device_instance // "default"' "$_options_path")")
    if [ -z "$_device_instance" ]; then
        _device_instance="default"
    fi

    _mqtt_client_id=$(ha_trim_spaces "$(jq -r '.mqtt_client_id // ""' "$_options_path")")

    _mqtt_qos=$(jq -r 'if .mqtt_qos == null then "1" else (.mqtt_qos | tostring) end' "$_options_path")
    if ! ha_is_uint_in_range "$_mqtt_qos" 0 2; then
        ha_log_error "Invalid mqtt_qos '${_mqtt_qos}'. Must be 0, 1, or 2."
        return 1
    fi

    _mqtt_keepalive=$(jq -r 'if .mqtt_keepalive == null then "30" else (.mqtt_keepalive | tostring) end' "$_options_path")
    if ! ha_is_uint_in_range "$_mqtt_keepalive" 5 3600; then
        ha_log_error "Invalid mqtt_keepalive '${_mqtt_keepalive}'. Must be between 5 and 3600 seconds."
        return 1
    fi

    _mqtt_clean=$(jq -r 'if .mqtt_clean_session == null then "true" else (.mqtt_clean_session | tostring) end' "$_options_path")
    _mqtt_retained=$(jq -r 'if .mqtt_retained_online == null then "true" else (.mqtt_retained_online | tostring) end' "$_options_path")
    if ! ha_is_bool_str "$_mqtt_clean" || ! ha_is_bool_str "$_mqtt_retained"; then
        ha_log_error "mqtt_clean_session and mqtt_retained_online must be booleans."
        return 1
    fi

    _mqtt_clean_int=1
    [ "$_mqtt_clean" = "false" ] && _mqtt_clean_int=0

    _mqtt_retained_int=1
    [ "$_mqtt_retained" = "false" ] && _mqtt_retained_int=0

    _mqtt_tls_int=0
    [ "$_eff_mqtt_tls" = "true" ] && _mqtt_tls_int=1

    _mqtt_cafile=$(ha_trim_spaces "$(jq -r '.mqtt_cafile // ""' "$_options_path")")
    _mqtt_certfile=$(ha_trim_spaces "$(jq -r '.mqtt_certfile // ""' "$_options_path")")
    _mqtt_keyfile=$(ha_trim_spaces "$(jq -r '.mqtt_keyfile // ""' "$_options_path")")
    _mqtt_keypass=$(jq -r '.mqtt_keypass // ""' "$_options_path")

    if [ "$_mqtt_tls_int" -eq 1 ] && [ -z "$_mqtt_cafile" ]; then
        if [ -r "$_system_ca" ]; then
            _mqtt_cafile="$_system_ca"
            ha_log_info "MQTT TLS is enabled without a custom mqtt_cafile; defaulting to system CA bundle '${_system_ca}'. For self-signed/local CAs, set mqtt_cafile (for example '/ssl/ca.crt' or '/config/certs/ca.crt')."
        else
            ha_log_error "MQTT TLS is enabled, mqtt_cafile is empty, and system CA bundle '${_system_ca}' is not readable."
            return 1
        fi
    fi

    # 6. SFX default volume
    _sfx_default_vol=$(jq -r 'if .sfx_default_volume == null then "100" else (.sfx_default_volume | tostring) end' "$_options_path")
    if ! ha_is_uint_in_range "$_sfx_default_vol" 0 100; then
        ha_log_error "Invalid sfx_default_volume '${_sfx_default_vol}'. Must be between 0 and 100."
        return 1
    fi

    # 7. Default Assets validation and directory resolution
    if ! jq -e '(has("default_assets") | not) or .default_assets == null or (.default_assets | type == "object")' "$_options_path" >/dev/null 2>&1; then
        ha_log_error "Invalid default_assets configuration: expected an object."
        return 1
    fi
    _raw_default_assets_dir=$(ha_trim_spaces "$(jq -r 'if (.default_assets | type == "object") then (.default_assets.directory // "") else "" end' "$_options_path")")
    _resolved_default_assets_dir=$(ha_resolve_default_assets_dir "$_raw_default_assets_dir" "$DOORBELL_PROFILES_DIR") || return 1

    # 8. Build sanitized runtime config.json atomically with mode 0600 (ZERO secrets on disk)
    for _stale_cfg in "${DOORBELL_CONFIG_PATH}".tmp.*; do
        if [ -e "$_stale_cfg" ] || [ -L "$_stale_cfg" ]; then
            rm -f "$_stale_cfg"
        fi
    done

    _tmp_cfg="${DOORBELL_CONFIG_PATH}.tmp.$$"
    (
        umask 077
        jq -n \
            --slurpfile opt "$_options_path" \
            --arg mqtt_host "$_eff_mqtt_host" \
            --argjson mqtt_port "$_eff_mqtt_port" \
            --arg mqtt_username "$_eff_mqtt_user" \
            --arg mqtt_prefix "$_mqtt_prefix" \
            --arg mqtt_instance "$_device_instance" \
            --argjson mqtt_qos "$_mqtt_qos" \
            --argjson mqtt_keepalive "$_mqtt_keepalive" \
            --argjson mqtt_clean "$_mqtt_clean_int" \
            --argjson mqtt_retained "$_mqtt_retained_int" \
            --argjson mqtt_tls "$_mqtt_tls_int" \
            --arg mqtt_cafile "$_mqtt_cafile" \
            --arg mqtt_certfile "$_mqtt_certfile" \
            --arg mqtt_keyfile "$_mqtt_keyfile" \
            --arg ssh_host "$_doorbell_host" \
            --argjson ssh_port "$_doorbell_port" \
            --arg ssh_username "$_doorbell_user" \
            --arg apply_method "$_apply_method" \
            --argjson sfx_default_volume "$_sfx_default_vol" \
            --arg default_assets_dir "$_resolved_default_assets_dir" \
            '
            ($opt[0]) as $o |
            ($o.default_assets // {}) as $da |
            {
              mqtt: {
                host: $mqtt_host,
                port: $mqtt_port,
                username: $mqtt_username,
                password: "",
                prefix: $mqtt_prefix,
                instance: $mqtt_instance,
                qos: $mqtt_qos,
                keepalive: $mqtt_keepalive,
                clean_session: $mqtt_clean,
                retained_online: $mqtt_retained,
                tls_enabled: $mqtt_tls,
                cafile: $mqtt_cafile,
                certfile: $mqtt_certfile,
                keyfile: $mqtt_keyfile,
                keypass: ""
              },
              ssh: {
                host: $ssh_host,
                port: $ssh_port,
                username: $ssh_username,
                password_env: "UNIFI_PROTECT_RECOVERY_CODE"
              },
              unifi: {
                apply_method: $apply_method
              },
              presets: (
                ($o.presets // [])
                | if type == "array" then
                    map({
                      name: (.name // ""),
                      directory: (.directory // "")
                    })
                  else [] end
              ),
              sfx: {
                defaultVolume: $sfx_default_volume,
                presets: (
                  ($o.sfx_presets // [])
                  | if type == "array" then
                      map(
                        {
                          name: (.name // ""),
                          file: (.file // "")
                        } + (if (.volume != null) then { volume: .volume } else {} end)
                      )
                    else [] end
                )
              },
              defaultAssets: {
                enabled: ($da.enabled // false),
                directory: $default_assets_dir,
                welcome: {
                  enabled: ($da.welcome_enabled // false),
                  file: ($da.welcome_file // ""),
                  count: ($da.welcome_count // 1),
                  durationMs: ($da.welcome_duration_ms // 3000),
                  loop: ($da.welcome_loop // false)
                },
                ringButton: {
                  enabled: ($da.ring_button_enabled // false),
                  file: ($da.ring_button_file // ""),
                  repeatTimes: ($da.ring_button_repeat_times // 1),
                  volume: ($da.ring_button_volume // 100)
                }
              }
            }
            ' > "$_tmp_cfg"
    ) || {
        rm -f "$_tmp_cfg"
        ha_log_error "Failed to generate runtime configuration file '${DOORBELL_CONFIG_PATH}'."
        return 1
    }

    chmod 0600 "$_tmp_cfg"

    if [ ! -f "$DOORBELL_CONFIG_PATH" ]; then
        ha_seed_default_profiles || {
            rm -f "$_tmp_cfg"
            return 1
        }
    fi

    mv -f "$_tmp_cfg" "$DOORBELL_CONFIG_PATH" || {
        rm -f "$_tmp_cfg"
        ha_log_error "Failed to install generated runtime configuration at '${DOORBELL_CONFIG_PATH}'."
        return 1
    }

    # 9. Clear any stale standalone env overrides so Home Assistant options remain the sole source of truth
    unset MQTT_HOST MQTT_PORT MQTT_USERNAME MQTT_PREFIX MQTT_INSTANCE \
          MQTT_QOS MQTT_KEEPALIVE MQTT_CLEAN_SESSION MQTT_RETAINED_ONLINE \
          MQTT_TLS_ENABLED MQTT_CAFILE MQTT_CERT_FILE MQTT_KEY_FILE \
          SSH_HOST SSH_PORT SSH_USERNAME UNIFI_APPLY_METHOD SFX_DEFAULT_VOLUME

    # 10. Export secrets & runtime settings exclusively via environment variables
    UNIFI_PROTECT_RECOVERY_CODE="$_recovery_code"
    export UNIFI_PROTECT_RECOVERY_CODE

    if [ -n "$_eff_mqtt_pass" ]; then
        MQTT_PASSWORD="$_eff_mqtt_pass"
        export MQTT_PASSWORD
    else
        unset MQTT_PASSWORD
    fi

    if [ -n "$_mqtt_keypass" ]; then
        MQTT_KEYPASS="$_mqtt_keypass"
        export MQTT_KEYPASS
    else
        unset MQTT_KEYPASS
    fi

    if [ -n "$_mqtt_client_id" ]; then
        MQTT_CLIENT_ID="$_mqtt_client_id"
        export MQTT_CLIENT_ID
    else
        unset MQTT_CLIENT_ID
    fi

    export LOG_LEVEL

    ha_log_info "Runtime configuration ready (instance='${_device_instance}', prefix='${_mqtt_prefix}', apply_method='${_apply_method}', profiles='${DOORBELL_PROFILES_DIR}', sounds='${DOORBELL_SOUNDS_DIR}', state='${DOORBELL_STATE_DIR}')."
    return 0
}
