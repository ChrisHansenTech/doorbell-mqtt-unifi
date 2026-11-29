#include "command.h"
#include "config_types.h"
#include "errors.h"
#include "ha_status.h"
#include "mqtt_router_types.h"
#include "ssh.h"
#include "state.h"
#include "state_types.h"
#include "unifi_ipc.h"
#include "unifi_profile.h"
#include "unifi_profile_json.h"
#include "unifi_profile_resolver.h"
#include "unifi_profiles_repo.h"
#include "unifi_remote.h"
#include "unifi_sfx.h"
#include "utils.h"
#include <linux/limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define REPORT_SSH_CONNECT_ERR(err) \
    HA_ERR( \
        ((err).error_code != ERROR_NONE) ? (err).error_code : ERROR_SSH_CONNECTION_FAILED, \
        ((err).message[0] != '\0') ? (err).message : "Failed to create SSH session" \
    )

static void apply_effective_profile(
    const mqtt_router_ctx_t *ctx,
    const unifi_effective_profile_t *effective,
    const char *profile_name,
    bool is_preset,
    bool is_default_profile,
    bool clear_custom_dir
) {
    bool ok = false;
    ssh_session_t *session = NULL;
    unifi_ipc_raw_t ipc_state = {0};
    profile_state_t profile_state = {0};
    error_return_t result = {0};
    int rc = 0;

    result = unifi_effective_profile_validate_assets(effective);
    if (result.error_code != ERROR_NONE) {
        HA_ERR(result.error_code, result.message);
        goto cleanup;
    }

    error_return_t ssh_err = {0};
    session = ssh_session_create_ex(ctx->ssh_cfg, &ssh_err);
    if (!session) {
        REPORT_SSH_CONNECT_ERR(ssh_err);
        goto cleanup;
    }

    result = unifi_profile_upload_and_apply_effective(session, effective, ctx->unifi_cfg->apply_method, &ipc_state);
    if (result.error_code != ERROR_NONE) {
        HA_ERR(result.error_code, result.message);
        goto cleanup;
    }

    if (ctx->unifi_cfg->apply_method == UNIFI_APPLY_IPC) {
        if (!unifi_ipc_parse_apply_response(&ipc_state, &profile_state)) {
            HA_ERR(ERROR_STATE_PARSE_FAILED, "Failed to parse IPC state response. State will not survive restart of service");
            goto cleanup;
        }
    }

    rc = state_save_ex(&profile_state, profile_name, is_preset, is_default_profile, ctx->unifi_cfg->apply_method, ctx->state_dir);
    if (rc != ERROR_NONE) {
        HA_ERRF(rc, "Failed to persist last_applied.json (profile=%s). State will not survive restart of service.", profile_name);
    }

    ok = true;
    status_clear_error();

cleanup:
    if (session) {
        ssh_session_destroy(session);
    }

    unifi_ipc_raw_free(&ipc_state);
    state_free_profile_state(&profile_state);

    if (!ok) {
        status_set_state("idle");
        return;
    }

    status_set_last_applied_profile(profile_name);
    status_set_preset_selected(is_preset ? profile_name : "none");
    if (clear_custom_dir) {
        status_set_custom_directory("");
    }
    status_set_state("idle");
}

void command_set_preset(const mqtt_router_ctx_t *ctx, const char *payload, size_t payloadLen) {
    if (ctx == NULL || payload == NULL || payloadLen == 0) {
        return;
    }

    status_set_state("uploading");

    unifi_effective_profile_t effective = {0};

    if (strcasecmp(payload, DEFAULT_PROFILE_NAME) == 0 &&
        ctx->default_assets_cfg &&
        ctx->default_assets_cfg->enabled) {
        if (!unifi_profile_build_default_effective(ctx->default_assets_cfg, &effective)) {
            HA_ERR(ERROR_PROFILE_NOT_FOUND, "Default profile is unavailable: no default assets are enabled");
            status_set_state("idle");
            return;
        }

        apply_effective_profile(ctx, &effective, DEFAULT_PROFILE_NAME, true, true, true);
        return;
    }

    char profile_path[PATH_MAX];
    unifi_profile_t profile;

    if (!profiles_repo_resolve_preset(payload, profile_path, sizeof(profile_path))) {
        HA_ERRF(ERROR_PROFILE_NOT_FOUND, "Profile directory for preset '%s' not found", payload);
        status_set_state("idle");
        return;
    }

    if (!unifi_profile_load_from_file(profile_path, &profile)) {
        HA_ERRF(ERROR_PROFILE_INVALID, "Error loading profile.json for preset '%s'", payload);
        status_set_state("idle");
        return;
    }

    if (!unifi_profile_resolve_effective(&profile, profile_path, ctx->default_assets_cfg, &effective)) {
        HA_ERRF(ERROR_PROFILE_INVALID, "Error resolving effective profile for preset '%s'", payload);
        status_set_state("idle");
        return;
    }

    apply_effective_profile(ctx, &effective, payload, true, false, true);
}

