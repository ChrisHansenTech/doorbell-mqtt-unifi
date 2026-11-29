#include "unifi_profiles_repo.h"
#include "cJSON.h"
#include "config_types.h"
#include "logger.h"
#include "utils.h"
#include "utils_json.h"

#include <errno.h>
#include <glob.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static const config_preset_t *g_profiles_cfg = NULL;
static char *g_profiles_dir = NULL;

static bool profiles_initialized(void) {
    return g_profiles_dir != NULL && g_profiles_cfg != NULL;
}

static const char *config_get_preset_directory(const char *preset_name) {
    for (size_t i = 0; i < g_profiles_cfg->count; i++) {
        if (strcasecmp(g_profiles_cfg->items[i].display_name, preset_name) == 0) {
            return g_profiles_cfg->items[i].directory;
        }
    }

    LOG_DEBUG("No directory mapping found for preset '%s'.", preset_name);
    return NULL;
}

bool profiles_repo_init(const char *base_dir, const config_preset_t *presets) {
    if(profiles_initialized()) {
        LOG_ERROR("profiles_init called more than once.");
        return false;
    }


    if(!utils_directory_exists(base_dir)) {
        LOG_ERROR("'%s' not found or not a directory.", base_dir);
        return false;
    }
    
    g_profiles_dir = strdup(base_dir);

    if (!g_profiles_dir) {
        LOG_ERROR("Failed to allocate memory for profile base directory.");
        return false;
    }

    g_profiles_cfg = presets;

    LOG_INFO("Profile repository initialized with base directory '%s'.", g_profiles_dir);
    return true;
}

bool profiles_repo_resolve_preset(const char *preset_name, char *out_dir, size_t out_len) {
    if (!profiles_initialized()) {
        LOG_ERROR("Called before initializing profiles.");
        return false;
    }

    if (!preset_name || !out_dir || out_len == 0) {
        LOG_ERROR("Invalid parameters: preset_name=%p out=%p out_len=%zu", (void*)preset_name, (void*)out_dir, out_len);
        return false;
    }

    out_dir[0] = '\0';

    const char *directory = config_get_preset_directory(preset_name);

    if (!directory) {
        LOG_WARN("No directory configured for preset '%s'.", preset_name);
        return false;
    }

    if (!utils_is_valid_directory_name(directory)) {
        LOG_ERROR("Invalid preset directory name '%s' for preset '%s'.", directory, preset_name);
        return false;
    }

    if (!utils_build_path(out_dir, out_len, g_profiles_dir, directory)) {
        LOG_ERROR("Failed to build path for '%s' (directory %s).", preset_name, directory);
        out_dir[0] = '\0';
        return false;
    }

    struct stat st;
    if (lstat(out_dir, &st) == 0) {
        if (S_ISLNK(st.st_mode) || !utils_path_is_within_dir(g_profiles_dir, out_dir, true)) {
            LOG_ERROR("Preset profile directory '%s' failed containment check.", directory);
            out_dir[0] = '\0';
            return false;
        }
    }

    LOG_DEBUG("Resolved preset '%s' to profile directory '%s'.", preset_name, directory);

    return true;
}

bool profiles_repo_resolve_custom(const char *custom_directory, char *out_dir, size_t out_len) {
    if (!profiles_initialized()) {
        LOG_ERROR("Called before initializing profiles.");
        return false;
    }

    if (!custom_directory || !out_dir || out_len == 0) {
        LOG_ERROR("Invalid parameters: custom_directory=%p out=%p out_len=%zu", (void*)custom_directory, (void*)out_dir, out_len);
        return false;
    }

    out_dir[0] = '\0';

    if (!utils_is_valid_directory_name(custom_directory)) {
        LOG_ERROR("Invalid custom profile directory name '%s'.", custom_directory);
        return false;
    }

    if (!utils_build_path(out_dir, out_len, g_profiles_dir, custom_directory)) {
        LOG_ERROR("Failed to build path for directory '%s'.", custom_directory);
        out_dir[0] = '\0';
        return false;
    }

    struct stat st;
    if (lstat(out_dir, &st) == 0) {
        if (S_ISLNK(st.st_mode) || !utils_path_is_within_dir(g_profiles_dir, out_dir, true)) {
            LOG_ERROR("Custom profile directory '%s' failed containment check.", custom_directory);
            out_dir[0] = '\0';
            return false;
        }
    }

    LOG_DEBUG("Resolved custom profile directory '%s'.", custom_directory);
    return true;
}

const char *profiles_repo_get_base_dir(void) {
    return profiles_initialized() ? g_profiles_dir : NULL;
}

