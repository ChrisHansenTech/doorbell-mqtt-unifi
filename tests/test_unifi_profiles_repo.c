#define _POSIX_C_SOURCE 200809L

#include "third_party/unity/unity.h"
#include "support/test_config_mock.h"
#include "support/test_helpers.h"
#include "config.h"
#include "config_types.h"
#include "unifi_profiles_repo.h"
#include "utils.h"

#include <dirent.h>
#include <linux/limits.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static config_t g_cfg;
static char g_tmp_dir[128];

void setUp(void) {
    memset(&g_cfg, 0, sizeof(g_cfg));
    make_mock_config(&g_cfg);
    TEST_ASSERT_TRUE(test_make_temp_dir(g_tmp_dir, sizeof(g_tmp_dir)));
}

void tearDown(void) {
    profiles_repo_shutdown();
    config_free(&g_cfg);
    test_remove_dir_recursive(g_tmp_dir);
}

/* ===== Existing baseline tests (retained) ===== */

void test_unifi_profiles_repo_init_fails_for_missing_dir(void) {
    TEST_ASSERT_FALSE(profiles_repo_init("/no/such/dir", &g_cfg.preset_cfg));
}

void test_unifi_profiles_repo_init_succeeds_for_valid_dir(void) {
    TEST_ASSERT_TRUE(profiles_repo_init("tests/fixtures/profiles", &g_cfg.preset_cfg));
}

void test_unifi_profiles_repo_resolve_preset_returns_valid_profile_directory(void) {
    TEST_ASSERT_TRUE(profiles_repo_init("tests/fixtures/profiles", &g_cfg.preset_cfg));

    char profile_dir[PATH_MAX];
    bool result = profiles_repo_resolve_preset("Christmas", profile_dir, sizeof(profile_dir));

    TEST_ASSERT_TRUE(result);
    TEST_ASSERT_EQUAL_STRING("tests/fixtures/profiles/christmas", profile_dir);
}

void test_unifi_profiles_repo_resolve_custom_returns_valid_profile_directory(void) {
    TEST_ASSERT_TRUE(profiles_repo_init("tests/fixtures/profiles", &g_cfg.preset_cfg));

    char profile_dir[PATH_MAX];
    bool result = profiles_repo_resolve_custom("custom", profile_dir, sizeof(profile_dir));

    TEST_ASSERT_TRUE(result);
    TEST_ASSERT_EQUAL_STRING("tests/fixtures/profiles/custom", profile_dir);
}

/* ===== Expanded tests ===== */

void test_unifi_profiles_repo_double_init_fails(void) {
    TEST_ASSERT_TRUE(profiles_repo_init(g_tmp_dir, &g_cfg.preset_cfg));
    TEST_ASSERT_FALSE(profiles_repo_init(g_tmp_dir, &g_cfg.preset_cfg));
}

void test_unifi_profiles_repo_operations_fail_before_init(void) {
    char out[PATH_MAX];
    char out2[PATH_MAX];
    time_t now = 1700000000;

    TEST_ASSERT_FALSE(profiles_repo_resolve_preset("Christmas", out, sizeof(out)));
    TEST_ASSERT_FALSE(profiles_repo_resolve_custom("custom", out, sizeof(out)));
    TEST_ASSERT_FALSE(profiles_repo_create_temp_profile_dir(out, sizeof(out)));
    TEST_ASSERT_FALSE(profiles_repo_rename_temp_profile_dir("/tmp/x", &now, false, out, sizeof(out), out2, sizeof(out2)));
}