void command_apply_custom(const mqtt_router_ctx_t *ctx, const char *payload, size_t payloadLen) {
    if (ctx == NULL || payload == NULL || payloadLen == 0) {
        return;
    }

    status_set_state("uploading");

    char custom_name[256];
    if (payloadLen >= sizeof(custom_name) || memchr(payload, '\0', payloadLen) != NULL) {
        HA_ERR(ERROR_PROFILE_INVALID, "Invalid custom profile directory payload");
        status_set_state("idle");
        return;
    }
    memcpy(custom_name, payload, payloadLen);
    custom_name[payloadLen] = '\0';

    char profile_path[PATH_MAX];
    unifi_profile_t profile;
    unifi_effective_profile_t effective = {0};

    if (!profiles_repo_resolve_custom(custom_name, profile_path, sizeof(profile_path))) {
        HA_ERRF(ERROR_PROFILE_INVALID, "Invalid custom profile directory '%s'", custom_name);
        status_set_state("idle");
        return;
    }

    utils_contained_status_t dir_status = utils_validate_contained_dir(profiles_repo_get_base_dir(), custom_name);
    if (dir_status == UTILS_CONTAINED_NOT_FOUND) {
        HA_ERRF(ERROR_PROFILE_NOT_FOUND, "Custom profile '%s' not found", custom_name);
        status_set_state("idle");
        return;
    }
    if (dir_status != UTILS_CONTAINED_OK) {
        HA_ERRF(ERROR_PROFILE_INVALID, "Invalid custom profile directory '%s'", custom_name);
        status_set_state("idle");
        return;
    }

    if (!unifi_profile_load_from_file(profile_path, &profile)) {
        HA_ERRF(ERROR_PROFILE_INVALID, "Error loading profile.json for '%s'", custom_name);
        status_set_state("idle");
        return;
    }

    if (!unifi_profile_resolve_effective(&profile, profile_path, ctx->default_assets_cfg, &effective)) {
        HA_ERRF(ERROR_PROFILE_INVALID, "Error resolving effective profile for '%s'", custom_name);
        status_set_state("idle");
        return;
    }

    apply_effective_profile(ctx, &effective, custom_name, false, false, false);
}

