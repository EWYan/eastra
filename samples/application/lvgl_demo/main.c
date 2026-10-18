/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief "lvgl" shell command -- widget demo on the board panel
 *
 * Initializes the display and touch devices from the device tree
 * and starts the LVGL port thread.  The UI is a small interactive
 * set: a tap counter button, a slider that drives a bar, a spinner
 * and a one-second uptime readout.  All interaction comes through
 * the panel's capacitive touch.
 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <eas/app.h>
#include <eas/clock.h>
#include <eas/config.h>
#include <eas/device.h>
#include <eas/drivers/display.h>
#include <eas/drivers/gpio.h>
#include <eas/shell.h>
#include <eas/sys/printk.h>

#include <generated/dt_devices.h>

#include "port.h"
#include "lvgl.h"

static lv_obj_t *count_label;
static lv_obj_t *bar;
static lv_obj_t *uptime_label;

static unsigned tap_count;

static void button_event_cb(lv_event_t *e)
{
	lv_event_code_t code = lv_event_get_code(e);

	if (code == LV_EVENT_CLICKED) {
		tap_count++;
		lv_label_set_text_fmt(count_label, "taps: %u", tap_count);
	}
}

static void slider_event_cb(lv_event_t *e)
{
	lv_obj_t *slider = lv_event_get_target(e);

	lv_bar_set_value(bar, lv_slider_get_value(slider), LV_ANIM_OFF);
}

static void uptime_timer_cb(lv_timer_t *t)
{
	(void)t;
	lv_label_set_text_fmt(uptime_label, "uptime: %u s",
			      (unsigned)(eas_tick_get() / CONFIG_TICKS_PER_SEC));
}

static void lvgl_demo_ui(void)
{
	lv_obj_t *scr = lv_screen_active();

	lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(scr, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
			      LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_all(scr, 24, 0);
	lv_obj_set_style_bg_color(scr, lv_color_hex(0x101418), 0);
	/* The column fits the screen: drags must drive the slider,
	 * not be eaten as (impossible) container scrolling. */
	lv_obj_set_scrollable(scr, false);

	lv_obj_t *title = lv_label_create(scr);

	lv_label_set_text_fmt(title, "eastra + LVGL %d.%d", LVGL_VERSION_MAJOR,
			      LVGL_VERSION_MINOR);
	lv_obj_set_style_text_font(title, &lv_font_montserrat_24, 0);
	lv_obj_set_style_text_color(title, lv_color_hex(0x7fd4ff), 0);

	lv_obj_t *btn = lv_button_create(scr);

	lv_obj_add_event_cb(btn, button_event_cb, LV_EVENT_CLICKED, NULL);
	count_label = lv_label_create(btn);
	lv_label_set_text(count_label, "taps: 0");

	lv_obj_t *slider = lv_slider_create(scr);

	lv_obj_set_width(slider, lv_pct(70));
	/* The default track is thin; fatten the touch target so a
	 * finger with +-15 px of wobble still grabs it. */
	lv_obj_set_ext_click_area(slider, 15);
	lv_obj_add_event_cb(slider, slider_event_cb, LV_EVENT_VALUE_CHANGED, NULL);

	bar = lv_bar_create(scr);
	lv_obj_set_width(bar, lv_pct(70));
	lv_bar_set_value(bar, 50, LV_ANIM_OFF);

	lv_obj_t *spinner = lv_spinner_create(scr);

	lv_obj_set_size(spinner, 48, 48);
	lv_spinner_set_anim_params(spinner, 8000, 120);

	uptime_label = lv_label_create(scr);
	lv_label_set_text(uptime_label, "uptime: 0 s");

	lv_timer_create(uptime_timer_cb, 1000, NULL);
}

static int lvgl_start(void)
{
	/* A restart must not re-initialize the panel behind the live
	 * UI (ghosting) nor re-reset the touch controller. */
	if (lvgl_port_running()) {
		printk("lvgl: already running\n");
		return -EALREADY;
	}

	printk("lvgl: init %s\n", DT_LCD->name);

	if (DT_LCD_INIT() != 0) {
		printk("lvgl: display init failed\n");
		return -ENODEV;
	}

	const struct device *touch = NULL;

#ifdef DT_TOUCH
	if (DT_TOUCH_INIT() != 0)
		printk("lvgl: touch init failed (display only)\n");
	else
		touch = DT_TOUCH;
#endif

	int rc = lvgl_port_start(DT_LCD, touch, lvgl_demo_ui);

	if (rc != 0)
		printk("lvgl: port start failed: %d\n", rc);
	else
		printk("lvgl: started, touch the panel\n");
	return rc;
}

/** Application entry (eas/app.h): overrides the board's weak
 *  main() -- the demo UI boots with the system.  Only one
 *  application sample may be linked into an image. */
int main(void)
{
	return lvgl_start();
}

static void lvgl_cmd(struct eas_shell_cmd *self, uint32_t argc, char *argv[])
{
	(void)self;
	(void)argc;
	(void)argv;

	lvgl_start();
}

EAS_SHELL_CMD_ADD(lvgl, lvgl_cmd, "lvgl: LVGL demo on the board panel");
