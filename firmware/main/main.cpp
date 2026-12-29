#include "bsp/esp-box-3.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_random.h"
#include "face.hpp"

namespace {
mimir::Face face;
lv_obj_t *canvas;
uint16_t *pixels;
uint32_t millis_now() { return esp_timer_get_time()/1000; }

void touch(lv_event_t *event) {
    auto code = lv_event_get_code(event);
    if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        face.input.up(millis_now());
        return;
    }
    lv_point_t point{};
    lv_indev_get_point(lv_indev_active(), &point);
    if (code == LV_EVENT_PRESSED) face.input.down(millis_now(), point.x, point.y);
    else face.input.move(point.x, point.y);
}

void tick(lv_timer_t *) {
    face.audio = mimir::microphone();
    face.update(millis_now(), gpio_get_level(GPIO_NUM_21), false);
    static int applied = -1;
    if (applied != face.backlight() && bsp_display_brightness_set(face.backlight()) == ESP_OK)
        applied = face.backlight();
    face.draw(pixels);
    lv_obj_invalidate(canvas);
}
}

extern "C" void app_main() {
    gpio_config_t radar{};
    radar.pin_bit_mask = 1ULL << GPIO_NUM_21;
    radar.mode = GPIO_MODE_INPUT;
    radar.pull_up_en = GPIO_PULLUP_ENABLE;
    ESP_ERROR_CHECK(gpio_config(&radar));
    if (!bsp_display_start()) abort();
    pixels = static_cast<uint16_t *>(heap_caps_calloc(
        mimir::width*mimir::height, sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!pixels || !bsp_display_lock(0)) abort();
    canvas = lv_canvas_create(lv_screen_active());
    lv_canvas_set_buffer(canvas, pixels, mimir::width, mimir::height, LV_COLOR_FORMAT_RGB565);
    lv_obj_center(canvas);
    lv_obj_add_flag(canvas, LV_OBJ_FLAG_CLICKABLE);
    face.seed = esp_random();
    lv_obj_remove_flag(canvas, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(lv_screen_active(), LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(canvas, touch, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(canvas, touch, LV_EVENT_PRESSING, nullptr);
    lv_obj_add_event_cb(canvas, touch, LV_EVENT_RELEASED, nullptr);
    lv_obj_add_event_cb(canvas, touch, LV_EVENT_PRESS_LOST, nullptr);
    lv_timer_create(tick, 33, nullptr);
    bsp_display_unlock();
    mimir::start_audio();

}
