#define _POSIX_C_SOURCE 200809L

#include "third_party/unity/unity.h"
#include "mocks/mock_mqtt.h"
#include "mocks/mock_ssh.h"
#include "support/test_helpers.h"
#include "cJSON.h"
#include "command.h"
#include "config.h"
#include "errors.h"
#include "ha_topics.h"
#include "state.h"
#include "unifi_profiles_repo.h"
#include "utils.h"

#include <linux/limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char g_orig_cwd[PATH_MAX];
static char g_tmp_dir[128];
static char g_profiles_dir[256];
static char g_sounds_dir[256];
static char g_state_dir[256];

static config_t g_cfg;
static sfx_ctx_t g_sfx_ctx;
static mqtt_router_ctx_t g_ctx;

static const char *g_ipc_apply_lcm =
    "{\"response\":{\"payload\":{\"customAnimations\":[{\"guiId\":\"WELCOME\",\"file\":\"anim.png\",\"count\":10,\"durationMs\":1000,\"enable\":true,\"loop\":true}]}}}";
static const char *g_ipc_apply_snd =
    "{\"response\":{\"payload\":{\"customSounds\":[{\"soundStateName\":\"RING_BUTTON_PRESSED\",\"file\":\"ring.ogg\",\"repeatTimes\":1,\"volume\":85,\"enable\":true}]}}}";
static const char *g_ipc_val_lcm =
    "[{\"guiId\":\"WELCOME\",\"file\":\"anim.png\",\"count\":10,\"durationMs\":1000,\"enable\":true,\"loop\":true}]";
static const char *g_ipc_val_snd =
    "[{\"soundStateName\":\"RING_BUTTON_PRESSED\",\"file\":\"ring.ogg\",\"repeatTimes\":1,\"volume\":85,\"enable\":true}]";

static bool g_fail_download = false;
static bool g_fail_fetch = false;
static int g_cmd_lcm_ipc_rc = 0;
static int g_cmd_apply_script_exit = 0;
static const char *g_cmd_apply_script_stderr = NULL;
static size_t g_cmd_fail_upload_idx = 999;

static bool cmd_exec_cb(
    const char *command,
    int *exit_status_out,
    char **stdout_data,
    size_t *stdout_len,
    char **stderr_data,
    size_t *stderr_len,
    size_t call_index
) {
    (void)call_index;

    if (exit_status_out) *exit_status_out = 0;

    if (strstr(command, "set -eu")) {
        if (exit_status_out) *exit_status_out = g_cmd_apply_script_exit;
        if (stderr_data && g_cmd_apply_script_stderr) {
            *stderr_data = strdup(g_cmd_apply_script_stderr);
            if (stderr_len) *stderr_len = strlen(*stderr_data);
        }
        return true;
    }
    if (strstr(command, "-T=ubnt_lcm_gui") && strstr(command, "-M=")) {
        if (exit_status_out) *exit_status_out = g_cmd_lcm_ipc_rc;
        if (stdout_data) {
            *stdout_data = strdup(g_ipc_apply_lcm);
            if (stdout_len) *stdout_len = strlen(*stdout_data);
        }
        return true;
    }
    if (strstr(command, "-T=ubnt_sounds_leds") && strstr(command, "-M=")) {
        if (stdout_data) {
            *stdout_data = strdup(g_ipc_apply_snd);
            if (stdout_len) *stdout_len = strlen(*stdout_data);
        }
        return true;
    }
    if (strstr(command, "-T=ubnt_lcm_gui") && strstr(command, "-n=ChangeLcmGuiSettings")) {
        if (g_fail_fetch) return false;
        if (stdout_data) {
            *stdout_data = strdup(g_ipc_val_lcm);
            if (stdout_len) *stdout_len = strlen(*stdout_data);
        }
        return true;
    }
    if (strstr(command, "-T=ubnt_sounds_leds") && strstr(command, "-n=ChangeSoundLedSettings")) {
        if (g_fail_fetch) return false;
        if (stdout_data) {
            *stdout_data = strdup(g_ipc_val_snd);
            if (stdout_len) *stdout_len = strlen(*stdout_data);
        }
        return true;
    }
    return true;
}

static bool cmd_upload_cb(const char *local_path, const char *remote_dir, unsigned long remote_mode, size_t call_index) {
    (void)local_path;
    (void)remote_dir;
    (void)remote_mode;
    return call_index != g_cmd_fail_upload_idx;
}

static bool cmd_download_cb(const char *remote_path, const char *local_path, size_t call_index) {
    (void)call_index;
    if (g_fail_download) return false;
    if (strstr(remote_path, "ubnt_lcm_gui.conf")) {
        return test_write_text(local_path, "{\"customAnimations\":[{\"guiId\":\"WELCOME\",\"file\":\"dl.png\",\"count\":10,\"durationMs\":1000,\"enable\":true}]}");
    }
    if (strstr(remote_path, "ubnt_sounds_leds.conf")) {
        return test_write_text(local_path, "{\"customSounds\":[{\"soundStateName\":\"RING_BUTTON_PRESSED\",\"file\":\"dl.ogg\",\"repeatTimes\":1,\"volume\":85,\"enable\":true}]}");
    }
    if (strstr(remote_path, ".anim")) {
        return test_write_minimal_png(local_path);
    }
    return test_write_minimal_ogg(local_path);
}