void command_download_assets(const mqtt_router_ctx_t *ctx, const char *payload, size_t payloadLen) {
  if (ctx == NULL || payload == NULL || payloadLen == 0) {
    return;
  }

  (void)payload;
  (void)payloadLen;

  bool partial_download = true;
  bool renamed = false;
  time_t now = time(NULL);
  char iso_timestamp[25];
  char local_path[PATH_MAX];
  char temp_path[PATH_MAX] = {0};
  char final_dir[PATH_MAX] = {0};
  char final_path[PATH_MAX] = {0};
  unifi_profile_t profile;

  status_set_state("downloading");

  if (!profiles_repo_create_temp_profile_dir(temp_path, sizeof(temp_path))) {
    HA_ERR(ERROR_PROFILE_DOWNLOAD_FAILED, "Failed to create temp path");
    status_set_state("idle");
    return;
  }

  error_return_t ssh_err = {0};
  ssh_session_t *session = ssh_session_create_ex(ctx->ssh_cfg, &ssh_err);
  if (!session) {
    REPORT_SSH_CONNECT_ERR(ssh_err);
    if (temp_path[0] != '\0') {
      utils_delete_directory(temp_path);
    }
    status_set_state("idle");
    return;
  }

  if (!unifi_profile_download_and_load(session, temp_path, &profile)) {
    HA_ERR(ERROR_PROFILE_DOWNLOAD_FAILED, "Failed to download profile assets");
    goto cleanup;
  }

  if (!utils_build_path(local_path, sizeof(local_path), temp_path, "profile.json")) {
    HA_ERR(ERROR_PROFILE_DOWNLOAD_FAILED, "Failed to create path for profile.json");
    goto cleanup;
  }

  if (!unifi_profile_write_to_file(local_path, &profile)) {
    HA_ERRF(ERROR_PROFILE_DOWNLOAD_FAILED, "Failed to write %s", local_path);
    goto cleanup;
  }

  partial_download = false;

  if (!profiles_repo_rename_temp_profile_dir(temp_path, &now, partial_download, final_dir, sizeof(final_dir), final_path, sizeof(final_path))) {
    HA_ERR(ERROR_PROFILE_DOWNLOAD_FAILED, "Failed to rename download temp path");
    goto cleanup;
  }

  renamed = true;
  status_clear_error();

cleanup:
  if (session) {
    ssh_session_destroy(session);
  }

  if (partial_download) {
    if (!profiles_repo_rename_temp_profile_dir(temp_path, &now, partial_download, final_dir, sizeof(final_dir), final_path, sizeof(final_path))) {
      HA_ERR(ERROR_PROFILE_DOWNLOAD_FAILED, "Failed to rename download temp path");
    } else {
      renamed = true;
    }
  }

  if (renamed) {
    utils_build_iso_timestamp(&now, iso_timestamp, sizeof(iso_timestamp));
    status_set_last_download(final_dir, final_path, iso_timestamp);
  }

  status_set_state("idle");
}

void command_test_config(const mqtt_router_ctx_t *ctx, const char *payload, size_t payloadLen) {
    if (ctx == NULL || payload == NULL || payloadLen == 0) {
        return;
    }

    (void)payload;
    (void)payloadLen;

    status_set_state("uploading");

    char profile_path[PATH_MAX] = "./test-profile";
    unifi_profile_t profile;
    unifi_effective_profile_t effective = {0};

    if (!unifi_profile_load_from_file(profile_path, &profile)) {
        HA_ERR(ERROR_PROFILE_INVALID, "Error loading profile.json for test");
        status_set_state("idle");
        return;
    }

    if (!unifi_profile_resolve_effective(&profile, profile_path, ctx->default_assets_cfg, &effective)) {
        HA_ERR(ERROR_PROFILE_INVALID, "Error resolving effective profile for test");
        status_set_state("idle");
        return;
    }

    apply_effective_profile(ctx, &effective, "test-config", false, false, true);
}

void command_play_sfx_preset(const mqtt_router_ctx_t *ctx, const char *payload, size_t payloadLen) {
    if (!ctx || !ctx->sfx_ctx || !payload || payloadLen == 0) {
        return;
    }

    status_set_sfx_preset_selected(payload);
    status_set_state("uploading");

    ssh_session_t *session = NULL;
    
    const config_sfx_preset_item_t *sfx = unifi_sfx_resolve_sfx(payload, ctx->sfx_ctx);

    if (!sfx) {
        HA_ERRF(ERROR_SFX_PRESET_NOT_FOUND, "SFX preset '%s' was not found", payload);
        goto cleanup;
    }

    error_return_t ssh_err = {0};
    session = ssh_session_create_ex(ctx->ssh_cfg, &ssh_err);
    if (!session) {
        REPORT_SSH_CONNECT_ERR(ssh_err);
        goto cleanup;
    }

    error_return_t result = unifi_sfx_upload_and_play(session, sfx, ctx->sfx_ctx->sounds_dir);
    if (result.error_code != ERROR_NONE) {
        HA_ERR(result.error_code, result.message);
        goto cleanup;
    }

    status_clear_error();

cleanup:
    if (session) {
        ssh_session_destroy(session);
    }

    status_set_sfx_preset_selected("none");
    status_set_state("idle");
}


