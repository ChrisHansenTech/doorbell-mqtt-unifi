#include "third_party/unity/unity.h"
#include "ssh_commands.h"

#include <string.h>

void setUp(void) {
}

void tearDown(void) {
}

void test_simple_ssh_command_builders(void) {
    char buf[512];
    char tiny[8];

    TEST_ASSERT_TRUE(ssh_cmd_mkdir(buf, sizeof(buf), "/tmp/test"));
    TEST_ASSERT_EQUAL_STRING("mkdir -p '/tmp/test'", buf);
    memset(tiny, 'Z', sizeof(tiny));
    TEST_ASSERT_FALSE(ssh_cmd_mkdir(tiny, sizeof(tiny), "/tmp/test"));
    TEST_ASSERT_EQUAL_CHAR('\0', tiny[0]);

    TEST_ASSERT_TRUE(ssh_cmd_mv(buf, sizeof(buf), "/tmp/a", "/tmp/b"));
    TEST_ASSERT_EQUAL_STRING("mv '/tmp/a' '/tmp/b'", buf);
    memset(tiny, 'Z', sizeof(tiny));
    TEST_ASSERT_FALSE(ssh_cmd_mv(tiny, sizeof(tiny), "/tmp/a", "/tmp/b"));
    TEST_ASSERT_EQUAL_CHAR('\0', tiny[0]);

    TEST_ASSERT_TRUE(ssh_cmd_reset_dir(buf, sizeof(buf), "/tmp/work"));
    TEST_ASSERT_EQUAL_STRING("rm -rf '/tmp/work' && mkdir -p '/tmp/work'", buf);
    memset(tiny, 'Z', sizeof(tiny));
    TEST_ASSERT_FALSE(ssh_cmd_reset_dir(tiny, sizeof(tiny), "/tmp/work"));
    TEST_ASSERT_EQUAL_CHAR('\0', tiny[0]);

    TEST_ASSERT_TRUE(ssh_cmd_restart_lcm(buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_STRING(CMD_RESTART_LCM, buf);
    memset(tiny, 'Z', sizeof(tiny));
    TEST_ASSERT_FALSE(ssh_cmd_restart_lcm(tiny, sizeof(tiny)));
    TEST_ASSERT_EQUAL_CHAR('\0', tiny[0]);

    char big[4096];
    TEST_ASSERT_TRUE(ssh_cmd_storage_guardrail(big, sizeof(big)));
    TEST_ASSERT_NOT_NULL(strstr(big, "projected_free_kb"));
    memset(tiny, 'Z', sizeof(tiny));
    TEST_ASSERT_FALSE(ssh_cmd_storage_guardrail(tiny, sizeof(tiny)));
    TEST_ASSERT_EQUAL_CHAR('\0', tiny[0]);

    TEST_ASSERT_TRUE(ssh_cmd_ipc_cli(buf, sizeof(buf), "ubnt_lcm_gui", "/tmp/msg.json"));
    TEST_ASSERT_EQUAL_STRING("ubnt_ipc_cli -T=ubnt_lcm_gui -f=ubnt_ipc_cli -M=/tmp/msg.json -r=1 -F=- -z", buf);
    memset(tiny, 'Z', sizeof(tiny));
    TEST_ASSERT_FALSE(ssh_cmd_ipc_cli(tiny, sizeof(tiny), "ubnt_lcm_gui", "/tmp/msg.json"));
    TEST_ASSERT_EQUAL_CHAR('\0', tiny[0]);

    TEST_ASSERT_TRUE(ssh_cmd_ipc_cli_cfg(buf, sizeof(buf), "ubnt_lcm_gui", "ChangeLcmGuiSettings", "customAnimations"));
    TEST_ASSERT_EQUAL_STRING("ubnt_ipc_cli -T=ubnt_lcm_gui -f=ubnt_ipc_cli -n=ChangeLcmGuiSettings -p=customAnimations -r=1 -F=- -z", buf);
    memset(tiny, 'Z', sizeof(tiny));
    TEST_ASSERT_FALSE(ssh_cmd_ipc_cli_cfg(tiny, sizeof(tiny), "ubnt_lcm_gui", "ChangeLcmGuiSettings", "customAnimations"));
    TEST_ASSERT_EQUAL_CHAR('\0', tiny[0]);

    TEST_ASSERT_TRUE(ssh_cmd_play_sfx(buf, sizeof(buf), "/tmp/sfx/bell.ogg", 80));
    TEST_ASSERT_NOT_NULL(strstr(buf, "/usr/local/bin/playSound.sh '/tmp/sfx/bell.ogg' -v 80"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "rm -f -- '/tmp/sfx/bell.ogg'"));
    memset(tiny, 'Z', sizeof(tiny));
    TEST_ASSERT_FALSE(ssh_cmd_play_sfx(tiny, sizeof(tiny), "/tmp/sfx/bell.ogg", 80));
    TEST_ASSERT_EQUAL_CHAR('\0', tiny[0]);
}

void test_simple_ssh_command_builders_reject_null_and_zero_size(void) {
    char buf[64];

    /* NULL output buffer and zero output size across all single-format helpers */
    TEST_ASSERT_FALSE(ssh_cmd_mkdir(NULL, sizeof(buf), "/tmp/test"));
    TEST_ASSERT_FALSE(ssh_cmd_mkdir(buf, 0, "/tmp/test"));
    buf[0] = 'Z';
    TEST_ASSERT_FALSE(ssh_cmd_mkdir(buf, sizeof(buf), NULL));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);

    TEST_ASSERT_FALSE(ssh_cmd_mv(NULL, sizeof(buf), "/tmp/a", "/tmp/b"));
    TEST_ASSERT_FALSE(ssh_cmd_mv(buf, 0, "/tmp/a", "/tmp/b"));
    buf[0] = 'Z';
    TEST_ASSERT_FALSE(ssh_cmd_mv(buf, sizeof(buf), NULL, "/tmp/b"));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);
    buf[0] = 'Z';
    TEST_ASSERT_FALSE(ssh_cmd_mv(buf, sizeof(buf), "/tmp/a", NULL));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);

    TEST_ASSERT_FALSE(ssh_cmd_reset_dir(NULL, sizeof(buf), "/tmp/work"));
    TEST_ASSERT_FALSE(ssh_cmd_reset_dir(buf, 0, "/tmp/work"));
    buf[0] = 'Z';
    TEST_ASSERT_FALSE(ssh_cmd_reset_dir(buf, sizeof(buf), NULL));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);

    TEST_ASSERT_FALSE(ssh_cmd_restart_lcm(NULL, sizeof(buf)));
    TEST_ASSERT_FALSE(ssh_cmd_restart_lcm(buf, 0));

    TEST_ASSERT_FALSE(ssh_cmd_storage_guardrail(NULL, sizeof(buf)));
    TEST_ASSERT_FALSE(ssh_cmd_storage_guardrail(buf, 0));

    TEST_ASSERT_FALSE(ssh_cmd_ipc_cli(NULL, sizeof(buf), "ubnt_lcm_gui", "/tmp/msg.json"));
    TEST_ASSERT_FALSE(ssh_cmd_ipc_cli(buf, 0, "ubnt_lcm_gui", "/tmp/msg.json"));
    buf[0] = 'Z';
    TEST_ASSERT_FALSE(ssh_cmd_ipc_cli(buf, sizeof(buf), NULL, "/tmp/msg.json"));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);
    buf[0] = 'Z';
    TEST_ASSERT_FALSE(ssh_cmd_ipc_cli(buf, sizeof(buf), "ubnt_lcm_gui", NULL));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);

    TEST_ASSERT_FALSE(ssh_cmd_ipc_cli_cfg(NULL, sizeof(buf), "t", "f", "c"));
    TEST_ASSERT_FALSE(ssh_cmd_ipc_cli_cfg(buf, 0, "t", "f", "c"));
    buf[0] = 'Z';
    TEST_ASSERT_FALSE(ssh_cmd_ipc_cli_cfg(buf, sizeof(buf), NULL, "f", "c"));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);
    buf[0] = 'Z';
    TEST_ASSERT_FALSE(ssh_cmd_ipc_cli_cfg(buf, sizeof(buf), "t", NULL, "c"));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);
    buf[0] = 'Z';
    TEST_ASSERT_FALSE(ssh_cmd_ipc_cli_cfg(buf, sizeof(buf), "t", "f", NULL));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);

    TEST_ASSERT_FALSE(ssh_cmd_play_sfx(NULL, sizeof(buf), "/tmp/sfx/bell.ogg", 80));
    TEST_ASSERT_FALSE(ssh_cmd_play_sfx(buf, 0, "/tmp/sfx/bell.ogg", 80));
    buf[0] = 'Z';
    TEST_ASSERT_FALSE(ssh_cmd_play_sfx(buf, sizeof(buf), NULL, 80));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);
}

