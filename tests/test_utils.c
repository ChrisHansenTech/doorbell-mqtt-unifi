#define _POSIX_C_SOURCE 200809L

#include "errors.h"
#include "third_party/unity/unity.h"
#include "support/test_helpers.h"
#include "utils.h"

#include <linux/limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char g_tmp_dir[128];

void setUp(void) {
    TEST_ASSERT_TRUE(test_make_temp_dir(g_tmp_dir, sizeof(g_tmp_dir)));
}

void tearDown(void) {
    test_remove_dir_recursive(g_tmp_dir);
}

/* ===== Existing baseline tests (retained) ===== */

void test_is_valid_filename_image_file(void) {
    error_return_t err = utils_is_valid_filename("test.png", UTILS_FILE_CLASS_ANIMATION);
    TEST_ASSERT_EQUAL(ERROR_NONE, err.error_code);
}

void test_is_valid_filename_sound_file(void) {
    error_return_t err = utils_is_valid_filename("test.wav", UTILS_FILE_CLASS_SOUND);
    TEST_ASSERT_EQUAL(ERROR_NONE, err.error_code);

    err = utils_is_valid_filename("test.ogg", UTILS_FILE_CLASS_SOUND);
    TEST_ASSERT_EQUAL(ERROR_NONE, err.error_code);
}

void test_is_invalid_filename_image_file(void) {
    error_return_t err = utils_is_valid_filename("test.pdf", UTILS_FILE_CLASS_ANIMATION);
    TEST_ASSERT_EQUAL(ERROR_FILE_EXTENSION_INVALID, err.error_code);
}

void test_is_invalid_filename_sound_file(void) {
    error_return_t err = utils_is_valid_filename("test.pdf", UTILS_FILE_CLASS_SOUND);
    TEST_ASSERT_EQUAL(ERROR_FILE_EXTENSION_INVALID, err.error_code);
}

void test_is_valid_file_image(void) {
    error_return_t err = utils_is_valid_file("test-profile/test.png", UTILS_FILE_CLASS_ANIMATION);
    TEST_ASSERT_EQUAL(ERROR_NONE, err.error_code);
}

void test_is_valid_file_sound(void) {
    error_return_t err = utils_is_valid_file("test-profile/test.ogg", UTILS_FILE_CLASS_SOUND);
    TEST_ASSERT_EQUAL(ERROR_NONE, err.error_code);
}

void test_is_invalid_file_image(void) {
    /* Fixture gif_with_png_extension.png is 1,607,604 bytes (> MAX_ASSET_SIZE_BYTES) */
    error_return_t err = utils_is_valid_file("tests/fixtures/invalid_assets/gif_with_png_extension.png", UTILS_FILE_CLASS_ANIMATION);
    TEST_ASSERT_EQUAL(ERROR_FILE_TOO_LARGE, err.error_code);
}

/* ===== Expanded tests ===== */

void test_file_and_directory_exists(void) {
    char fpath[PATH_MAX];
    snprintf(fpath, sizeof(fpath), "%s/sample.txt", g_tmp_dir);
    TEST_ASSERT_TRUE(test_write_text(fpath, "hello"));

    TEST_ASSERT_FALSE(utils_file_exists(NULL));
    TEST_ASSERT_FALSE(utils_file_exists(""));
    TEST_ASSERT_TRUE(utils_file_exists(fpath));
    TEST_ASSERT_FALSE(utils_file_exists(g_tmp_dir));

    TEST_ASSERT_FALSE(utils_directory_exists(NULL));
    TEST_ASSERT_FALSE(utils_directory_exists(""));
    TEST_ASSERT_TRUE(utils_directory_exists(g_tmp_dir));
    TEST_ASSERT_FALSE(utils_directory_exists(fpath));
}

void test_build_path_normal_trailing_slashes_and_truncation(void) {
    char out[64];

    TEST_ASSERT_FALSE(utils_build_path(NULL, sizeof(out), "/base", "child"));
    TEST_ASSERT_FALSE(utils_build_path(out, sizeof(out), NULL, "child"));
    TEST_ASSERT_FALSE(utils_build_path(out, sizeof(out), "/base", NULL));

    TEST_ASSERT_TRUE(utils_build_path(out, sizeof(out), "/base///", "child.txt"));
    TEST_ASSERT_EQUAL_STRING("/base/child.txt", out);

    TEST_ASSERT_TRUE(utils_build_path(out, sizeof(out), "/", "etc"));
    TEST_ASSERT_EQUAL_STRING("/etc", out);

    char small[8];
    TEST_ASSERT_FALSE(utils_build_path(small, sizeof(small), "/base", "toolongname"));
}