void setUp(void) {
    TEST_ASSERT_NOT_NULL(getcwd(g_orig_cwd, sizeof(g_orig_cwd)));
    TEST_ASSERT_TRUE(test_make_temp_dir(g_tmp_dir, sizeof(g_tmp_dir)));

    snprintf(g_profiles_dir, sizeof(g_profiles_dir), "%s/profiles", g_tmp_dir);
    snprintf(g_sounds_dir, sizeof(g_sounds_dir), "%s/sounds", g_tmp_dir);
    snprintf(g_state_dir, sizeof(g_state_dir), "%s/state", g_tmp_dir);

    TEST_ASSERT_TRUE(utils_create_directory(g_profiles_dir));
    TEST_ASSERT_TRUE(utils_create_directory(g_sounds_dir));
    TEST_ASSERT_TRUE(utils_create_directory(g_state_dir));

    /* Create valid preset profile, custom profile, test-profile, and sfx sound inside isolated tmp dir */
    char dir[PATH_MAX];
    snprintf(dir, sizeof(dir), "%s/christmas", g_profiles_dir);
    TEST_ASSERT_TRUE(test_create_valid_profile_dir(dir, "anim.png", "ring.ogg", true, true));

    snprintf(dir, sizeof(dir), "%s/my_custom", g_profiles_dir);
    TEST_ASSERT_TRUE(test_create_valid_profile_dir(dir, "anim.png", "ring.ogg", true, true));

    snprintf(dir, sizeof(dir), "%s/test-profile", g_tmp_dir);
    TEST_ASSERT_TRUE(test_create_valid_profile_dir(dir, "anim.png", "ring.ogg", true, true));

    char sfx_path[PATH_MAX];
    snprintf(sfx_path, sizeof(sfx_path), "%s/chime.ogg", g_sounds_dir);
    TEST_ASSERT_TRUE(test_write_minimal_ogg(sfx_path));

    memset(&g_cfg, 0, sizeof(g_cfg));
    snprintf(g_cfg.mqtt_cfg.prefix, sizeof(g_cfg.mqtt_cfg.prefix), "test");
    snprintf(g_cfg.mqtt_cfg.instance, sizeof(g_cfg.mqtt_cfg.instance), "default");
    snprintf(g_cfg.mqtt_cfg.instance_human, sizeof(g_cfg.mqtt_cfg.instance_human), "Default");
    snprintf(g_cfg.ssh_cfg.host, sizeof(g_cfg.ssh_cfg.host), "192.168.1.50");
    g_cfg.ssh_cfg.port = 22;
    snprintf(g_cfg.ssh_cfg.user, sizeof(g_cfg.ssh_cfg.user), "ubnt");
    g_cfg.unifi_cfg.apply_method = UNIFI_APPLY_IPC;

    g_cfg.preset_cfg.count = 1;
    g_cfg.preset_cfg.items = calloc(1, sizeof(*g_cfg.preset_cfg.items));
    g_cfg.preset_cfg.items[0].display_name = strdup("Christmas");
    g_cfg.preset_cfg.items[0].key_name = strdup("christmas");
    g_cfg.preset_cfg.items[0].directory = strdup("christmas");

    g_cfg.sfx_preset_cfg.count = 1;
    g_cfg.sfx_preset_cfg.items = calloc(1, sizeof(*g_cfg.sfx_preset_cfg.items));
    g_cfg.sfx_preset_cfg.items[0].name = strdup("Chime");
    g_cfg.sfx_preset_cfg.items[0].key_name = strdup("chime");
    g_cfg.sfx_preset_cfg.items[0].file = strdup("chime.ogg");
    g_cfg.sfx_preset_cfg.items[0].volume = 80;

    g_sfx_ctx.sfx_preset_cfg = &g_cfg.sfx_preset_cfg;
    g_sfx_ctx.sounds_dir = g_sounds_dir;

    g_ctx.ssh_cfg = &g_cfg.ssh_cfg;
    g_ctx.preset_cfg = &g_cfg.preset_cfg;
    g_ctx.unifi_cfg = &g_cfg.unifi_cfg;
    g_ctx.default_assets_cfg = &g_cfg.default_assets_cfg;
    g_ctx.sfx_ctx = &g_sfx_ctx;
    g_ctx.state_dir = g_state_dir;

    ha_topics_init(&g_cfg);
    TEST_ASSERT_TRUE(profiles_repo_init(g_profiles_dir, &g_cfg.preset_cfg));

    mock_mqtt_reset();
    mock_ssh_reset();
    g_mock_ssh.exec_cb = cmd_exec_cb;
    g_mock_ssh.upload_cb = cmd_upload_cb;
    g_mock_ssh.download_cb = cmd_download_cb;
    g_fail_download = false;
    g_fail_fetch = false;
    g_cmd_lcm_ipc_rc = 0;
    g_cmd_apply_script_exit = 0;
    g_cmd_apply_script_stderr = NULL;
    g_cmd_fail_upload_idx = 999;
    g_ipc_apply_lcm = "{\"response\":{\"payload\":{\"customAnimations\":[{\"guiId\":\"WELCOME\",\"file\":\"anim.png\",\"count\":10,\"durationMs\":1000,\"enable\":true,\"loop\":true}]}}}";
    g_ipc_val_lcm = "[{\"guiId\":\"WELCOME\",\"file\":\"anim.png\",\"count\":10,\"durationMs\":1000,\"enable\":true,\"loop\":true}]";

    /* Run in isolated tmp dir so relative "./profiles" and "./test-profile" never touch repo */
    TEST_ASSERT_EQUAL_INT(0, chdir(g_tmp_dir));
}

void tearDown(void) {
    (void)chdir(g_orig_cwd);
    profiles_repo_shutdown();
    config_free(&g_cfg);
    test_remove_dir_recursive(g_tmp_dir);
}

void test_command_set_preset_success_and_errors(void) {
    /* Invalid args ignored */
    command_set_preset(NULL, "Christmas", 9);
    command_set_preset(&g_ctx, NULL, 9);
    command_set_preset(&g_ctx, "Christmas", 0);
    TEST_ASSERT_EQUAL_UINT(0, g_mock_mqtt.publish_count);

    /* Unknown preset */
    command_set_preset(&g_ctx, "Unknown", 7);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_NOT_FOUND, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    /* SSH connect failure */
    mock_mqtt_reset();
    g_mock_ssh.create_succeeds = false;
    command_set_preset(&g_ctx, "Christmas", 9);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_SSH_CONNECTION_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
    g_mock_ssh.create_succeeds = true;

    /* IPC success */
    mock_mqtt_reset();
    command_set_preset(&g_ctx, "Christmas", 9);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    TEST_ASSERT_EQUAL_STRING("Christmas", mock_mqtt_find_last_publish("/last_applied_profile")->payload);
    TEST_ASSERT_EQUAL_STRING("Christmas", mock_mqtt_find_last_publish("/preset/selected")->payload);
    TEST_ASSERT_EQUAL_STRING("", mock_mqtt_find_last_publish("/custom/directory")->payload);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_NONE, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    /* Invalid IPC response */
    mock_mqtt_reset();
    g_ipc_apply_lcm = "{bad json";
    command_set_preset(&g_ctx, "Christmas", 9);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_STATE_PARSE_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
    g_ipc_apply_lcm = "{\"response\":{\"payload\":{\"customAnimations\":[{\"guiId\":\"WELCOME\",\"file\":\"anim.png\",\"count\":10,\"durationMs\":1000,\"enable\":true,\"loop\":true}]}}}";

    /* Invalid profile.json */
    char pjson[PATH_MAX];
    snprintf(pjson, sizeof(pjson), "%s/christmas/profile.json", g_profiles_dir);
    TEST_ASSERT_TRUE(test_write_text(pjson, "{bad"));
    mock_mqtt_reset();
    command_set_preset(&g_ctx, "Christmas", 9);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_INVALID, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
}

void test_command_apply_custom_success_and_missing_dir(void) {
    command_apply_custom(NULL, "my_custom", 9);
    TEST_ASSERT_EQUAL_UINT(0, g_mock_mqtt.publish_count);

    command_apply_custom(&g_ctx, "no_such_dir", 11);
    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_NOT_FOUND, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    /* SSH connect failure */
    mock_mqtt_reset();
    g_mock_ssh.create_succeeds = false;
    command_apply_custom(&g_ctx, "my_custom", 9);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_SSH_CONNECTION_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
    g_mock_ssh.create_succeeds = true;

    /* Invalid IPC response */
    mock_mqtt_reset();
    g_ipc_apply_lcm = "{bad";
    command_apply_custom(&g_ctx, "my_custom", 9);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_STATE_PARSE_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
    g_ipc_apply_lcm = "{\"response\":{\"payload\":{\"customAnimations\":[{\"guiId\":\"WELCOME\",\"file\":\"anim.png\",\"count\":10,\"durationMs\":1000,\"enable\":true,\"loop\":true}]}}}";

    /* Success */
    mock_mqtt_reset();
    command_apply_custom(&g_ctx, "my_custom", 9);
    TEST_ASSERT_EQUAL_STRING("my_custom", mock_mqtt_find_last_publish("/last_applied_profile")->payload);
    TEST_ASSERT_EQUAL_STRING("none", mock_mqtt_find_last_publish("/preset/selected")->payload);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);

    /* Invalid profile.json */
    char pjson[PATH_MAX];
    snprintf(pjson, sizeof(pjson), "%s/my_custom/profile.json", g_profiles_dir);
    TEST_ASSERT_TRUE(test_write_text(pjson, "{bad"));
    mock_mqtt_reset();
    command_apply_custom(&g_ctx, "my_custom", 9);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_INVALID, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
}

void test_command_download_assets_success_and_partial(void) {
    command_download_assets(NULL, "1", 1);
    TEST_ASSERT_EQUAL_UINT(0, g_mock_mqtt.publish_count);

    /* SSH connect failure */
    g_mock_ssh.create_succeeds = false;
    command_download_assets(&g_ctx, "PRESS", 5);
    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_SSH_CONNECTION_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
    g_mock_ssh.create_succeeds = true;

    mock_mqtt_reset();
    command_download_assets(&g_ctx, "PRESS", 5);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    const mock_mqtt_publish_t *attrs = mock_mqtt_find_last_publish("/last_download/time/attributes");
    TEST_ASSERT_NOT_NULL(attrs);
    TEST_ASSERT_NOT_NULL(strstr(attrs->payload, "/downloads/"));

    /* Download failure saves to partial/ */
    mock_mqtt_reset();
    g_fail_download = true;
    command_download_assets(&g_ctx, "PRESS", 5);
    attrs = mock_mqtt_find_last_publish("/last_download/time/attributes");
    TEST_ASSERT_NOT_NULL(attrs);
    TEST_ASSERT_NOT_NULL(strstr(attrs->payload, "/partial/"));
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_DOWNLOAD_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
}