void test_build_apply_profile_command_valid_and_injection_rejected(void) {
    char buf[8192] = {0};

    TEST_ASSERT_TRUE(build_apply_profile_command(buf, sizeof(buf), "/tmp/doorbell-mqtt-unifi/profile"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "set -eu"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "/tmp/doorbell-mqtt-unifi/profile/anim/"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "ubnt_lcm_gui.conf.patched"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "restart_services"));

    TEST_ASSERT_FALSE(build_apply_profile_command(buf, sizeof(buf), NULL));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);

    buf[0] = 'Z';
    TEST_ASSERT_FALSE(build_apply_profile_command(buf, sizeof(buf), ""));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);

    buf[0] = 'Z';
    TEST_ASSERT_FALSE(build_apply_profile_command(buf, sizeof(buf), "/tmp/bad'quote"));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);

    buf[0] = 'Z';
    TEST_ASSERT_FALSE(build_apply_profile_command(buf, sizeof(buf), "/tmp/bad\nline"));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);

    buf[0] = 'Z';
    TEST_ASSERT_FALSE(build_apply_profile_command(buf, sizeof(buf), "/tmp/bad\rline"));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);
}

void test_build_apply_profile_command_null_zero_and_truncation(void) {
    const char *tmp_dir = "/tmp/doorbell-mqtt-unifi/profile";
    char full[8192] = {0};
    char buf[8192];

    TEST_ASSERT_FALSE(build_apply_profile_command(NULL, sizeof(buf), tmp_dir));
    TEST_ASSERT_FALSE(build_apply_profile_command(buf, 0, tmp_dir));

    /* Establish full expected script length */
    TEST_ASSERT_TRUE(build_apply_profile_command(full, sizeof(full), tmp_dir));
    size_t full_len = strlen(full);
    TEST_ASSERT_TRUE(full_len > 0);

    /* Trigger truncation across every cmd_append() stage plus boundary sizes */
    const size_t preamble_len = strlen(SCRIPT_PREAMBLE);
    const char *snd_marker = strstr(full, "# Legacy apply: sounds");
    const char *conf_marker = strstr(full, "# Legacy apply: move patched conf");
    const char *restart_marker = strstr(full, "run restart_services");
    TEST_ASSERT_NOT_NULL(snd_marker);
    TEST_ASSERT_NOT_NULL(conf_marker);
    TEST_ASSERT_NOT_NULL(restart_marker);

    const size_t undersized[] = {
        1,
        32,
        preamble_len,                          /* stage 1: preamble off-by-one */
        (size_t)(snd_marker - full) - 1,       /* stage 2: anim block truncated */
        (size_t)(conf_marker - full) - 1,      /* stage 3: sound block truncated */
        (size_t)(restart_marker - full) - 1,   /* stage 4: conf block truncated */
        full_len                               /* stage 5: restart block off-by-one */
    };

    for (size_t i = 0; i < sizeof(undersized) / sizeof(undersized[0]); i++) {
        memset(buf, 'Z', sizeof(buf));
        TEST_ASSERT_FALSE(build_apply_profile_command(buf, undersized[i], tmp_dir));
        TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);
    }

    /* Exact-fit buffer (full_len + 1) must succeed and match full output */
    memset(buf, 0, sizeof(buf));
    TEST_ASSERT_TRUE(build_apply_profile_command(buf, full_len + 1, tmp_dir));
    TEST_ASSERT_EQUAL_STRING(full, buf);
}