void test_unifi_profiles_repo_resolve_preset_case_insensitive_unknown_and_errors(void) {
    TEST_ASSERT_TRUE(profiles_repo_init(g_tmp_dir, &g_cfg.preset_cfg));

    char out[PATH_MAX];
    TEST_ASSERT_TRUE(profiles_repo_resolve_preset("labor day", out, sizeof(out)));

    char expected[PATH_MAX];
    snprintf(expected, sizeof(expected), "%s/labor_day", g_tmp_dir);
    TEST_ASSERT_EQUAL_STRING(expected, out);

    TEST_ASSERT_FALSE(profiles_repo_resolve_preset("Unknown Preset", out, sizeof(out)));
    TEST_ASSERT_FALSE(profiles_repo_resolve_preset(NULL, out, sizeof(out)));
    TEST_ASSERT_FALSE(profiles_repo_resolve_preset("Christmas", NULL, sizeof(out)));

    char tiny[8];
    TEST_ASSERT_FALSE(profiles_repo_resolve_preset("Christmas", tiny, sizeof(tiny)));
}

void test_unifi_profiles_repo_resolve_custom_errors(void) {
    TEST_ASSERT_TRUE(profiles_repo_init(g_tmp_dir, &g_cfg.preset_cfg));

    char out[PATH_MAX];
    TEST_ASSERT_FALSE(profiles_repo_resolve_custom(NULL, out, sizeof(out)));
    TEST_ASSERT_FALSE(profiles_repo_resolve_custom("custom", NULL, sizeof(out)));

    char tiny[4];
    TEST_ASSERT_FALSE(profiles_repo_resolve_custom("custom", tiny, sizeof(tiny)));
}

void test_unifi_profiles_repo_temp_dir_create_and_rename_complete(void) {
    TEST_ASSERT_TRUE(profiles_repo_init(g_tmp_dir, &g_cfg.preset_cfg));

    TEST_ASSERT_FALSE(profiles_repo_create_temp_profile_dir(NULL, 64));

    char temp_dir[256];
    TEST_ASSERT_TRUE(profiles_repo_create_temp_profile_dir(temp_dir, sizeof(temp_dir)));
    TEST_ASSERT_TRUE(utils_directory_exists(temp_dir));

    /* Write a marker file inside temp_dir to verify move preserves contents */
    char marker[PATH_MAX];
    snprintf(marker, sizeof(marker), "%s/profile.json", temp_dir);
    TEST_ASSERT_TRUE(test_write_text(marker, "{}"));

    time_t ts = 1700000000; /* 20231114_221320 */
    char final_dir[64];
    char final_path[512];

    TEST_ASSERT_TRUE(profiles_repo_rename_temp_profile_dir(
        temp_dir, &ts, false, final_dir, sizeof(final_dir), final_path, sizeof(final_path)
    ));

    TEST_ASSERT_EQUAL_STRING("20231114_221320", final_dir);
    char expected_path[PATH_MAX];
    snprintf(expected_path, sizeof(expected_path), "%s/downloads/20231114_221320", g_tmp_dir);
    TEST_ASSERT_EQUAL_STRING(expected_path, final_path);
    TEST_ASSERT_TRUE(utils_directory_exists(final_path));
    TEST_ASSERT_FALSE(utils_directory_exists(temp_dir));

    char moved_marker[PATH_MAX];
    snprintf(moved_marker, sizeof(moved_marker), "%s/profile.json", final_path);
    TEST_ASSERT_TRUE(utils_file_exists(moved_marker));
}

void test_unifi_profiles_repo_temp_dir_rename_partial_and_errors(void) {
    TEST_ASSERT_TRUE(profiles_repo_init(g_tmp_dir, &g_cfg.preset_cfg));

    char temp_dir[PATH_MAX];
    TEST_ASSERT_TRUE(profiles_repo_create_temp_profile_dir(temp_dir, sizeof(temp_dir)));

    time_t ts = 1700000001; /* 20231114_221321 */
    char final_dir[64];
    char final_path[PATH_MAX];

    TEST_ASSERT_FALSE(profiles_repo_rename_temp_profile_dir(
        NULL, &ts, true, final_dir, sizeof(final_dir), final_path, sizeof(final_path)
    ));
    TEST_ASSERT_FALSE(profiles_repo_rename_temp_profile_dir(
        "/no/such/temp/dir", &ts, true, final_dir, sizeof(final_dir), final_path, sizeof(final_path)
    ));

    TEST_ASSERT_TRUE(profiles_repo_rename_temp_profile_dir(
        temp_dir, &ts, true, final_dir, sizeof(final_dir), final_path, sizeof(final_path)
    ));

    char expected_path[PATH_MAX];
    snprintf(expected_path, sizeof(expected_path), "%s/partial/20231114_221321", g_tmp_dir);
    TEST_ASSERT_EQUAL_STRING(expected_path, final_path);
    TEST_ASSERT_TRUE(utils_directory_exists(final_path));
}