void test_command_test_config_success(void) {
    command_test_config(NULL, "1", 1);
    TEST_ASSERT_EQUAL_UINT(0, g_mock_mqtt.publish_count);

    /* SSH connect failure */
    g_mock_ssh.create_succeeds = false;
    command_test_config(&g_ctx, "PRESS", 5);
    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_SSH_CONNECTION_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
    g_mock_ssh.create_succeeds = true;

    /* Invalid IPC response */
    mock_mqtt_reset();
    g_ipc_apply_lcm = "{bad";
    command_test_config(&g_ctx, "PRESS", 5);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_STATE_PARSE_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
    g_ipc_apply_lcm = "{\"response\":{\"payload\":{\"customAnimations\":[{\"guiId\":\"WELCOME\",\"file\":\"anim.png\",\"count\":10,\"durationMs\":1000,\"enable\":true,\"loop\":true}]}}}";

    /* Success */
    mock_mqtt_reset();
    command_test_config(&g_ctx, "PRESS", 5);
    TEST_ASSERT_EQUAL_STRING("test-config", mock_mqtt_find_last_publish("/last_applied_profile")->payload);
    TEST_ASSERT_EQUAL_STRING("none", mock_mqtt_find_last_publish("/preset/selected")->payload);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);

    /* Corrupt test-profile/profile.json */
    char pjson[PATH_MAX];
    snprintf(pjson, sizeof(pjson), "%s/test-profile/profile.json", g_tmp_dir);
    TEST_ASSERT_TRUE(test_write_text(pjson, "{bad"));
    mock_mqtt_reset();
    command_test_config(&g_ctx, "PRESS", 5);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_INVALID, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
}

void test_command_play_sfx_preset_success_and_not_found(void) {
    command_play_sfx_preset(&g_ctx, "Chime", 5);
    TEST_ASSERT_EQUAL_STRING("none", mock_mqtt_find_last_publish("/sfxpreset/selected")->payload);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_NONE, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    mock_mqtt_reset();
    g_mock_ssh.create_succeeds = false;
    command_play_sfx_preset(&g_ctx, "Chime", 5);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_SSH_CONNECTION_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
    g_mock_ssh.create_succeeds = true;

    mock_mqtt_reset();
    command_play_sfx_preset(&g_ctx, "DoesNotExist", 12);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_SFX_PRESET_NOT_FOUND, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
}

void test_command_validate_profile_legacy_match_mismatch_and_unknown(void) {
    /* Legacy -> unsupported */
    g_cfg.unifi_cfg.apply_method = UNIFI_APPLY_LEGACY;
    command_validate_profile(&g_ctx, "PRESS", 5);
    TEST_ASSERT_EQUAL_STRING("unsupported", mock_mqtt_find_last_publish("/profile_validation")->payload);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    g_cfg.unifi_cfg.apply_method = UNIFI_APPLY_IPC;

    /* SSH connect failure */
    mock_mqtt_reset();
    g_mock_ssh.create_succeeds = false;
    command_validate_profile(&g_ctx, "PRESS", 5);
    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_SSH_CONNECTION_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
    g_mock_ssh.create_succeeds = true;

    /* No last_applied.json -> unknown */
    mock_mqtt_reset();
    command_validate_profile(&g_ctx, "PRESS", 5);
    TEST_ASSERT_EQUAL_STRING("unknown", mock_mqtt_find_last_publish("/profile_validation")->payload);

    /* Apply preset first, then validate -> match */
    command_set_preset(&g_ctx, "Christmas", 9);
    mock_mqtt_reset();
    command_validate_profile(&g_ctx, "PRESS", 5);
    TEST_ASSERT_EQUAL_STRING("match", mock_mqtt_find_last_publish("/profile_validation")->payload);

    /* Device configuration drifts -> mismatch */
    mock_mqtt_reset();
    g_ipc_val_lcm = "[{\"guiId\":\"WELCOME\",\"file\":\"other.png\",\"count\":10,\"durationMs\":1000,\"enable\":true,\"loop\":true}]";
    command_validate_profile(&g_ctx, "PRESS", 5);
    TEST_ASSERT_EQUAL_STRING("mismatch", mock_mqtt_find_last_publish("/profile_validation")->payload);

    /* Fetch failure -> unknown */
    mock_mqtt_reset();
    g_fail_fetch = true;
    command_validate_profile(&g_ctx, "PRESS", 5);
    TEST_ASSERT_EQUAL_STRING("unknown", mock_mqtt_find_last_publish("/profile_validation")->payload);
}

void test_command_reapply_last_profile_preset_test_and_custom(void) {
    /* Missing state file */
    command_reapply_last_profile(&g_ctx, "PRESS", 5);
    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_STATE_FILE_READ_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    /* Reapply preset */
    command_set_preset(&g_ctx, "Christmas", 9);
    mock_mqtt_reset();
    command_reapply_last_profile(&g_ctx, "PRESS", 5);
    TEST_ASSERT_EQUAL_STRING("Christmas", mock_mqtt_find_last_publish("/last_applied_profile")->payload);

    /* Reapply test-config */
    command_test_config(&g_ctx, "PRESS", 5);
    mock_mqtt_reset();
    command_reapply_last_profile(&g_ctx, "PRESS", 5);
    TEST_ASSERT_EQUAL_STRING("test-config", mock_mqtt_find_last_publish("/last_applied_profile")->payload);

    /* Reapply custom */
    command_apply_custom(&g_ctx, "my_custom", 9);
    mock_mqtt_reset();
    command_reapply_last_profile(&g_ctx, "PRESS", 5);
    TEST_ASSERT_EQUAL_STRING("my_custom", mock_mqtt_find_last_publish("/last_applied_profile")->payload);
}

void test_defect1_command_set_preset_does_not_report_success_on_apply_failure(void) {
    g_cmd_lcm_ipc_rc = 1;
    command_set_preset(&g_ctx, "Christmas", 9);

    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    TEST_ASSERT_NULL(mock_mqtt_find_last_publish("/last_applied_profile"));
    TEST_ASSERT_NULL(mock_mqtt_find_last_publish("/preset/selected"));

    char state_file[PATH_MAX];
    snprintf(state_file, sizeof(state_file), "%s/last_applied.json", g_state_dir);
    TEST_ASSERT_FALSE(utils_file_exists(state_file));

    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_APPLY_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    /* Retry after resolving failure succeeds and persists state */
    mock_mqtt_reset();
    g_cmd_lcm_ipc_rc = 0;
    command_set_preset(&g_ctx, "Christmas", 9);
    TEST_ASSERT_EQUAL_STRING("Christmas", mock_mqtt_find_last_publish("/last_applied_profile")->payload);
    TEST_ASSERT_TRUE(utils_file_exists(state_file));
}

void test_defect1_command_apply_custom_does_not_report_success_on_staging_failure(void) {
    g_cmd_fail_upload_idx = 4; /* lcm_ipc_msg.json staging upload failure */
    command_apply_custom(&g_ctx, "my_custom", 9);

    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    TEST_ASSERT_NULL(mock_mqtt_find_last_publish("/last_applied_profile"));

    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_UPLOAD_TRANSFER_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
}

void test_defect1_command_test_config_does_not_report_success_on_failure(void) {
    g_cmd_lcm_ipc_rc = 1;
    command_test_config(&g_ctx, "PRESS", 5);

    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    TEST_ASSERT_NULL(mock_mqtt_find_last_publish("/last_applied_profile"));

    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_APPLY_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
}