void test_build_move_assets_ipc_valid_and_injection_rejected(void) {
    char buf[8192] = {0};

    TEST_ASSERT_TRUE(build_move_assets_ipc(buf, sizeof(buf), "/tmp/doorbell-mqtt-unifi/profile"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "set -eu"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "move_anim"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "move_snd"));
    TEST_ASSERT_NULL(strstr(buf, "restart_services"));

    TEST_ASSERT_FALSE(build_move_assets_ipc(buf, sizeof(buf), NULL));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);

    buf[0] = 'Z';
    TEST_ASSERT_FALSE(build_move_assets_ipc(buf, sizeof(buf), ""));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);

    buf[0] = 'Z';
    TEST_ASSERT_FALSE(build_move_assets_ipc(buf, sizeof(buf), "/tmp/inject'ed"));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);

    buf[0] = 'Z';
    TEST_ASSERT_FALSE(build_move_assets_ipc(buf, sizeof(buf), "/tmp/bad\nline"));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);

    buf[0] = 'Z';
    TEST_ASSERT_FALSE(build_move_assets_ipc(buf, sizeof(buf), "/tmp/bad\rline"));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);
}

void test_build_move_assets_ipc_null_zero_and_truncation(void) {
    const char *tmp_dir = "/tmp/doorbell-mqtt-unifi/profile";
    char full[8192] = {0};
    char buf[8192];

    TEST_ASSERT_FALSE(build_move_assets_ipc(NULL, sizeof(buf), tmp_dir));
    TEST_ASSERT_FALSE(build_move_assets_ipc(buf, 0, tmp_dir));

    /* Establish full expected script length */
    TEST_ASSERT_TRUE(build_move_assets_ipc(full, sizeof(full), tmp_dir));
    size_t full_len = strlen(full);
    TEST_ASSERT_TRUE(full_len > 0);

    const size_t preamble_len = strlen(SCRIPT_PREAMBLE);
    const char *snd_marker = strstr(full, "# Only do sound work");
    TEST_ASSERT_NOT_NULL(snd_marker);

    const size_t undersized[] = {
        1,
        32,
        preamble_len,                      /* stage 1: preamble off-by-one */
        (size_t)(snd_marker - full) - 1,   /* stage 2: anim block truncated */
        full_len                           /* stage 3: sound block off-by-one */
    };

    for (size_t i = 0; i < sizeof(undersized) / sizeof(undersized[0]); i++) {
        memset(buf, 'Z', sizeof(buf));
        TEST_ASSERT_FALSE(build_move_assets_ipc(buf, undersized[i], tmp_dir));
        TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);
    }

    /* Exact-fit buffer (full_len + 1) must succeed and match full output */
    memset(buf, 0, sizeof(buf));
    TEST_ASSERT_TRUE(build_move_assets_ipc(buf, full_len + 1, tmp_dir));
    TEST_ASSERT_EQUAL_STRING(full, buf);
}