void command_validate_profile(const mqtt_router_ctx_t *ctx, const char *payload, size_t payloadLen) {
    (void)payload;
    (void)payloadLen;

    if (!ctx || !ctx->unifi_cfg) {
        return;
    }

    status_set_state("validating");

    int rc = ERROR_NONE;
    ssh_session_t *session = NULL;
    time_t now = time(NULL);
    char iso_timestamp[25];
    char active_hash[65] = {0};
    unifi_ipc_raw_t ipc_state = {0};
    profile_state_t active_state = {0};
    applied_state_t applied_state = {0};
    
    utils_build_iso_timestamp(&now, iso_timestamp, sizeof(iso_timestamp));

    if (ctx->unifi_cfg->apply_method == UNIFI_APPLY_LEGACY) {
        status_set_state("idle");
        status_set_validate_profile("unsupported", "", "", "", iso_timestamp);
        return;
    }

    error_return_t ssh_err = {0};
    session = ssh_session_create_ex(ctx->ssh_cfg, &ssh_err);
    if (!session) {
        REPORT_SSH_CONNECT_ERR(ssh_err);
        status_set_validate_profile("unknown", "", "", "", iso_timestamp);
        goto cleanup;
    }

    rc = unifi_fetch_state(session, &ipc_state);
    if (rc != ERROR_NONE) {
        HA_ERR(rc, "Failed to fetch active IPC state");
        status_set_validate_profile("unknown", "", "", "", iso_timestamp);
        goto cleanup;
    }

    if (!unifi_ipc_parse_validate_response(&ipc_state, &active_state)) {
        HA_ERR(ERROR_STATE_PARSE_FAILED, "Failed to parse IPC response");
        status_set_validate_profile("unknown", "", "", "", iso_timestamp);
        goto cleanup;
    }

    rc = state_compare(&active_state, &applied_state, active_hash, ctx->state_dir);
    switch (rc) {
        case ERROR_NONE: {
            status_set_validate_profile("match", applied_state.profile_name, applied_state.hash, active_hash, iso_timestamp);
            break;
        }
        case ERROR_STATE_COMPARE_FAILED: {
            status_set_validate_profile("mismatch", applied_state.profile_name, applied_state.hash, active_hash, iso_timestamp);
            break;
        }
        default:
            status_set_validate_profile("unknown", "", "", "", iso_timestamp);
            break; 
    }

cleanup:
    if (session) {
        ssh_session_destroy(session);
    }

    unifi_ipc_raw_free(&ipc_state);
    state_free_profile_state(&active_state);
    state_applied_free(&applied_state);

    status_set_state("idle");
}

void command_reapply_last_profile(const mqtt_router_ctx_t *ctx, const char *payload, size_t payloadLen) {
    (void)payload;
    (void)payloadLen;

    if (!ctx) {
        return;
    }

    status_set_state("validating");

    int rc = ERROR_NONE;
    applied_state_t applied_state = {0};

    rc = state_load(&applied_state, ctx->state_dir);
    if (rc != ERROR_NONE) {
        HA_ERR(rc, "Failed to load last_applied.json");
        status_set_state("idle");
        return;
    }

    if (applied_state.is_default_profile) {
        unifi_effective_profile_t effective = {0};
        if (!unifi_profile_build_default_effective(ctx->default_assets_cfg, &effective)) {
            HA_ERR(ERROR_PROFILE_NOT_FOUND, "Cannot reapply Default profile: default assets are disabled or none are enabled");
            status_set_state("idle");
            state_applied_free(&applied_state);
            return;
        }
        status_set_state("uploading");
        apply_effective_profile(ctx, &effective, DEFAULT_PROFILE_NAME, true, true, true);
    } else if (applied_state.is_preset) {
        command_set_preset(ctx, applied_state.profile_name, strlen(applied_state.profile_name));
    } else if (strcasecmp(applied_state.profile_name, "test-config") == 0) {
        command_test_config(ctx, applied_state.profile_name, strlen(applied_state.profile_name));
    } else {
        command_apply_custom(ctx, applied_state.profile_name, strlen(applied_state.profile_name));
    }

    state_applied_free(&applied_state);
}