void test_defect3_command_handlers_preserve_specific_apply_error_codes(void) {
    /* IPC permission denied */
    g_cfg.unifi_cfg.apply_method = UNIFI_APPLY_IPC;
    g_cmd_apply_script_exit = 13;
    g_cmd_apply_script_stderr = "ERROR step=move_anim rc=13\n";
    command_set_preset(&g_ctx, "Christmas", 9);
    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_APPLY_PERMISSION_DENIED, cJSON_GetObjectItem(err, "code")->valueint);
    TEST_ASSERT_EQUAL_STRING("ERROR_PROFILE_APPLY_PERMISSION_DENIED", cJSON_GetObjectItem(err, "name")->valuestring);
    cJSON_Delete(err);

    /* IPC remote disk full */
    mock_mqtt_reset();
    g_cmd_apply_script_exit = 28;
    g_cmd_apply_script_stderr = "ERROR step=move_snd rc=28\n";
    command_set_preset(&g_ctx, "Christmas", 9);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_REMOTE_DISK_FULL, cJSON_GetObjectItem(err, "code")->valueint);
    TEST_ASSERT_EQUAL_STRING("ERROR_REMOTE_DISK_FULL", cJSON_GetObjectItem(err, "name")->valuestring);
    cJSON_Delete(err);

    /* Legacy service restart failure */
    mock_mqtt_reset();
    g_cfg.unifi_cfg.apply_method = UNIFI_APPLY_LEGACY;
    g_cmd_apply_script_exit = 210;
    g_cmd_apply_script_stderr = "ERROR step=restart_services rc=210\n";
    command_set_preset(&g_ctx, "Christmas", 9);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_APPLY_RESTART_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    TEST_ASSERT_EQUAL_STRING("ERROR_PROFILE_APPLY_RESTART_FAILED", cJSON_GetObjectItem(err, "name")->valuestring);
    cJSON_Delete(err);
}

static void assert_ha_ssh_timeout_error_and_idle(void) {
    const mock_mqtt_publish_t *status_pub = mock_mqtt_find_last_publish("/status");
    TEST_ASSERT_NOT_NULL(status_pub);
    TEST_ASSERT_EQUAL_STRING("idle", status_pub->payload);

    const mock_mqtt_publish_t *err_pub = mock_mqtt_find_last_publish("/last_error");
    TEST_ASSERT_NOT_NULL(err_pub);
    cJSON *err = cJSON_Parse(err_pub->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_SSH_CONNECTION_TIMEOUT, cJSON_GetObjectItem(err, "code")->valueint);
    TEST_ASSERT_EQUAL_STRING("ERROR_SSH_CONNECTION_TIMEOUT", cJSON_GetObjectItem(err, "name")->valuestring);
    TEST_ASSERT_NOT_NULL(strstr(cJSON_GetObjectItem(err, "message")->valuestring, "timed out after 10s"));
    cJSON_Delete(err);
}

void test_command_ssh_timeout_propagates_error_and_recovers_status_all_workflows(void) {
    g_mock_ssh.create_succeeds = false;
    g_mock_ssh.create_error = error_create(
        ERROR_SSH_CONNECTION_TIMEOUT,
        "TCP connection to 192.168.1.50:22 timed out after 10s"
    );

    /* 1. command_set_preset */
    mock_mqtt_reset();
    command_set_preset(&g_ctx, "Christmas", 9);
    assert_ha_ssh_timeout_error_and_idle();
    TEST_ASSERT_NULL(mock_mqtt_find_last_publish("/last_applied_profile"));

    /* 2. command_apply_custom */
    mock_mqtt_reset();
    command_apply_custom(&g_ctx, "my_custom", 9);
    assert_ha_ssh_timeout_error_and_idle();
    TEST_ASSERT_NULL(mock_mqtt_find_last_publish("/last_applied_profile"));

    /* 3. command_download_assets */
    mock_mqtt_reset();
    command_download_assets(&g_ctx, "PRESS", 5);
    assert_ha_ssh_timeout_error_and_idle();

    /* 4. command_test_config */
    mock_mqtt_reset();
    command_test_config(&g_ctx, "PRESS", 5);
    assert_ha_ssh_timeout_error_and_idle();
    TEST_ASSERT_NULL(mock_mqtt_find_last_publish("/last_applied_profile"));

    /* 5. command_play_sfx_preset */
    mock_mqtt_reset();
    command_play_sfx_preset(&g_ctx, "Chime", 5);
    assert_ha_ssh_timeout_error_and_idle();
    const mock_mqtt_publish_t *sfx_sel = mock_mqtt_find_last_publish("/sfxpreset/selected");
    TEST_ASSERT_NOT_NULL(sfx_sel);
    TEST_ASSERT_EQUAL_STRING("none", sfx_sel->payload);

    /* 6. command_validate_profile */
    mock_mqtt_reset();
    command_validate_profile(&g_ctx, "PRESS", 5);
    assert_ha_ssh_timeout_error_and_idle();
    const mock_mqtt_publish_t *val_pub = mock_mqtt_find_last_publish("/profile_validation");
    TEST_ASSERT_NOT_NULL(val_pub);
    TEST_ASSERT_EQUAL_STRING("unknown", val_pub->payload);

    /* 7. command_reapply_last_profile (after saving a valid prior state) */
    g_mock_ssh.create_succeeds = true;
    command_set_preset(&g_ctx, "Christmas", 9);

    mock_mqtt_reset();
    g_mock_ssh.create_succeeds = false;
    g_mock_ssh.create_error = error_create(
        ERROR_SSH_CONNECTION_TIMEOUT,
        "TCP connection to 192.168.1.50:22 timed out after 10s"
    );
    command_reapply_last_profile(&g_ctx, "PRESS", 5);
    assert_ha_ssh_timeout_error_and_idle();
}

void test_command_retry_succeeds_after_ssh_timeout(void) {
    char state_file[PATH_MAX];
    snprintf(state_file, sizeof(state_file), "%s/last_applied.json", g_state_dir);

    /* First attempt times out */
    g_mock_ssh.create_succeeds = false;
    g_mock_ssh.create_error = error_create(
        ERROR_SSH_CONNECTION_TIMEOUT,
        "TCP connection to 192.168.1.50:22 timed out after 10s"
    );
    command_set_preset(&g_ctx, "Christmas", 9);
    assert_ha_ssh_timeout_error_and_idle();
    TEST_ASSERT_FALSE(utils_file_exists(state_file));

    /* Subsequent attempt succeeds without restarting service */
    mock_mqtt_reset();
    g_mock_ssh.create_succeeds = true;
    command_set_preset(&g_ctx, "Christmas", 9);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    TEST_ASSERT_EQUAL_STRING("Christmas", mock_mqtt_find_last_publish("/last_applied_profile")->payload);
    TEST_ASSERT_TRUE(utils_file_exists(state_file));
    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_NONE, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
}

/* ===== Issue #11: Default assets & virtual Default profile command tests ===== */

static void setup_default_assets_dir_and_cfg(char *out_dir, size_t out_dir_len, bool welcome_en, bool ring_en) {
    snprintf(out_dir, out_dir_len, "%s/default-assets", g_profiles_dir);
    TEST_ASSERT_TRUE(utils_create_directory(out_dir));

    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/def-welcome.png", out_dir);
    TEST_ASSERT_TRUE(test_write_minimal_png(path));
    snprintf(path, sizeof(path), "%s/def-ring.ogg", out_dir);
    TEST_ASSERT_TRUE(test_write_minimal_ogg(path));

    g_cfg.default_assets_cfg.enabled = true;
    snprintf(g_cfg.default_assets_cfg.directory, sizeof(g_cfg.default_assets_cfg.directory), "%s", out_dir);
    g_cfg.default_assets_cfg.welcome.enabled = welcome_en;
    snprintf(g_cfg.default_assets_cfg.welcome.file, sizeof(g_cfg.default_assets_cfg.welcome.file), "def-welcome.png");
    g_cfg.default_assets_cfg.welcome.count = 5;
    g_cfg.default_assets_cfg.welcome.duration_ms = 2500;
    g_cfg.default_assets_cfg.welcome.loop = false;
    g_cfg.default_assets_cfg.ring_button.enabled = ring_en;
    snprintf(g_cfg.default_assets_cfg.ring_button.file, sizeof(g_cfg.default_assets_cfg.ring_button.file), "def-ring.ogg");
    g_cfg.default_assets_cfg.ring_button.repeat_times = 1;
    g_cfg.default_assets_cfg.ring_button.volume = 90;
}

