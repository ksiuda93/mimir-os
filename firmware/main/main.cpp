#include "bsp/esp-box-3.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "face.hpp"

namespace {
mimir::Face face;
lv_obj_t *canvas;
uint16_t *pixels;
bool tapped = false;

void tick(lv_timer_t *) {
    face.update(esp_timer_get_time()/1000, gpio_get_level(GPIO_NUM_21), tapped);
    tapped = false;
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
    lv_obj_add_event_cb(canvas, [](lv_event_t *) { tapped = true; }, LV_EVENT_PRESSED, nullptr);
    lv_timer_create(tick, 33, nullptr);
    bsp_display_unlock();
    ESP_ERROR_CHECK(bsp_display_backlight_on());
}