bool profiles_repo_create_temp_profile_dir(char *out_dir, size_t out_len) {
    if (!profiles_initialized()) {
        LOG_ERROR("Called before initializing profile repo");
        return false;
    }
    
    if (!out_dir || out_len == 0) {
        LOG_ERROR("Invalid parameters: out_dir=%p out_len=%zu", (void*)out_dir, out_len);
        return false;
    }

    out_dir[0] = '\0';

    char temp_path[PATH_MAX];

    if (!utils_build_path(temp_path, sizeof(temp_path), g_profiles_dir, "tmp")) {
        LOG_ERROR("Failed to build path for directory '%s/tmp'", g_profiles_dir);
        return false;
    }

    if (!utils_create_directory(temp_path)) {
        LOG_ERROR("Failed to create directory '%s'", temp_path);
        return false;
    }

    char template[PATH_MAX];
    int tmpl_len = snprintf(template, sizeof(template), "%s/tmp/download_XXXXXX", g_profiles_dir);
    if (tmpl_len < 0 || (size_t)tmpl_len >= sizeof(template)) {
        LOG_ERROR("Download temp path template exceeds maximum length");
        return false;
    }
    
    char *temp_dir = mkdtemp(template);

    if (!temp_dir) {
        LOG_ERROR("Failed to create temp directory for '%s': %s", template, strerror(errno));
        return false;
    }

    int len = snprintf(out_dir, out_len, "%s", temp_dir);

    if (len < 0 || (size_t)len >= out_len) {
        LOG_ERROR("Download temp path was truncated");
        out_dir[0] = '\0';
        if (!utils_delete_directory(temp_dir)) {
            LOG_WARN("Failed to clean up truncated temp directory '%s'", temp_dir);
        }
        return false;
    }

    return true;
}

bool profiles_repo_rename_temp_profile_dir(const char *temp_dir, time_t *time, bool partial, char *out_dir, size_t out_dir_len, char *out_path, size_t out_path_len) {
    if (!profiles_initialized()) {
        LOG_ERROR("Called before initializing profile repo");
        return false;
    }

    if (!temp_dir || !time || !out_dir || out_dir_len == 0 || !out_path || out_path_len == 0) {
        LOG_ERROR("Invalid parameters: temp_dir=%p time=%p out_dir=%p out_dir_len=%zu out_path=%p out_path_len=%zu",
                  (void*)temp_dir, (void*)time, (void*)out_dir, out_dir_len, (void*)out_path, out_path_len);
        return false;
    }

    out_dir[0] = '\0';
    out_path[0] = '\0';

    char ts[32];
    utils_build_timestamp_dir(time, ts, sizeof(ts));

    int dir_len = snprintf(out_dir, out_dir_len, "%s", ts);
    if (dir_len < 0 || (size_t)dir_len >= out_dir_len) {
        LOG_ERROR("Output directory buffer too small (required=%zu, available=%zu)", strlen(ts) + 1, out_dir_len);
        out_dir[0] = '\0';
        return false;
    }

    char download_path[PATH_MAX];
    char final_path[PATH_MAX];

    if (!utils_build_path(download_path, sizeof(download_path), g_profiles_dir, partial ? "partial" : "downloads")) {
        LOG_ERROR("Failed to build path '%s/%s'", g_profiles_dir, partial ? "partial" : "downloads");
        out_dir[0] = '\0';
        return false;
    }

    if (!utils_build_path(final_path, sizeof(final_path), download_path, ts)) {
        LOG_ERROR("Failed to build path '%s/%s'", download_path, ts);
        out_dir[0] = '\0';
        return false;
    }

    int path_len = snprintf(out_path, out_path_len, "%s", final_path);
    if (path_len < 0 || (size_t)path_len >= out_path_len) {
        LOG_ERROR("Output path buffer too small (required=%zu, available=%zu)", strlen(final_path) + 1, out_path_len);
        out_dir[0] = '\0';
        out_path[0] = '\0';
        return false;
    }

    if (!utils_create_directory(download_path)) {
        LOG_ERROR("Failed to create directory '%s'", download_path);
        out_dir[0] = '\0';
        out_path[0] = '\0';
        return false;
    }

    if (rename(temp_dir, final_path) != 0) {
        LOG_ERROR("Failed to rename directory '%s' to '%s'", temp_dir, final_path);
        out_dir[0] = '\0';
        out_path[0] = '\0';
        return false;
    }
    
    return true;
}

void profiles_repo_shutdown(void) {
    LOG_DEBUG("Shutting down profiles subsystem.");
    free(g_profiles_dir);
    
    g_profiles_dir = NULL;
    g_profiles_cfg = NULL;
}