void test_command_virtual_default_profile_apply_and_unavailable_rejection(void) {
    /* 1. Disabled feature -> requesting Default fails with ERROR_PROFILE_NOT_FOUND */
    mock_mqtt_reset();
    command_set_preset(&g_ctx, "Default", 7);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    TEST_ASSERT_NULL(mock_mqtt_find_last_publish("/last_applied_profile"));
    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_NOT_FOUND, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    /* 2. Enabled globally, neither asset enabled -> rejected cleanly */
    g_cfg.default_assets_cfg.enabled = true;
    mock_mqtt_reset();
    command_set_preset(&g_ctx, "Default", 7);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_NOT_FOUND, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    /* 3. Enabled with both default assets -> applies cleanly, persists isDefaultProfile=true */
    char def_dir[512];
    setup_default_assets_dir_and_cfg(def_dir, sizeof(def_dir), true, true);

    mock_mqtt_reset();
    mock_ssh_reset();
    g_mock_ssh.exec_cb = cmd_exec_cb;
    g_mock_ssh.upload_cb = cmd_upload_cb;
    g_mock_ssh.download_cb = cmd_download_cb;

    command_set_preset(&g_ctx, "Default", 7);
    TEST_ASSERT_NOT_NULL(mock_mqtt_find_last_publish("/status"));
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    TEST_ASSERT_NOT_NULL(mock_mqtt_find_last_publish("/last_applied_profile"));
    TEST_ASSERT_EQUAL_STRING("Default", mock_mqtt_find_last_publish("/last_applied_profile")->payload);
    TEST_ASSERT_NOT_NULL(mock_mqtt_find_last_publish("/preset/selected"));
    TEST_ASSERT_EQUAL_STRING("Default", mock_mqtt_find_last_publish("/preset/selected")->payload);
    TEST_ASSERT_NOT_NULL(mock_mqtt_find_last_publish("/custom/directory"));
    TEST_ASSERT_EQUAL_STRING("", mock_mqtt_find_last_publish("/custom/directory")->payload);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_NONE, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    TEST_ASSERT_NOT_NULL(strstr(g_mock_ssh.upload_locals[0], "/default-assets/def-welcome.png"));
    TEST_ASSERT_NOT_NULL(strstr(g_mock_ssh.upload_locals[2], "/default-assets/def-ring.ogg"));

    applied_state_t loaded = {0};
    TEST_ASSERT_EQUAL_INT(ERROR_NONE, state_load(&loaded, g_state_dir));
    TEST_ASSERT_EQUAL_STRING("Default", loaded.profile_name);
    TEST_ASSERT_TRUE(loaded.is_preset);
    TEST_ASSERT_TRUE(loaded.is_default_profile);
    state_applied_free(&loaded);
}

void test_command_automatic_default_substitution_across_preset_custom_and_test_config(void) {
    char def_dir[512];
    setup_default_assets_dir_and_cfg(def_dir, sizeof(def_dir), true, true);

    /* Rewrite christmas preset to enable welcome ONLY (ringButton disabled) */
    char dir[PATH_MAX];
    snprintf(dir, sizeof(dir), "%s/christmas", g_profiles_dir);
    TEST_ASSERT_TRUE(test_create_valid_profile_dir(dir, "anim.png", "ring.ogg", true, false));

    /* 1. Preset applies profile image + default sound, retains "Christmas" identity */
    mock_mqtt_reset();
    mock_ssh_reset();
    g_mock_ssh.exec_cb = cmd_exec_cb;
    g_mock_ssh.upload_cb = cmd_upload_cb;
    g_mock_ssh.download_cb = cmd_download_cb;
    command_set_preset(&g_ctx, "Christmas", 9);

    TEST_ASSERT_EQUAL_STRING("Christmas", mock_mqtt_find_last_publish("/last_applied_profile")->payload);
    TEST_ASSERT_EQUAL_STRING("Christmas", mock_mqtt_find_last_publish("/preset/selected")->payload);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    TEST_ASSERT_NOT_NULL(strstr(g_mock_ssh.upload_locals[0], "/christmas/anim.png"));
    TEST_ASSERT_NOT_NULL(strstr(g_mock_ssh.upload_locals[2], "/default-assets/def-ring.ogg"));

    applied_state_t loaded = {0};
    TEST_ASSERT_EQUAL_INT(ERROR_NONE, state_load(&loaded, g_state_dir));
    TEST_ASSERT_EQUAL_STRING("Christmas", loaded.profile_name);
    TEST_ASSERT_FALSE(loaded.is_default_profile);
    state_applied_free(&loaded);

    /* 2. Custom directory with sound ONLY -> uses default welcome + custom sound, retains "my_custom" identity */
    snprintf(dir, sizeof(dir), "%s/my_custom", g_profiles_dir);
    TEST_ASSERT_TRUE(test_create_valid_profile_dir(dir, "anim.png", "ring.ogg", false, true));

    mock_mqtt_reset();
    mock_ssh_reset();
    g_mock_ssh.exec_cb = cmd_exec_cb;
    g_mock_ssh.upload_cb = cmd_upload_cb;
    g_mock_ssh.download_cb = cmd_download_cb;
    command_apply_custom(&g_ctx, "my_custom", 9);

    TEST_ASSERT_EQUAL_STRING("my_custom", mock_mqtt_find_last_publish("/last_applied_profile")->payload);
    TEST_ASSERT_EQUAL_STRING("none", mock_mqtt_find_last_publish("/preset/selected")->payload);
    TEST_ASSERT_NOT_NULL(strstr(g_mock_ssh.upload_locals[0], "/default-assets/def-welcome.png"));
    TEST_ASSERT_NOT_NULL(strstr(g_mock_ssh.upload_locals[2], "/my_custom/ring.ogg"));

    /* 3. Test config with both disabled -> uses both defaults, retains "test-config" identity */
    snprintf(dir, sizeof(dir), "%s/test-profile", g_tmp_dir);
    TEST_ASSERT_TRUE(test_create_valid_profile_dir(dir, "anim.png", "ring.ogg", false, false));

    mock_mqtt_reset();
    mock_ssh_reset();
    g_mock_ssh.exec_cb = cmd_exec_cb;
    g_mock_ssh.upload_cb = cmd_upload_cb;
    g_mock_ssh.download_cb = cmd_download_cb;
    command_test_config(&g_ctx, "PRESS", 5);

    TEST_ASSERT_EQUAL_STRING("test-config", mock_mqtt_find_last_publish("/last_applied_profile")->payload);
    TEST_ASSERT_NOT_NULL(strstr(g_mock_ssh.upload_locals[0], "/default-assets/def-welcome.png"));
    TEST_ASSERT_NOT_NULL(strstr(g_mock_ssh.upload_locals[2], "/default-assets/def-ring.ogg"));
}