static size_t count_dir_entries(const char *dir_path) {
    DIR *d = opendir(dir_path);
    if (!d) {
        return 0;
    }
    size_t count = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        count++;
    }
    closedir(d);
    return count;
}

void test_unifi_profiles_repo_create_temp_dir_truncation_and_cleanup(void) {
    TEST_ASSERT_TRUE(profiles_repo_init(g_tmp_dir, &g_cfg.preset_cfg));

    char buf[64];
    TEST_ASSERT_FALSE(profiles_repo_create_temp_profile_dir(buf, 0));

    char tiny[8];
    memset(tiny, 'Z', sizeof(tiny));
    TEST_ASSERT_FALSE(profiles_repo_create_temp_profile_dir(tiny, sizeof(tiny)));
    TEST_ASSERT_EQUAL_CHAR('\0', tiny[0]);

    /* Truncation failure must delete the just-created mkdtemp() directory */
    char tmp_parent[PATH_MAX];
    snprintf(tmp_parent, sizeof(tmp_parent), "%s/tmp", g_tmp_dir);
    TEST_ASSERT_EQUAL_UINT(0, count_dir_entries(tmp_parent));
}

void test_unifi_profiles_repo_rename_temp_dir_validation_and_truncation(void) {
    TEST_ASSERT_TRUE(profiles_repo_init(g_tmp_dir, &g_cfg.preset_cfg));

    char temp_dir[PATH_MAX];
    TEST_ASSERT_TRUE(profiles_repo_create_temp_profile_dir(temp_dir, sizeof(temp_dir)));
    TEST_ASSERT_TRUE(utils_directory_exists(temp_dir));

    time_t ts = 1700000002; /* 20231114_221322 */
    char final_dir[64];
    char final_path[PATH_MAX];

    /* NULL and zero-length parameter validation must fail without losing temp_dir */
    TEST_ASSERT_FALSE(profiles_repo_rename_temp_profile_dir(temp_dir, NULL, false, final_dir, sizeof(final_dir), final_path, sizeof(final_path)));
    TEST_ASSERT_FALSE(profiles_repo_rename_temp_profile_dir(temp_dir, &ts, false, NULL, sizeof(final_dir), final_path, sizeof(final_path)));
    TEST_ASSERT_FALSE(profiles_repo_rename_temp_profile_dir(temp_dir, &ts, false, final_dir, 0, final_path, sizeof(final_path)));
    TEST_ASSERT_FALSE(profiles_repo_rename_temp_profile_dir(temp_dir, &ts, false, final_dir, sizeof(final_dir), NULL, sizeof(final_path)));
    TEST_ASSERT_FALSE(profiles_repo_rename_temp_profile_dir(temp_dir, &ts, false, final_dir, sizeof(final_dir), final_path, 0));
    TEST_ASSERT_TRUE(utils_directory_exists(temp_dir));

    /* Undersized out_dir buffer (e.g. 4 bytes) fails before rename and preserves temp_dir */
    char small_dir[4];
    memset(small_dir, 'Z', sizeof(small_dir));
    memset(final_path, 'Z', sizeof(final_path));
    TEST_ASSERT_FALSE(profiles_repo_rename_temp_profile_dir(temp_dir, &ts, false, small_dir, sizeof(small_dir), final_path, sizeof(final_path)));
    TEST_ASSERT_EQUAL_CHAR('\0', small_dir[0]);
    TEST_ASSERT_EQUAL_CHAR('\0', final_path[0]);
    TEST_ASSERT_TRUE(utils_directory_exists(temp_dir));

    /* Undersized out_path buffer (e.g. 8 bytes) fails before rename and preserves temp_dir */
    char small_path[8];
    memset(final_dir, 'Z', sizeof(final_dir));
    memset(small_path, 'Z', sizeof(small_path));
    TEST_ASSERT_FALSE(profiles_repo_rename_temp_profile_dir(temp_dir, &ts, false, final_dir, sizeof(final_dir), small_path, sizeof(small_path)));
    TEST_ASSERT_EQUAL_CHAR('\0', final_dir[0]);
    TEST_ASSERT_EQUAL_CHAR('\0', small_path[0]);
    TEST_ASSERT_TRUE(utils_directory_exists(temp_dir));

    /* Subsequent rename with sufficient buffers succeeds */
    TEST_ASSERT_TRUE(profiles_repo_rename_temp_profile_dir(temp_dir, &ts, false, final_dir, sizeof(final_dir), final_path, sizeof(final_path)));
    TEST_ASSERT_EQUAL_STRING("20231114_221322", final_dir);
    TEST_ASSERT_TRUE(utils_directory_exists(final_path));
    TEST_ASSERT_FALSE(utils_directory_exists(temp_dir));
}