void test_read_and_write_file_roundtrip_and_errors(void) {
    char fpath[PATH_MAX];
    snprintf(fpath, sizeof(fpath), "%s/roundtrip.txt", g_tmp_dir);

    TEST_ASSERT_FALSE(utils_write_file(NULL, "abc"));
    TEST_ASSERT_FALSE(utils_write_file(fpath, NULL));
    TEST_ASSERT_FALSE(utils_write_file("/no/such/parent/file.txt", "abc"));

    TEST_ASSERT_TRUE(utils_write_file(fpath, "line1\nline2"));

    char *content = NULL;
    size_t len = 0;
    TEST_ASSERT_FALSE(utils_read_file(NULL, &content, &len));
    TEST_ASSERT_FALSE(utils_read_file(fpath, NULL, &len));
    TEST_ASSERT_FALSE(utils_read_file("/no/such/file.txt", &content, &len));

    TEST_ASSERT_TRUE(utils_read_file(fpath, &content, &len));
    TEST_ASSERT_NOT_NULL(content);
    TEST_ASSERT_EQUAL_UINT(11, len);
    TEST_ASSERT_EQUAL_STRING("line1\nline2", content);
    free(content);
}

void test_create_and_delete_directory_recursive(void) {
    char sub[PATH_MAX];
    char nested[PATH_MAX];
    char file_in_nested[PATH_MAX];

    snprintf(sub, sizeof(sub), "%s/sub", g_tmp_dir);
    snprintf(nested, sizeof(nested), "%s/sub/inner", g_tmp_dir);
    snprintf(file_in_nested, sizeof(file_in_nested), "%s/sub/inner/a.txt", g_tmp_dir);

    TEST_ASSERT_FALSE(utils_create_directory(NULL));
    TEST_ASSERT_FALSE(utils_create_directory(""));
    TEST_ASSERT_FALSE(utils_create_directory("/no/such/parent/dir"));

    TEST_ASSERT_TRUE(utils_create_directory(sub));
    TEST_ASSERT_TRUE(utils_create_directory(sub)); /* EEXIST returns true */
    TEST_ASSERT_TRUE(utils_create_directory(nested));
    TEST_ASSERT_TRUE(test_write_text(file_in_nested, "data"));

    TEST_ASSERT_FALSE(utils_delete_directory(NULL));
    TEST_ASSERT_FALSE(utils_delete_directory(""));
    TEST_ASSERT_FALSE(utils_delete_directory("/no/such/dir/to/delete"));

    TEST_ASSERT_TRUE(utils_delete_directory(sub));
    TEST_ASSERT_FALSE(utils_directory_exists(sub));
}