void test_command_reapply_default_profile_and_conflict_after_disabling(void) {
    char def_dir[512];
    setup_default_assets_dir_and_cfg(def_dir, sizeof(def_dir), true, true);

    /* 1. Apply virtual Default profile */
    command_set_preset(&g_ctx, "Default", 7);

    /* 2. Update default welcome file to a new asset and reapply -> uses updated default */
    char new_png[PATH_MAX];
    snprintf(new_png, sizeof(new_png), "%s/def-welcome-v2.png", def_dir);
    TEST_ASSERT_TRUE(test_write_minimal_png(new_png));
    snprintf(g_cfg.default_assets_cfg.welcome.file, sizeof(g_cfg.default_assets_cfg.welcome.file), "def-welcome-v2.png");

    mock_mqtt_reset();
    mock_ssh_reset();
    g_mock_ssh.exec_cb = cmd_exec_cb;
    g_mock_ssh.upload_cb = cmd_upload_cb;
    g_mock_ssh.download_cb = cmd_download_cb;
    command_reapply_last_profile(&g_ctx, "PRESS", 5);

    TEST_ASSERT_EQUAL_STRING("Default", mock_mqtt_find_last_publish("/last_applied_profile")->payload);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    TEST_ASSERT_NOT_NULL(strstr(g_mock_ssh.upload_locals[0], "/default-assets/def-welcome-v2.png"));

    /* 3. Disable defaultAssets AND add a user-defined preset named "Default" -> reapply MUST reject, not confuse! */
    g_cfg.default_assets_cfg.enabled = false;
    char user_def_dir[PATH_MAX];
    snprintf(user_def_dir, sizeof(user_def_dir), "%s/user_default", g_profiles_dir);
    TEST_ASSERT_TRUE(test_create_valid_profile_dir(user_def_dir, "anim.png", "ring.ogg", true, true));

    profiles_repo_shutdown();
    free(g_cfg.preset_cfg.items[0].display_name);
    free(g_cfg.preset_cfg.items[0].key_name);
    free(g_cfg.preset_cfg.items[0].directory);
    g_cfg.preset_cfg.items[0].display_name = strdup("Default");
    g_cfg.preset_cfg.items[0].key_name = strdup("default");
    g_cfg.preset_cfg.items[0].directory = strdup("user_default");
    TEST_ASSERT_TRUE(profiles_repo_init(g_profiles_dir, &g_cfg.preset_cfg));

    mock_mqtt_reset();
    mock_ssh_reset();
    g_mock_ssh.exec_cb = cmd_exec_cb;
    g_mock_ssh.upload_cb = cmd_upload_cb;
    g_mock_ssh.download_cb = cmd_download_cb;
    command_reapply_last_profile(&g_ctx, "PRESS", 5);

    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    TEST_ASSERT_EQUAL_UINT(0, g_mock_ssh.create_calls); /* never connected or applied unintended preset */
    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_NOT_FOUND, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    /* 4. Selecting the user-defined "Default" preset explicitly while feature is disabled works normally! */
    mock_mqtt_reset();
    command_set_preset(&g_ctx, "Default", 7);
    TEST_ASSERT_EQUAL_STRING("Default", mock_mqtt_find_last_publish("/last_applied_profile")->payload);
    TEST_ASSERT_NOT_NULL(strstr(g_mock_ssh.upload_locals[0], "/user_default/anim.png"));

    applied_state_t loaded = {0};
    TEST_ASSERT_EQUAL_INT(ERROR_NONE, state_load(&loaded, g_state_dir));
    TEST_ASSERT_FALSE(loaded.is_default_profile);
    state_applied_free(&loaded);
}