void test_unifi_profiles_repo_resolve_custom_rejects_invalid_and_traversal_names(void) {
    TEST_ASSERT_TRUE(profiles_repo_init(g_tmp_dir, &g_cfg.preset_cfg));

    static const char *invalid_names[] = {
        "",
        ".",
        "..",
        "../escape",
        "foo/../bar",
        "a/b",
        "/etc",
        "a\\b",
        ".hidden",
        ".state",
        "bad\nname",
        "bad\tname",
        "trailing ",
        "trailing."
    };

    char out[PATH_MAX];
    for (size_t i = 0; i < sizeof(invalid_names) / sizeof(invalid_names[0]); i++) {
        memset(out, 'X', sizeof(out));
        TEST_ASSERT_FALSE_MESSAGE(
            profiles_repo_resolve_custom(invalid_names[i], out, sizeof(out)),
            invalid_names[i]
        );
        TEST_ASSERT_EQUAL_CHAR('\0', out[0]);
    }

    /* Zero out_len must be rejected */
    TEST_ASSERT_FALSE(profiles_repo_resolve_custom("my_custom", out, 0));

    /* Overlong name (> 255 bytes) must be rejected */
    char long_name[260];
    memset(long_name, 'a', 256);
    long_name[256] = '\0';
    TEST_ASSERT_FALSE(profiles_repo_resolve_custom(long_name, out, sizeof(out)));
    TEST_ASSERT_EQUAL_CHAR('\0', out[0]);

    /* Valid single-segment names must succeed */
    TEST_ASSERT_TRUE(profiles_repo_resolve_custom("my_custom", out, sizeof(out)));
    char expected[PATH_MAX];
    snprintf(expected, sizeof(expected), "%s/my_custom", g_tmp_dir);
    TEST_ASSERT_EQUAL_STRING(expected, out);

    TEST_ASSERT_TRUE(profiles_repo_resolve_custom("new_years-2026", out, sizeof(out)));
    snprintf(expected, sizeof(expected), "%s/new_years-2026", g_tmp_dir);
    TEST_ASSERT_EQUAL_STRING(expected, out);
}

