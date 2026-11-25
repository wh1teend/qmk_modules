#include <string.h>
#include "argos_rgb.h"
#include "argos.h"
#include "transactions.h"

#ifdef COMMUNITY_MODULE_BK_POINTING_DEVICE_ENABLE
#    include "bk_pointing_device.h"
#endif

#if defined(RGBLIGHT_ENABLE) || defined(RGB_MATRIX_ENABLE)

static argos_rgb_t argos_rgb_entries[ARGOS_RGB_MATRIX_ENTRIES];

void argos_rgb_init(void) {
    // // layer 0 is transparent
    for (int i = 0; i < RGBLIGHT_LED_COUNT; i++) {
        argos_rgb_entries[i] = (argos_rgb_t){0, 0, 0, false, false, false};
    }
    // default: per-layer rgb
    // hardcoded 10 layers max value
    for (int layer = 1; layer < 10; layer++) {
        const uint8_t brightness = rgb_matrix_get_val();
        // pick 10 different colors, easier to do in HSV
        HSV hsv = (HSV){layer * 360 / 10, 255, 255}; // max brightness, we will convert later
        RGB rgb = hsv_to_rgb(hsv);
        rgb.r   = (rgb.r * brightness) / RGB_MATRIX_MAXIMUM_BRIGHTNESS;
        rgb.g   = (rgb.g * brightness) / RGB_MATRIX_MAXIMUM_BRIGHTNESS;
        rgb.b   = (rgb.b * brightness) / RGB_MATRIX_MAXIMUM_BRIGHTNESS;
        for (int i = 0; i < RGBLIGHT_LED_COUNT; i++) {
            argos_rgb_entries[layer * RGBLIGHT_LED_COUNT + i] = (argos_rgb_t){rgb.r, rgb.g, rgb.b, false, true, true};
        }
    }

    argos_write_eeprom(ARGOS_OFFSET_RGB_MATRIX, argos_rgb_entries, sizeof(argos_rgb_entries));
}

void argos_rgb_load_from_eeprom(void) {
    argos_read_eeprom(ARGOS_OFFSET_RGB_MATRIX, argos_rgb_entries, sizeof(argos_rgb_entries));
}

/*
    Custom function to clamp the CAPS lock RED light
    On some devices, too high brightness can brick the keyboard
*/
void argos_rgb_caps_lock_indicator_enable(uint8_t led_min, uint8_t led_max){

    for (int i = led_min; i < led_max; i++) {
        rgb_t rgb = {0, 0, 0};
        rgb.r     = (255 * rgb_matrix_get_val()) / RGB_MATRIX_MAXIMUM_BRIGHTNESS;
        rgb.g     = 0;
        rgb.b     = 0;

        // TODO duplicate code

        uint8_t clamp_reduce_bright = rgb_matrix_get_val();
        if(clamp_reduce_bright > 40)
            clamp_reduce_bright -= 40;


        if(RGBLIGHT_LED_COUNT > 58){
            if(clamp_reduce_bright > 40)
                clamp_reduce_bright -= 40; // further reduce brightness because of underglow
            else
                clamp_reduce_bright = 5;
        }
        
        rgb.r     = (rgb.r * clamp_reduce_bright) / RGB_MATRIX_MAXIMUM_BRIGHTNESS;
        rgb.g     = (rgb.g * clamp_reduce_bright) / RGB_MATRIX_MAXIMUM_BRIGHTNESS;
        rgb.b     = (rgb.b * clamp_reduce_bright) / RGB_MATRIX_MAXIMUM_BRIGHTNESS;


        rgb_matrix_set_color(i, rgb.r, rgb.g, rgb.b);
    }
}

// Layer state indicator
bool rgb_matrix_indicators_advanced_argos(uint8_t led_min, uint8_t led_max) {
#    ifdef COMMUNITY_MODULE_BK_POINTING_DEVICE_ENABLE
    // if the pointing module is already changing the DPI settings, it will handle custom RGB indicators
    if (bkpd_is_changing_dpi_settings()) {
        return true;
    }
    // if the pointing module is in a special mode, it will handle custom RGB indicators
    if (bkpd_mode_should_handle_rgb()) {
        return true;
    }
#    endif

    // caps locks
    if (host_keyboard_led_state().caps_lock == true) {
        argos_rgb_caps_lock_indicator_enable(led_min, led_max);
        return true;
    }

    const uint8_t  layer = get_highest_layer(layer_state | default_layer_state);
    const uint16_t min_index = layer * RGBLIGHT_LED_COUNT;

    for (int i = led_min; i < led_max; i++) {
        const uint16_t index = min_index + i;
        if (argos_rgb_entries[index].custom) {
            if (argos_rgb_entries[index].on) {
                if (argos_rgb_entries[index].passthrough == false) {
                    rgb_t rgb = {0, 0, 0};

                    uint8_t clamp_reduce_bright = rgb_matrix_get_val();
                    if (clamp_reduce_bright > 40)
                        clamp_reduce_bright -= 40;

                    if(RGBLIGHT_LED_COUNT > 58){
                        if(clamp_reduce_bright > 40)
                            clamp_reduce_bright -= 40; // further reduce brightness because of underglow
                        else
                            clamp_reduce_bright = 5;
                    }
                    
                    rgb.r     = (argos_rgb_entries[index].r * clamp_reduce_bright) / RGB_MATRIX_MAXIMUM_BRIGHTNESS;
                    rgb.g     = (argos_rgb_entries[index].g * clamp_reduce_bright) / RGB_MATRIX_MAXIMUM_BRIGHTNESS;
                    rgb.b     = (argos_rgb_entries[index].b * clamp_reduce_bright) / RGB_MATRIX_MAXIMUM_BRIGHTNESS;

                    rgb_matrix_set_color(i, rgb.r, rgb.g, rgb.b);
                }
            } else {
                rgb_matrix_set_color(i, 0, 0, 0);
            }
        }
    }

    return true;
}