void test_command_default_asset_failure_preserves_state_and_allows_retry(void) {
    /* First apply valid Christmas preset */
    command_set_preset(&g_ctx, "Christmas", 9);

    /* Enable defaults pointing to missing welcome asset */
    char def_dir[512];
    snprintf(def_dir, sizeof(def_dir), "%s/def_fail", g_profiles_dir);
    TEST_ASSERT_TRUE(utils_create_directory(def_dir));

    g_cfg.default_assets_cfg.enabled = true;
    snprintf(g_cfg.default_assets_cfg.directory, sizeof(g_cfg.default_assets_cfg.directory), "%s", def_dir);
    g_cfg.default_assets_cfg.welcome.enabled = true;
    snprintf(g_cfg.default_assets_cfg.welcome.file, sizeof(g_cfg.default_assets_cfg.welcome.file), "def.png");
    g_cfg.default_assets_cfg.welcome.count = 1;
    g_cfg.default_assets_cfg.welcome.duration_ms = 3000;

    mock_mqtt_reset();
    mock_ssh_reset();
    g_mock_ssh.exec_cb = cmd_exec_cb;
    g_mock_ssh.upload_cb = cmd_upload_cb;
    g_mock_ssh.download_cb = cmd_download_cb;

    command_set_preset(&g_ctx, "Default", 7);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    TEST_ASSERT_NULL(mock_mqtt_find_last_publish("/last_applied_profile"));
    TEST_ASSERT_EQUAL_UINT(0, g_mock_ssh.create_calls); /* failed local validation before SSH */
    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_FILE_NOT_FOUND, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    /* Previous successful persisted state ("Christmas") is preserved */
    applied_state_t loaded = {0};
    TEST_ASSERT_EQUAL_INT(ERROR_NONE, state_load(&loaded, g_state_dir));
    TEST_ASSERT_EQUAL_STRING("Christmas", loaded.profile_name);
    TEST_ASSERT_FALSE(loaded.is_default_profile);
    state_applied_free(&loaded);

    /* Place valid asset and retry without restart -> succeeds */
    char fpath[PATH_MAX];
    snprintf(fpath, sizeof(fpath), "%s/def.png", def_dir);
    TEST_ASSERT_TRUE(test_write_minimal_png(fpath));

    mock_mqtt_reset();
    command_set_preset(&g_ctx, "Default", 7);
    TEST_ASSERT_EQUAL_STRING("Default", mock_mqtt_find_last_publish("/last_applied_profile")->payload);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_EQUAL_INT(ERROR_NONE, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
}

void test_command_play_sfx_preset_guards_and_missing_preset_recovery(void) {
    /* Invalid args ignored with zero MQTT publishes */
    command_play_sfx_preset(NULL, "Chime", 5);
    mqtt_router_ctx_t no_sfx_ctx = g_ctx;
    no_sfx_ctx.sfx_ctx = NULL;
    command_play_sfx_preset(&no_sfx_ctx, "Chime", 5);
    command_play_sfx_preset(&g_ctx, NULL, 5);
    command_play_sfx_preset(&g_ctx, "Chime", 0);
    TEST_ASSERT_EQUAL_UINT(0, g_mock_mqtt.publish_count);

    /* Missing SFX preset must report ERROR_SFX_PRESET_NOT_FOUND and reset status/selection */
    command_play_sfx_preset(&g_ctx, "DoesNotExist", 12);
    const mock_mqtt_publish_t *status_pub = mock_mqtt_find_last_publish("/status");
    TEST_ASSERT_NOT_NULL(status_pub);
    TEST_ASSERT_EQUAL_STRING("idle", status_pub->payload);

    const mock_mqtt_publish_t *sfx_pub = mock_mqtt_find_last_publish("/sfxpreset/selected");
    TEST_ASSERT_NOT_NULL(sfx_pub);
    TEST_ASSERT_EQUAL_STRING("none", sfx_pub->payload);

    const mock_mqtt_publish_t *err_pub = mock_mqtt_find_last_publish("/last_error");
    TEST_ASSERT_NOT_NULL(err_pub);
    cJSON *err = cJSON_Parse(err_pub->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_SFX_PRESET_NOT_FOUND, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
}

void test_command_validate_profile_guards_and_parse_failure_error(void) {
    /* NULL ctx and NULL unifi_cfg ignored with zero MQTT publishes */
    command_validate_profile(NULL, "PRESS", 5);
    mqtt_router_ctx_t no_unifi_ctx = g_ctx;
    no_unifi_ctx.unifi_cfg = NULL;
    command_validate_profile(&no_unifi_ctx, "PRESS", 5);
    TEST_ASSERT_EQUAL_UINT(0, g_mock_mqtt.publish_count);

    /* Malformed IPC JSON must publish ERROR_STATE_PARSE_FAILED (not 0), "unknown", and "idle" */
    g_ipc_val_lcm = "{bad json";
    command_validate_profile(&g_ctx, "PRESS", 5);

    const mock_mqtt_publish_t *status_pub = mock_mqtt_find_last_publish("/status");
    TEST_ASSERT_NOT_NULL(status_pub);
    TEST_ASSERT_EQUAL_STRING("idle", status_pub->payload);

    const mock_mqtt_publish_t *val_pub = mock_mqtt_find_last_publish("/profile_validation");
    TEST_ASSERT_NOT_NULL(val_pub);
    TEST_ASSERT_EQUAL_STRING("unknown", val_pub->payload);

    const mock_mqtt_publish_t *err_pub = mock_mqtt_find_last_publish("/last_error");
    TEST_ASSERT_NOT_NULL(err_pub);
    cJSON *err = cJSON_Parse(err_pub->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_STATE_PARSE_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
}

void test_command_download_assets_temp_dir_and_rename_failure_recovery(void) {
    /* 1. Temp-dir creation failure (repo uninitialized): must abort before SSH, skip last_download, set idle */
    profiles_repo_shutdown();
    mock_mqtt_reset();
    mock_ssh_reset();
    g_mock_ssh.exec_cb = cmd_exec_cb;
    g_mock_ssh.upload_cb = cmd_upload_cb;
    g_mock_ssh.download_cb = cmd_download_cb;

    command_download_assets(&g_ctx, "PRESS", 5);

    TEST_ASSERT_EQUAL_UINT(0, g_mock_ssh.create_calls);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    TEST_ASSERT_NULL(mock_mqtt_find_last_publish("/last_download/time/state"));
    TEST_ASSERT_NULL(mock_mqtt_find_last_publish("/last_download/time/attributes"));
    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_DOWNLOAD_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    /* 2. Complete-download rename failure (blocking file at <profiles>/downloads): skip last_download, set idle */
    TEST_ASSERT_TRUE(profiles_repo_init(g_profiles_dir, &g_cfg.preset_cfg));
    char blocker[PATH_MAX];
    snprintf(blocker, sizeof(blocker), "%s/downloads", g_profiles_dir);
    TEST_ASSERT_TRUE(test_write_text(blocker, "not a directory"));

    mock_mqtt_reset();
    command_download_assets(&g_ctx, "PRESS", 5);

    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    TEST_ASSERT_NULL(mock_mqtt_find_last_publish("/last_download/time/state"));
    TEST_ASSERT_NULL(mock_mqtt_find_last_publish("/last_download/time/attributes"));
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_DOWNLOAD_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
    TEST_ASSERT_EQUAL_INT(0, remove(blocker));

    /* 3. Partial-download rename failure (blocking file at <profiles>/partial): skip last_download, set idle */
    snprintf(blocker, sizeof(blocker), "%s/partial", g_profiles_dir);
    TEST_ASSERT_TRUE(test_write_text(blocker, "not a directory"));

    mock_mqtt_reset();
    g_fail_download = true;
    command_download_assets(&g_ctx, "PRESS", 5);

    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    TEST_ASSERT_NULL(mock_mqtt_find_last_publish("/last_download/time/state"));
    TEST_ASSERT_NULL(mock_mqtt_find_last_publish("/last_download/time/attributes"));
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_DOWNLOAD_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
    TEST_ASSERT_EQUAL_INT(0, remove(blocker));
}

void test_command_apply_custom_honors_profiles_dir_regardless_of_cwd(void) {
    /* Create an isolated working directory containing NO ./profiles folder */
    char other_cwd[PATH_MAX];
    snprintf(other_cwd, sizeof(other_cwd), "%s/other_cwd", g_tmp_dir);
    TEST_ASSERT_TRUE(utils_create_directory(other_cwd));
    TEST_ASSERT_EQUAL_INT(0, chdir(other_cwd));

    mock_mqtt_reset();
    mock_ssh_reset();
    g_mock_ssh.exec_cb = cmd_exec_cb;
    g_mock_ssh.upload_cb = cmd_upload_cb;
    g_mock_ssh.download_cb = cmd_download_cb;

    command_apply_custom(&g_ctx, "my_custom", 9);

    TEST_ASSERT_EQUAL_INT(0, chdir(g_tmp_dir));

    const mock_mqtt_publish_t *applied = mock_mqtt_find_last_publish("/last_applied_profile");
    TEST_ASSERT_NOT_NULL(applied);
    TEST_ASSERT_EQUAL_STRING("my_custom", applied->payload);
    TEST_ASSERT_EQUAL_STRING("none", mock_mqtt_find_last_publish("/preset/selected")->payload);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_NONE, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
}

void test_command_apply_custom_rejects_traversal_nul_and_symlinks(void) {
    /* First apply valid Christmas preset so persisted state exists */
    command_set_preset(&g_ctx, "Christmas", 9);
    TEST_ASSERT_EQUAL_STRING("Christmas", mock_mqtt_find_last_publish("/last_applied_profile")->payload);

    /* Create a symlink inside g_profiles_dir pointing outside to sibling test-profile */
    char sym_dir[PATH_MAX];
    char outside_target[PATH_MAX];
    snprintf(sym_dir, sizeof(sym_dir), "%s/symlink_escape", g_profiles_dir);
    snprintf(outside_target, sizeof(outside_target), "%s/test-profile", g_tmp_dir);
    TEST_ASSERT_EQUAL_INT(0, symlink(outside_target, sym_dir));

    static const char *bad_payloads[] = {
        "../test-profile",
        "../../etc",
        "a/b",
        ".state",
        "/tmp",
        "a\\b",
        "trailing.",
        "symlink_escape"
    };

    for (size_t i = 0; i < sizeof(bad_payloads) / sizeof(bad_payloads[0]); i++) {
        mock_mqtt_reset();
        mock_ssh_reset();
        g_mock_ssh.exec_cb = cmd_exec_cb;
        g_mock_ssh.upload_cb = cmd_upload_cb;
        g_mock_ssh.download_cb = cmd_download_cb;

        command_apply_custom(&g_ctx, bad_payloads[i], strlen(bad_payloads[i]));

        TEST_ASSERT_EQUAL_UINT_MESSAGE(0, g_mock_ssh.create_calls, bad_payloads[i]);
        TEST_ASSERT_NULL_MESSAGE(mock_mqtt_find_last_publish("/last_applied_profile"), bad_payloads[i]);
        TEST_ASSERT_EQUAL_STRING_MESSAGE("idle", mock_mqtt_find_last_publish("/status")->payload, bad_payloads[i]);
        const mock_mqtt_publish_t *err_pub = mock_mqtt_find_last_publish("/last_error");
        TEST_ASSERT_NOT_NULL_MESSAGE(err_pub, bad_payloads[i]);
        cJSON *err = cJSON_Parse(err_pub->payload);
        TEST_ASSERT_NOT_NULL(err);
        TEST_ASSERT_EQUAL_INT_MESSAGE(ERROR_PROFILE_INVALID, cJSON_GetObjectItem(err, "code")->valueint, bad_payloads[i]);
        cJSON_Delete(err);
    }

    /* Embedded NUL in MQTT payload must be rejected without truncation */
    const char embedded_nul[] = "my_custom\0../test-profile";
    mock_mqtt_reset();
    mock_ssh_reset();
    command_apply_custom(&g_ctx, embedded_nul, sizeof(embedded_nul) - 1);
    TEST_ASSERT_EQUAL_UINT(0, g_mock_ssh.create_calls);
    TEST_ASSERT_NULL(mock_mqtt_find_last_publish("/last_applied_profile"));
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_INVALID, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    /* Overlong payload (> 255 bytes) must be rejected */
    char long_payload[300];
    memset(long_payload, 'a', sizeof(long_payload));
    mock_mqtt_reset();
    mock_ssh_reset();
    command_apply_custom(&g_ctx, long_payload, sizeof(long_payload));
    TEST_ASSERT_EQUAL_UINT(0, g_mock_ssh.create_calls);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_INVALID, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    /* Persisted state must remain intact ("Christmas") */
    applied_state_t st = {0};
    TEST_ASSERT_EQUAL_INT(ERROR_NONE, state_load(&st, g_state_dir));
    TEST_ASSERT_EQUAL_STRING("Christmas", st.profile_name);
    state_applied_free(&st);

    /* Valid non-existent single-segment directory still reports ERROR_PROFILE_NOT_FOUND */
    mock_mqtt_reset();
    mock_ssh_reset();
    command_apply_custom(&g_ctx, "does_not_exist_yet", 18);
    TEST_ASSERT_EQUAL_UINT(0, g_mock_ssh.create_calls);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_NOT_FOUND, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    /* Subsequent valid custom profile apply still recovers cleanly */
    mock_mqtt_reset();
    mock_ssh_reset();
    g_mock_ssh.exec_cb = cmd_exec_cb;
    g_mock_ssh.upload_cb = cmd_upload_cb;
    g_mock_ssh.download_cb = cmd_download_cb;
    command_apply_custom(&g_ctx, "my_custom", 9);
    TEST_ASSERT_EQUAL_STRING("my_custom", mock_mqtt_find_last_publish("/last_applied_profile")->payload);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
}

void test_command_apply_custom_rejects_symlink_profile_json_and_assets(void) {
    /* 1. Symlinked profile.json pointing outside profile dir */
    char sym_json_dir[512];
    char sym_json_path[PATH_MAX];
    char target_json[PATH_MAX];
    snprintf(sym_json_dir, sizeof(sym_json_dir), "%s/sym_json", g_profiles_dir);
    snprintf(sym_json_path, sizeof(sym_json_path), "%s/profile.json", sym_json_dir);
    snprintf(target_json, sizeof(target_json), "%s/test-profile/profile.json", g_tmp_dir);
    TEST_ASSERT_TRUE(utils_create_directory(sym_json_dir));
    TEST_ASSERT_EQUAL_INT(0, symlink(target_json, sym_json_path));

    mock_mqtt_reset();
    mock_ssh_reset();
    command_apply_custom(&g_ctx, "sym_json", 8);
    TEST_ASSERT_EQUAL_UINT(0, g_mock_ssh.create_calls);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_PROFILE_INVALID, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    /* 2. Symlinked asset file pointing outside profile dir */
    char sym_asset_dir[512];
    char asset_link[PATH_MAX];
    char target_png[PATH_MAX];
    snprintf(sym_asset_dir, sizeof(sym_asset_dir), "%s/sym_asset", g_profiles_dir);
    TEST_ASSERT_TRUE(test_create_valid_profile_dir(sym_asset_dir, "anim.png", "ring.ogg", true, true));
    snprintf(asset_link, sizeof(asset_link), "%s/anim.png", sym_asset_dir);
    snprintf(target_png, sizeof(target_png), "%s/test-profile/anim.png", g_tmp_dir);
    TEST_ASSERT_EQUAL_INT(0, remove(asset_link));
    TEST_ASSERT_EQUAL_INT(0, symlink(target_png, asset_link));

    mock_mqtt_reset();
    mock_ssh_reset();
    command_apply_custom(&g_ctx, "sym_asset", 9);
    TEST_ASSERT_EQUAL_UINT(0, g_mock_ssh.create_calls);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_FILE_TYPE_INVALID, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
}

void test_command_malformed_ipc_response_and_corrupted_state_recovery(void) {
    /* 1. Establish valid persisted state via Christmas preset */
    command_set_preset(&g_ctx, "Christmas", 9);
    TEST_ASSERT_EQUAL_STRING("Christmas", mock_mqtt_find_last_publish("/last_applied_profile")->payload);

    /* 2. Apply with malformed IPC response (missing "file" in customAnimations) -> ERROR_STATE_PARSE_FAILED, preserves prior state */
    mock_mqtt_reset();
    g_ipc_apply_lcm = "{\"response\":{\"payload\":{\"customAnimations\":[{\"guiId\":\"WELCOME\"}]}}}";
    command_apply_custom(&g_ctx, "my_custom", 9);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    cJSON *err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_STATE_PARSE_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    applied_state_t st = {0};
    TEST_ASSERT_EQUAL_INT(ERROR_NONE, state_load(&st, g_state_dir));
    TEST_ASSERT_EQUAL_STRING("Christmas", st.profile_name);
    state_applied_free(&st);

    /* 3. Validate with malformed IPC sound response (missing "soundStateName") -> ERROR_STATE_PARSE_FAILED + "unknown" */
    mock_mqtt_reset();
    g_ipc_val_snd = "[{\"file\":\"ring.ogg\"}]";
    command_validate_profile(&g_ctx, "PRESS", 5);
    TEST_ASSERT_EQUAL_STRING("unknown", mock_mqtt_find_last_publish("/profile_validation")->payload);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_STATE_PARSE_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);

    /* Restore valid IPC mock responses */
    g_ipc_apply_lcm = "{\"response\":{\"payload\":{\"customAnimations\":[{\"guiId\":\"WELCOME\",\"file\":\"anim.png\",\"count\":10,\"durationMs\":1000,\"enable\":true,\"loop\":true}]}}}";
    g_ipc_val_snd = "[{\"soundStateName\":\"RING_BUTTON_PRESSED\",\"file\":\"ring.ogg\",\"repeatTimes\":1,\"volume\":85,\"enable\":true}]";

    /* 4. Corrupted persisted last_applied.json missing "hash" -> validate returns "unknown" cleanly */
    char state_path[PATH_MAX];
    snprintf(state_path, sizeof(state_path), "%s/last_applied.json", g_state_dir);
    TEST_ASSERT_TRUE(test_write_text(state_path, "{\"profileName\":\"Christmas\",\"applyMethod\":\"ipc\"}"));
    mock_mqtt_reset();
    command_validate_profile(&g_ctx, "PRESS", 5);
    TEST_ASSERT_EQUAL_STRING("unknown", mock_mqtt_find_last_publish("/profile_validation")->payload);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);

    /* 5. Corrupted persisted last_applied.json missing "profileName" -> reapply returns ERROR_STATE_PARSE_FAILED cleanly */
    TEST_ASSERT_TRUE(test_write_text(state_path, "{}"));
    mock_mqtt_reset();
    command_reapply_last_profile(&g_ctx, "PRESS", 5);
    TEST_ASSERT_EQUAL_STRING("idle", mock_mqtt_find_last_publish("/status")->payload);
    err = cJSON_Parse(mock_mqtt_find_last_publish("/last_error")->payload);
    TEST_ASSERT_NOT_NULL(err);
    TEST_ASSERT_EQUAL_INT(ERROR_STATE_PARSE_FAILED, cJSON_GetObjectItem(err, "code")->valueint);
    cJSON_Delete(err);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_command_set_preset_success_and_errors);
    RUN_TEST(test_command_apply_custom_success_and_missing_dir);
    RUN_TEST(test_command_download_assets_success_and_partial);
    RUN_TEST(test_command_test_config_success);
    RUN_TEST(test_command_play_sfx_preset_success_and_not_found);
    RUN_TEST(test_command_validate_profile_legacy_match_mismatch_and_unknown);
    RUN_TEST(test_command_reapply_last_profile_preset_test_and_custom);

    /* Defect 1 & 3 regression tests */
    RUN_TEST(test_defect1_command_set_preset_does_not_report_success_on_apply_failure);
    RUN_TEST(test_defect1_command_apply_custom_does_not_report_success_on_staging_failure);
    RUN_TEST(test_defect1_command_test_config_does_not_report_success_on_failure);
    RUN_TEST(test_defect3_command_handlers_preserve_specific_apply_error_codes);

    /* Issue #47: SSH TCP connect timeout error propagation and status recovery */
    RUN_TEST(test_command_ssh_timeout_propagates_error_and_recovers_status_all_workflows);
    RUN_TEST(test_command_retry_succeeds_after_ssh_timeout);

    /* Issue #11: Default assets & virtual Default profile tests */
    RUN_TEST(test_command_virtual_default_profile_apply_and_unavailable_rejection);
    RUN_TEST(test_command_automatic_default_substitution_across_preset_custom_and_test_config);
    RUN_TEST(test_command_reapply_default_profile_and_conflict_after_disabling);
    RUN_TEST(test_command_default_asset_failure_preserves_state_and_allows_retry);

    /* Issue #56: Remaining command error handling & status recovery */
    RUN_TEST(test_command_play_sfx_preset_guards_and_missing_preset_recovery);
    RUN_TEST(test_command_validate_profile_guards_and_parse_failure_error);
    RUN_TEST(test_command_download_assets_temp_dir_and_rename_failure_recovery);

    /* Custom profile path resolution and symlink containment tests */
    RUN_TEST(test_command_apply_custom_honors_profiles_dir_regardless_of_cwd);
    RUN_TEST(test_command_apply_custom_rejects_traversal_nul_and_symlinks);
    RUN_TEST(test_command_apply_custom_rejects_symlink_profile_json_and_assets);

    /* Malformed IPC JSON and corrupted state recovery tests */
    RUN_TEST(test_command_malformed_ipc_response_and_corrupted_state_recovery);

    return UNITY_END();
}
