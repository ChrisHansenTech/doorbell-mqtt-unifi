#pragma once

#include "errors.h"
#include "logger.h"
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/**
 * @brief Set the current status state.
 * 
 * @param state state string
 */
void status_set_state(const char *state);

/**
 * @brief Set a status message on a given topic.
 * 
 * @param topic topic to publish to
 * @param message status message
 */
void status_set_status_message(const char *topic, const char *message);

/**
 * @brief Set the last error information.
 * 
 * @param code 
 * @param message_override 
 */
void status_set_error(error_code_t code, const char *message_override);

/**
 * @brief Check if the error code or message has changed since the last time it was set. This can be used to avoid redundant logging.
 * 
 * @param code 
 * @param message 
 * @return true if the error code or message has changed, false otherwise
 */
bool status_error_changed(error_code_t code, const char *message);

/**
 * @brief Clear the current error state, setting the error code to 0 and the message to an empty string.
 */
void status_clear_error(void);

/**
 * @brief  Set the name of the last applied profile. This is used for informational purposes
 *         and does not necessarily need to match the name of any actual profile on the device.
 * 
 * @param profile 
 */
void status_set_last_applied_profile(const char *profile);

/**
 * @brief Set the currently selected preset. This is used for informational purposes and does not 
 *        necessarily need to match the name of any actual profile on the device.
 * 
 * @param preset 
 */
void status_set_preset_selected(const char *preset);

/**
 * @brief Set the currently selected SFX preset. This is used for informational purposes and does not 
 *        necessarily need to match the name of any actual SFX preset on the device.
 * 
 * @param preset 
 */
void status_set_sfx_preset_selected(const char *preset);

/**
 * @brief Set the custom profile directory. This is used for informational purposes and does not 
 *        necessarily need to match any actual directory.
 * 
 * @param directory 
 */
void status_set_custom_directory(const char *directory);

/**
 * @brief Set the information about the last profile download, including the directory it was downloaded to, 
 *        the final path, and a timestamp. This is used for informational purposes and does not necessarily 
 *        need to match any actual directory or timestamp.
 * 
 * @param directory 
 * @param path 
 * @param timestamp 
 */
void status_set_last_download(const char *directory, const char *path, const char *timestamp);

/**
 * @brief Set the result of profile validation, including the validation state, the profile that was validated,
 *        the expected and applied hashes, and a timestamp. This is used for informational purposes and does not 
 *        necessarily need to match any actual profile or timestamp.
 * 
 * @param state 
 * @param profile 
 * @param expected_hash 
 * @param applied_hash 
 * @param timestamp 
 */
void status_set_validate_profile(const char *state, const char *profile, const char *expected_hash, const char *applied_hash, const char *timestamp);

/**
 * @brief Set the availability status.
 * 
 * @param available true if available, false if not
 */
void status_set_availability(bool available);


#define HA_ERR(code, detail) \
    do { \
        const char *_base = error_code_default_message((code)); \
        char _msg[256]; \
        if ((detail) && *(detail)) { \
            snprintf(_msg, sizeof(_msg), "%s: %s", _base, (detail)); \
        } else { \
            snprintf(_msg, sizeof(_msg), "%s", _base); \
        } \
        if (status_error_changed(code, _msg)) { \
            LOG_ERROR("code=%d name=%s msg=%s", (int)(code), error_code_name((code)), _msg); \
         } \
        status_set_error((code), _msg); \
    } while (0)

#define HA_ERRF(code, fmt, ...) \
    do { \
        char _msg[256]; \
        int _n = snprintf(_msg, sizeof(_msg), (fmt), ##__VA_ARGS__); \
        if (_n < 0) { \
            snprintf(_msg, sizeof(_msg), "Failed to format error message"); \
        } else if ((size_t)_n >= sizeof(_msg)) { \
            strcpy(_msg + sizeof(_msg) - 4, "..."); \
        } \
        if (status_error_changed(code, _msg)) { \
            LOG_ERROR("code=%d name=%s msg=%s", (int)(code), error_code_name((code)), _msg); \
         } \
        status_set_error((code), _msg); \
    } while (0)