void test_unifi_profiles_repo_resolve_custom_rejects_symlinks(void) {
    char profiles_root[512];
    char outside_dir[512];
    char sibling_prefix_dir[512];
    snprintf(profiles_root, sizeof(profiles_root), "%s/profiles", g_tmp_dir);
    snprintf(outside_dir, sizeof(outside_dir), "%s/outside", g_tmp_dir);
    snprintf(sibling_prefix_dir, sizeof(sibling_prefix_dir), "%s/profiles_evil", g_tmp_dir);

    TEST_ASSERT_TRUE(utils_create_directory(profiles_root));
    TEST_ASSERT_TRUE(utils_create_directory(outside_dir));
    TEST_ASSERT_TRUE(utils_create_directory(sibling_prefix_dir));

    char real_custom[PATH_MAX];
    snprintf(real_custom, sizeof(real_custom), "%s/real_custom", profiles_root);
    TEST_ASSERT_TRUE(utils_create_directory(real_custom));

    char link_outside[PATH_MAX];
    char link_sibling[PATH_MAX];
    char link_broken[PATH_MAX];
    snprintf(link_outside, sizeof(link_outside), "%s/escape_link", profiles_root);
    snprintf(link_sibling, sizeof(link_sibling), "%s/sibling_link", profiles_root);
    snprintf(link_broken, sizeof(link_broken), "%s/broken_link", profiles_root);

    TEST_ASSERT_EQUAL_INT(0, symlink(outside_dir, link_outside));
    TEST_ASSERT_EQUAL_INT(0, symlink(sibling_prefix_dir, link_sibling));
    TEST_ASSERT_EQUAL_INT(0, symlink("/no/such/nonexistent/target", link_broken));

    TEST_ASSERT_TRUE(profiles_repo_init(profiles_root, &g_cfg.preset_cfg));

    char out[PATH_MAX];
    TEST_ASSERT_FALSE(profiles_repo_resolve_custom("escape_link", out, sizeof(out)));
    TEST_ASSERT_EQUAL_CHAR('\0', out[0]);

    TEST_ASSERT_FALSE(profiles_repo_resolve_custom("sibling_link", out, sizeof(out)));
    TEST_ASSERT_EQUAL_CHAR('\0', out[0]);

    TEST_ASSERT_FALSE(profiles_repo_resolve_custom("broken_link", out, sizeof(out)));
    TEST_ASSERT_EQUAL_CHAR('\0', out[0]);

    TEST_ASSERT_TRUE(profiles_repo_resolve_custom("real_custom", out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING(real_custom, out);
}

int main(void) {
    UNITY_BEGIN();

    /* Existing baseline tests */
    RUN_TEST(test_unifi_profiles_repo_init_fails_for_missing_dir);
    RUN_TEST(test_unifi_profiles_repo_init_succeeds_for_valid_dir);
    RUN_TEST(test_unifi_profiles_repo_resolve_preset_returns_valid_profile_directory);
    RUN_TEST(test_unifi_profiles_repo_resolve_custom_returns_valid_profile_directory);

    /* Expanded tests */
    RUN_TEST(test_unifi_profiles_repo_double_init_fails);
    RUN_TEST(test_unifi_profiles_repo_operations_fail_before_init);
    RUN_TEST(test_unifi_profiles_repo_resolve_preset_case_insensitive_unknown_and_errors);
    RUN_TEST(test_unifi_profiles_repo_resolve_custom_errors);
    RUN_TEST(test_unifi_profiles_repo_temp_dir_create_and_rename_complete);
    RUN_TEST(test_unifi_profiles_repo_temp_dir_rename_partial_and_errors);

    /* Issue #56: snprintf truncation & parameter validation regression tests */
    RUN_TEST(test_unifi_profiles_repo_create_temp_dir_truncation_and_cleanup);
    RUN_TEST(test_unifi_profiles_repo_rename_temp_dir_validation_and_truncation);

    /* Custom profile path validation and symlink containment regression tests */
    RUN_TEST(test_unifi_profiles_repo_resolve_custom_rejects_invalid_and_traversal_names);
    RUN_TEST(test_unifi_profiles_repo_resolve_custom_rejects_symlinks);

    return UNITY_END();
}