/*
 * Returns the RGB color of the first underglow LED of the layer
 * We assume that the whole underglow is the same color (default behaviour)
 */
void argos_rgb_get_layer_color(uint8_t layer, RGB *rgb) {
    // grab the first underglow LED of the layer
    const uint32_t index = (uint32_t)layer * RGBLIGHT_LED_COUNT;
    if (index >= ARGOS_RGB_MATRIX_ENTRIES) {
        *rgb = (RGB){0, 0, 0};
        return;
    }
    const argos_rgb_t *entry = &argos_rgb_entries[index];
    *rgb                     = (RGB){entry->r, entry->g, entry->b};
}

// The rgb module code is called BEFORE the KB code, so we need to override the KB code.
// We can't do that, so instead we override the user code, so that the keyboard code detects it and does not execute.
// bool rgb_matrix_indicators_advanced_user(uint8_t led_min, uint8_t led_max) {
//     return false;
// }

/*
    TODO: we don't need row and col here.
*/
// Index into argos_rgb_entries for a host request, or ARGOS_RGB_MATRIX_ENTRIES when out of range.
// Layer, index and offset arrive over raw HID, so the sum must not wrap or overrun the table.
static uint16_t argos_rgb_key_index(uint8_t layer, uint8_t index, uint8_t offset) {
    const uint32_t key_index = (uint32_t)layer * RGBLIGHT_LED_COUNT + index + offset;
    return key_index < ARGOS_RGB_MATRIX_ENTRIES ? (uint16_t)key_index : ARGOS_RGB_MATRIX_ENTRIES;
}

void argos_rgb_set_led_at_position(uint8_t layer, uint8_t row, uint8_t col, uint8_t r, uint8_t g, uint8_t b, bool passthrough, bool on, bool custom, uint8_t offset, uint8_t index) {
    if (is_keyboard_master()) {
        uint16_t keyIndex = argos_rgb_key_index(layer, index, offset);
        if (keyIndex >= ARGOS_RGB_MATRIX_ENTRIES) return;
        argos_rgb_handle_set_led_at_position(keyIndex, r, g, b, passthrough, on, custom);
        // we need to send over: keyindex, r, g, b, passthrough, on, custom. uint16 + uint8, we'll send everything as uint16t to make it more simple.
        uint16_t data[] = {keyIndex, r, g, b, passthrough, on, custom};

        transaction_rpc_send(RPC_ID_RGB_SYNC, sizeof(data), data);
    }
}

void argos_rgb_handle_set_led_at_position(uint16_t keyIndex, uint8_t r, uint8_t g, uint8_t b, bool passthrough, bool on, bool custom) {
    // keyIndex also arrives from the other half (rgb_sync_handler).
    if (keyIndex >= ARGOS_RGB_MATRIX_ENTRIES) return;
    argos_rgb_entries[keyIndex] = (argos_rgb_t){r, g, b, passthrough, on, custom};
    // TODO this is a lot of writes potentially
    argos_write_eeprom(ARGOS_OFFSET_RGB_MATRIX + keyIndex * sizeof(argos_rgb_t), &argos_rgb_entries[keyIndex], sizeof(argos_rgb_t));
}

// secondary side
void rgb_sync_handler(uint8_t initiator2target_buffer_size, const void *initiator2target_buffer, uint8_t target2initiator_buffer_size, void *target2initiator_buffer) {
    uint16_t data[7];
    // Exactly what argos_rgb_set_led_at_position() sends; the RPC buffer is a byte array, so copy it out.
    if (is_keyboard_master() || initiator2target_buffer_size != sizeof(data)) return;
    memcpy(data, initiator2target_buffer, sizeof(data));
    argos_rgb_handle_set_led_at_position(data[0], data[1], data[2], data[3], data[4], data[5], data[6]);
}

// TODO function that reads the whole LED "keymap", just like the regular keymap. It means buffering etc :( my favourite

void argos_rgb_get_led_at_position(argos_rgb_t *entry, uint8_t layer, uint8_t index, uint8_t offset) {
    const uint16_t keyIndex = argos_rgb_key_index(layer, index, offset);
    *entry                  = keyIndex < ARGOS_RGB_MATRIX_ENTRIES ? argos_rgb_entries[keyIndex] : (argos_rgb_t){0};
}

#endif