void test_ssh_parse_step_error_variants(void) {
    ssh_step_error_t err;

    TEST_ASSERT_FALSE(ssh_parse_step_error(NULL, &err));
    TEST_ASSERT_FALSE(ssh_parse_step_error("ERROR step=move_anim rc=13", NULL));
    TEST_ASSERT_FALSE(ssh_parse_step_error("all good\n", &err));
    TEST_ASSERT_FALSE(ssh_parse_step_error("ERROR step=missing_rc\n", &err));

    TEST_ASSERT_TRUE(ssh_parse_step_error("noise\nERROR step=move_anim rc=13\n", &err));
    TEST_ASSERT_TRUE(err.has_error);
    TEST_ASSERT_EQUAL_STRING("move_anim", err.step);
    TEST_ASSERT_EQUAL_INT(13, err.rc);

    /* Multiple errors: must return the LAST occurrence */
    TEST_ASSERT_TRUE(ssh_parse_step_error(
        "ERROR step=cleanup_anim rc=1\nERROR step=move_snd rc=28\n",
        &err
    ));
    TEST_ASSERT_TRUE(err.has_error);
    TEST_ASSERT_EQUAL_STRING("move_snd", err.step);
    TEST_ASSERT_EQUAL_INT(28, err.rc);
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_simple_ssh_command_builders);
    RUN_TEST(test_simple_ssh_command_builders_reject_null_and_zero_size);
    RUN_TEST(test_build_apply_profile_command_valid_and_injection_rejected);
    RUN_TEST(test_build_apply_profile_command_null_zero_and_truncation);
    RUN_TEST(test_build_move_assets_ipc_valid_and_injection_rejected);
    RUN_TEST(test_build_move_assets_ipc_null_zero_and_truncation);
    RUN_TEST(test_ssh_parse_step_error_variants);

    return UNITY_END();
}