void test_timestamps_and_to_human_readable(void) {
    time_t epoch = 1700000000; /* 2023-11-14T22:13:20Z */
    char dir_ts[32];
    char iso_ts[32];

    utils_build_timestamp_dir(&epoch, dir_ts, sizeof(dir_ts));
    utils_build_iso_timestamp(&epoch, iso_ts, sizeof(iso_ts));

    TEST_ASSERT_EQUAL_STRING("20231114_221320", dir_ts);
    TEST_ASSERT_EQUAL_STRING("2023-11-14T22:13:20Z", iso_ts);

    char out[64];
    to_human_readable("front_door-main", out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING("Front Door Main", out);

    char tiny[6];
    to_human_readable("front_door", tiny, sizeof(tiny));
    TEST_ASSERT_EQUAL_STRING("Front", tiny);
}

void test_md5_file_hex_vectors_and_errors(void) {
    char hex[33];
    char fpath[PATH_MAX];

    TEST_ASSERT_FALSE(utils_md5_file_hex(NULL, hex));
    TEST_ASSERT_FALSE(utils_md5_file_hex("", hex));
    TEST_ASSERT_FALSE(utils_md5_file_hex("test-profile/test.png", NULL));
    TEST_ASSERT_FALSE(utils_md5_file_hex("/no/such/file", hex));

    /* RFC 1321 empty string */
    snprintf(fpath, sizeof(fpath), "%s/empty.bin", g_tmp_dir);
    TEST_ASSERT_TRUE(test_write_bytes(fpath, (const unsigned char *)"", 0));
    TEST_ASSERT_TRUE(utils_md5_file_hex(fpath, hex));
    TEST_ASSERT_EQUAL_STRING("d41d8cd98f00b204e9800998ecf8427e", hex);

    /* RFC 1321 "abc" */
    snprintf(fpath, sizeof(fpath), "%s/abc.bin", g_tmp_dir);
    TEST_ASSERT_TRUE(test_write_text(fpath, "abc"));
    TEST_ASSERT_TRUE(utils_md5_file_hex(fpath, hex));
    TEST_ASSERT_EQUAL_STRING("900150983cd24fb0d6963f7d28e17f72", hex);

    /* Multi-chunk > 4096 bytes */
    unsigned char buf[5000];
    memset(buf, 'A', sizeof(buf));
    snprintf(fpath, sizeof(fpath), "%s/big.bin", g_tmp_dir);
    TEST_ASSERT_TRUE(test_write_bytes(fpath, buf, sizeof(buf)));
    TEST_ASSERT_TRUE(utils_md5_file_hex(fpath, hex));
    TEST_ASSERT_EQUAL_UINT(32, strlen(hex));
}

void test_is_valid_directory_name_boundaries(void) {
    TEST_ASSERT_TRUE(utils_is_valid_directory_name("christmas"));
    TEST_ASSERT_TRUE(utils_is_valid_directory_name("new_years-2026"));

    TEST_ASSERT_FALSE(utils_is_valid_directory_name(NULL));
    TEST_ASSERT_FALSE(utils_is_valid_directory_name(""));
    TEST_ASSERT_FALSE(utils_is_valid_directory_name(".hidden"));
    TEST_ASSERT_FALSE(utils_is_valid_directory_name("../escape"));
    TEST_ASSERT_FALSE(utils_is_valid_directory_name("a/b"));
    TEST_ASSERT_FALSE(utils_is_valid_directory_name("a\\b"));
    TEST_ASSERT_FALSE(utils_is_valid_directory_name("bad\nname"));
    TEST_ASSERT_FALSE(utils_is_valid_directory_name("trailing "));
    TEST_ASSERT_FALSE(utils_is_valid_directory_name("trailing."));

    char too_long[260];
    memset(too_long, 'x', 256);
    too_long[256] = '\0';
    TEST_ASSERT_FALSE(utils_is_valid_directory_name(too_long));
}

void test_is_valid_filename_edge_cases(void) {
    TEST_ASSERT_EQUAL(ERROR_INVALID_PARAMETERS, utils_is_valid_filename(NULL, UTILS_FILE_CLASS_ANIMATION).error_code);
    TEST_ASSERT_EQUAL(ERROR_FILENAME_INVALID, utils_is_valid_filename("../test.png", UTILS_FILE_CLASS_ANIMATION).error_code);
    TEST_ASSERT_EQUAL(ERROR_FILENAME_INVALID, utils_is_valid_filename(".secret.ogg", UTILS_FILE_CLASS_SOUND).error_code);
    TEST_ASSERT_EQUAL(ERROR_FILE_EXTENSION_INVALID, utils_is_valid_filename("noext", UTILS_FILE_CLASS_SOUND).error_code);
    TEST_ASSERT_EQUAL(ERROR_FILE_EXTENSION_INVALID, utils_is_valid_filename("test.png", UTILS_FILE_CLASS_SOUND).error_code);
    TEST_ASSERT_EQUAL(ERROR_FILE_EXTENSION_INVALID, utils_is_valid_filename("test.ogg", UTILS_FILE_CLASS_ANIMATION).error_code);
    TEST_ASSERT_EQUAL(ERROR_FILE_EXTENSION_INVALID, utils_is_valid_filename("test.png", (utils_file_class_t)99).error_code);
    TEST_ASSERT_EQUAL(ERROR_NONE, utils_is_valid_filename("UPPER.PNG", UTILS_FILE_CLASS_ANIMATION).error_code);
    TEST_ASSERT_EQUAL(ERROR_NONE, utils_is_valid_filename("UPPER.WAV", UTILS_FILE_CLASS_SOUND).error_code);
}

void test_is_valid_file_magic_headers_size_and_permissions(void) {
    char fpath[PATH_MAX];

    TEST_ASSERT_EQUAL(ERROR_INVALID_PARAMETERS, utils_is_valid_file(NULL, UTILS_FILE_CLASS_ANIMATION).error_code);
    TEST_ASSERT_EQUAL(ERROR_INVALID_PARAMETERS, utils_is_valid_file("", UTILS_FILE_CLASS_ANIMATION).error_code);

    /* Non-existent (ENOENT) */
    TEST_ASSERT_EQUAL(ERROR_FILE_NOT_FOUND, utils_is_valid_file("/no/such/file.png", UTILS_FILE_CLASS_ANIMATION).error_code);

    /* Directory is not regular file */
    TEST_ASSERT_EQUAL(ERROR_FILE_TYPE_INVALID, utils_is_valid_file(g_tmp_dir, UTILS_FILE_CLASS_ANIMATION).error_code);

    /* Empty file */
    snprintf(fpath, sizeof(fpath), "%s/empty.png", g_tmp_dir);
    TEST_ASSERT_TRUE(test_write_bytes(fpath, (const unsigned char *)"", 0));
    TEST_ASSERT_EQUAL(ERROR_FILE_TYPE_INVALID, utils_is_valid_file(fpath, UTILS_FILE_CLASS_ANIMATION).error_code);

    /* Non-directory path component (ENOTDIR) -> ERROR_FILE_NOT_FOUND */
    char notdir_path[PATH_MAX];
    snprintf(notdir_path, sizeof(notdir_path), "%s/empty.png/child.png", g_tmp_dir);
    TEST_ASSERT_EQUAL(ERROR_FILE_NOT_FOUND, utils_is_valid_file(notdir_path, UTILS_FILE_CLASS_ANIMATION).error_code);

    /* Oversized valid PNG (> 1,048,576 bytes) -> ERROR_FILE_TOO_LARGE */
    snprintf(fpath, sizeof(fpath), "%s/oversized.png", g_tmp_dir);
    size_t big_sz = 1048577;
    unsigned char *big_buf = calloc(1, big_sz);
    TEST_ASSERT_NOT_NULL(big_buf);
    static const unsigned char png_sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    memcpy(big_buf, png_sig, sizeof(png_sig));
    TEST_ASSERT_TRUE(test_write_bytes(fpath, big_buf, big_sz));
    free(big_buf);
    TEST_ASSERT_EQUAL(ERROR_FILE_TOO_LARGE, utils_is_valid_file(fpath, UTILS_FILE_CLASS_ANIMATION).error_code);

    /* Unsupported extension */
    snprintf(fpath, sizeof(fpath), "%s/sound.mp3", g_tmp_dir);
    TEST_ASSERT_TRUE(test_write_text(fpath, "ID3dummy"));
    TEST_ASSERT_EQUAL(ERROR_FILE_TYPE_INVALID, utils_is_valid_file(fpath, UTILS_FILE_CLASS_SOUND).error_code);

    /* Valid PNG, OGG, WAV and class-mismatch diagnostic messages */
    snprintf(fpath, sizeof(fpath), "%s/good.png", g_tmp_dir);
    TEST_ASSERT_TRUE(test_write_minimal_png(fpath));
    TEST_ASSERT_EQUAL(ERROR_NONE, utils_is_valid_file(fpath, UTILS_FILE_CLASS_ANIMATION).error_code);

    error_return_t err = utils_is_valid_file(fpath, UTILS_FILE_CLASS_SOUND);
    TEST_ASSERT_EQUAL(ERROR_FILE_TYPE_INVALID, err.error_code);
    TEST_ASSERT_EQUAL_STRING("File is not a valid sound (ogg/wav) file (detected type=png)", err.message);

    err = utils_is_valid_file(fpath, (utils_file_class_t)99);
    TEST_ASSERT_EQUAL(ERROR_FILE_TYPE_INVALID, err.error_code);
    TEST_ASSERT_EQUAL_STRING("File is not a valid unknown file (detected type=png)", err.message);
    TEST_ASSERT_NULL(strstr(err.message, "unkown"));

    snprintf(fpath, sizeof(fpath), "%s/good.ogg", g_tmp_dir);
    TEST_ASSERT_TRUE(test_write_minimal_ogg(fpath));
    TEST_ASSERT_EQUAL(ERROR_NONE, utils_is_valid_file(fpath, UTILS_FILE_CLASS_SOUND).error_code);
    err = utils_is_valid_file(fpath, UTILS_FILE_CLASS_ANIMATION);
    TEST_ASSERT_EQUAL(ERROR_FILE_TYPE_INVALID, err.error_code);
    TEST_ASSERT_EQUAL_STRING("File is not a valid animation (png) file (detected type=ogg)", err.message);

    snprintf(fpath, sizeof(fpath), "%s/good.wav", g_tmp_dir);
    TEST_ASSERT_TRUE(test_write_minimal_wav(fpath));
    TEST_ASSERT_EQUAL(ERROR_NONE, utils_is_valid_file(fpath, UTILS_FILE_CLASS_SOUND).error_code);

    /* Spoofed magic headers (small files < 1MB so magic check actually executes!) */
    snprintf(fpath, sizeof(fpath), "%s/fake.png", g_tmp_dir);
    TEST_ASSERT_TRUE(test_write_text(fpath, "GIF89a_not_a_png"));
    TEST_ASSERT_EQUAL(ERROR_FILE_TYPE_INVALID, utils_is_valid_file(fpath, UTILS_FILE_CLASS_ANIMATION).error_code);

    snprintf(fpath, sizeof(fpath), "%s/fake.ogg", g_tmp_dir);
    TEST_ASSERT_TRUE(test_write_text(fpath, "NOT_OGG_DATA"));
    TEST_ASSERT_EQUAL(ERROR_FILE_TYPE_INVALID, utils_is_valid_file(fpath, UTILS_FILE_CLASS_SOUND).error_code);

    snprintf(fpath, sizeof(fpath), "%s/fake.wav", g_tmp_dir);
    TEST_ASSERT_TRUE(test_write_text(fpath, "RIFF1234NOTW"));
    TEST_ASSERT_EQUAL(ERROR_FILE_TYPE_INVALID, utils_is_valid_file(fpath, UTILS_FILE_CLASS_SOUND).error_code);

    /* Permission error on unreadable file and inaccessible parent dir (skip chmod assertions if running as root) */
    if (geteuid() != 0) {
        snprintf(fpath, sizeof(fpath), "%s/unreadable.png", g_tmp_dir);
        TEST_ASSERT_TRUE(test_write_minimal_png(fpath));
        TEST_ASSERT_EQUAL_INT(0, chmod(fpath, 0000));
        TEST_ASSERT_EQUAL(ERROR_FILE_TYPE_INVALID, utils_is_valid_file(fpath, UTILS_FILE_CLASS_ANIMATION).error_code);
        (void)chmod(fpath, 0644);

        char locked_dir[256];
        char locked_file[PATH_MAX];
        snprintf(locked_dir, sizeof(locked_dir), "%s/locked_dir", g_tmp_dir);
        snprintf(locked_file, sizeof(locked_file), "%s/inaccessible.png", locked_dir);
        TEST_ASSERT_TRUE(utils_create_directory(locked_dir));
        TEST_ASSERT_TRUE(test_write_minimal_png(locked_file));
        TEST_ASSERT_EQUAL_INT(0, chmod(locked_dir, 0000));
        TEST_ASSERT_EQUAL(ERROR_FILE_TYPE_INVALID, utils_is_valid_file(locked_file, UTILS_FILE_CLASS_ANIMATION).error_code);
        (void)chmod(locked_dir, 0755);
    }
}

void test_copy_and_move_file(void) {
    char src[PATH_MAX];
    char dst[PATH_MAX];
    char moved[PATH_MAX];

    snprintf(src, sizeof(src), "%s/src.bin", g_tmp_dir);
    snprintf(dst, sizeof(dst), "%s/dst.bin", g_tmp_dir);
    snprintf(moved, sizeof(moved), "%s/moved.bin", g_tmp_dir);

    /* 70KB payload to test multiple read/write loops in copy */
    size_t sz = 70000;
    unsigned char *payload = malloc(sz);
    TEST_ASSERT_NOT_NULL(payload);
    for (size_t i = 0; i < sz; i++) {
        payload[i] = (unsigned char)(i & 0xFF);
    }
    TEST_ASSERT_TRUE(test_write_bytes(src, payload, sz));

    TEST_ASSERT_FALSE(utils_copy_file_contents("/no/such/src", dst));
    TEST_ASSERT_FALSE(utils_copy_file_contents(src, "/no/such/dir/dst"));
    TEST_ASSERT_TRUE(utils_copy_file_contents(src, dst));

    char *copied = NULL;
    size_t copied_len = 0;
    TEST_ASSERT_TRUE(utils_read_file(dst, &copied, &copied_len));
    TEST_ASSERT_EQUAL_UINT(sz, copied_len);
    TEST_ASSERT_EQUAL_MEMORY(payload, copied, sz);
    free(copied);
    free(payload);

    TEST_ASSERT_FALSE(utils_move_file_cross_fs("/no/such/file", moved));
    TEST_ASSERT_TRUE(utils_move_file_cross_fs(dst, moved));
    TEST_ASSERT_FALSE(utils_file_exists(dst));
    TEST_ASSERT_TRUE(utils_file_exists(moved));
}

void test_path_containment_and_symlink_protection(void) {
    char root[512];
    char sibling[512];
    char child_dir[PATH_MAX];
    char child_file[PATH_MAX];
    char outside_file[PATH_MAX];
    char sym_dir[PATH_MAX];
    char sym_file[PATH_MAX];
    char sym_file_as_dir[PATH_MAX];
    char broken_link[PATH_MAX];

    snprintf(root, sizeof(root), "%s/profiles", g_tmp_dir);
    snprintf(sibling, sizeof(sibling), "%s/profiles_evil", g_tmp_dir);
    snprintf(child_dir, sizeof(child_dir), "%s/valid_dir", root);
    snprintf(child_file, sizeof(child_file), "%s/inside.txt", root);
    snprintf(outside_file, sizeof(outside_file), "%s/secret.txt", sibling);
    snprintf(sym_dir, sizeof(sym_dir), "%s/link_dir", root);
    snprintf(sym_file, sizeof(sym_file), "%s/link_file.txt", root);
    snprintf(sym_file_as_dir, sizeof(sym_file_as_dir), "%s/link_to_file", root);
    snprintf(broken_link, sizeof(broken_link), "%s/broken", root);

    TEST_ASSERT_TRUE(utils_create_directory(root));
    TEST_ASSERT_TRUE(utils_create_directory(sibling));
    TEST_ASSERT_TRUE(utils_create_directory(child_dir));
    TEST_ASSERT_TRUE(test_write_text(child_file, "inside-ok"));
    TEST_ASSERT_TRUE(test_write_text(outside_file, "outside-secret"));
    TEST_ASSERT_EQUAL_INT(0, symlink(sibling, sym_dir));
    TEST_ASSERT_EQUAL_INT(0, symlink(outside_file, sym_file));
    TEST_ASSERT_EQUAL_INT(0, symlink(outside_file, sym_file_as_dir));
    TEST_ASSERT_EQUAL_INT(0, symlink("/no/such/target", broken_link));

    /* utils_path_is_within_dir: NULL/empty/non-existent */
    TEST_ASSERT_FALSE(utils_path_is_within_dir(NULL, child_dir, true));
    TEST_ASSERT_FALSE(utils_path_is_within_dir(root, NULL, true));
    TEST_ASSERT_FALSE(utils_path_is_within_dir("", child_dir, true));
    TEST_ASSERT_FALSE(utils_path_is_within_dir(root, "", true));
    TEST_ASSERT_FALSE(utils_path_is_within_dir(root, "/no/such/path", true));

    /* Equal path: allowed only when require_strict_child == false */
    TEST_ASSERT_TRUE(utils_path_is_within_dir(root, root, false));
    TEST_ASSERT_FALSE(utils_path_is_within_dir(root, root, true));

    /* Strict child and root "/" boundary */
    TEST_ASSERT_TRUE(utils_path_is_within_dir(root, child_dir, true));
    TEST_ASSERT_TRUE(utils_path_is_within_dir(root, child_file, true));
    TEST_ASSERT_TRUE(utils_path_is_within_dir("/", root, true));

    /* Sibling prefix boundary & symlink escape must fail */
    TEST_ASSERT_FALSE(utils_path_is_within_dir(root, sibling, true));
    TEST_ASSERT_FALSE(utils_path_is_within_dir(root, outside_file, true));
    TEST_ASSERT_FALSE(utils_path_is_within_dir(root, sym_dir, true));
    TEST_ASSERT_FALSE(utils_path_is_within_dir(root, sym_file, true));
    TEST_ASSERT_FALSE(utils_path_is_within_dir(root, broken_link, true));

    /* utils_validate_contained_dir */
    TEST_ASSERT_EQUAL_INT(UTILS_CONTAINED_OK, utils_validate_contained_dir(root, "valid_dir"));
    TEST_ASSERT_EQUAL_INT(UTILS_CONTAINED_NOT_FOUND, utils_validate_contained_dir(root, "missing_dir"));
    TEST_ASSERT_EQUAL_INT(UTILS_CONTAINED_NOT_FOUND, utils_validate_contained_dir(root, "inside.txt"));
    TEST_ASSERT_EQUAL_INT(UTILS_CONTAINED_NOT_FOUND, utils_validate_contained_dir("/no/such/base", "valid_dir"));
    TEST_ASSERT_EQUAL_INT(UTILS_CONTAINED_INVALID, utils_validate_contained_dir(root, "link_dir"));
    TEST_ASSERT_EQUAL_INT(UTILS_CONTAINED_INVALID, utils_validate_contained_dir(root, "link_to_file"));
    TEST_ASSERT_EQUAL_INT(UTILS_CONTAINED_INVALID, utils_validate_contained_dir(root, "broken"));
    TEST_ASSERT_EQUAL_INT(UTILS_CONTAINED_INVALID, utils_validate_contained_dir(root, "../profiles_evil"));
    TEST_ASSERT_EQUAL_INT(UTILS_CONTAINED_INVALID, utils_validate_contained_dir(NULL, "valid_dir"));

    /* utils_open_contained_file & utils_read_contained_file */
    int fd = -1;
    TEST_ASSERT_EQUAL_INT(UTILS_CONTAINED_OK, utils_open_contained_file(root, "inside.txt", &fd));
    TEST_ASSERT_TRUE(fd >= 0);
    close(fd);

    TEST_ASSERT_EQUAL_INT(UTILS_CONTAINED_NOT_FOUND, utils_open_contained_file(root, "missing.txt", &fd));
    TEST_ASSERT_EQUAL_INT(UTILS_CONTAINED_NOT_FOUND, utils_open_contained_file("/no/such/base", "inside.txt", &fd));
    TEST_ASSERT_EQUAL_INT(UTILS_CONTAINED_INVALID, utils_open_contained_file(root, "link_file.txt", &fd));
    TEST_ASSERT_EQUAL_INT(UTILS_CONTAINED_INVALID, utils_open_contained_file(root, "valid_dir", &fd));
    TEST_ASSERT_EQUAL_INT(UTILS_CONTAINED_INVALID, utils_open_contained_file(root, "../secret.txt", &fd));
    TEST_ASSERT_EQUAL_INT(UTILS_CONTAINED_INVALID, utils_open_contained_file(root, "inside.txt", NULL));

    char *content = NULL;
    size_t content_len = 0;
    TEST_ASSERT_TRUE(utils_read_contained_file(root, "inside.txt", &content, &content_len));
    TEST_ASSERT_NOT_NULL(content);
    TEST_ASSERT_EQUAL_UINT(9, content_len);
    TEST_ASSERT_EQUAL_STRING("inside-ok", content);
    free(content);

    TEST_ASSERT_FALSE(utils_read_contained_file(root, "link_file.txt", &content, &content_len));
    TEST_ASSERT_NULL(content);
    TEST_ASSERT_FALSE(utils_read_contained_file(root, "inside.txt", NULL, &content_len));
}

int main(void) {
    UNITY_BEGIN();

    /* Existing baseline tests */
    RUN_TEST(test_is_valid_filename_image_file);
    RUN_TEST(test_is_valid_filename_sound_file);
    RUN_TEST(test_is_invalid_filename_image_file);
    RUN_TEST(test_is_invalid_filename_sound_file);
    RUN_TEST(test_is_valid_file_image);
    RUN_TEST(test_is_valid_file_sound);
    RUN_TEST(test_is_invalid_file_image);

    /* Expanded tests */
    RUN_TEST(test_file_and_directory_exists);
    RUN_TEST(test_build_path_normal_trailing_slashes_and_truncation);
    RUN_TEST(test_read_and_write_file_roundtrip_and_errors);
    RUN_TEST(test_create_and_delete_directory_recursive);
    RUN_TEST(test_timestamps_and_to_human_readable);
    RUN_TEST(test_md5_file_hex_vectors_and_errors);
    RUN_TEST(test_is_valid_directory_name_boundaries);
    RUN_TEST(test_is_valid_filename_edge_cases);
    RUN_TEST(test_is_valid_file_magic_headers_size_and_permissions);
    RUN_TEST(test_copy_and_move_file);
    RUN_TEST(test_path_containment_and_symlink_protection);

    return UNITY_END();
}
