/*
 * The MIT License (MIT)
 *
 * Copyright (c) 2021, Ha Thach (tinyusb.org)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 */

#include "bsp/board_api.h"
#include "tusb.h"
#include "hid.h"
#include "resident_keyboard.h"
#include "usb_gamepad.h"
#include <cstring>

//--------------------------------------------------------------------+
// MACRO TYPEDEF CONSTANT ENUM DECLARATION
//--------------------------------------------------------------------+

// If your host terminal support ansi escape code such as TeraTerm
// it can be use to simulate mouse cursor movement within terminal
#define USE_ANSI_ESCAPE   0

#define MAX_REPORT  4


// TinyUSB instance is only unique within a device, not across hubs.
struct hid_slot {
  uint8_t dev_addr, instance, report_count;
  tuh_hid_report_info_t report_info[MAX_REPORT];
};
static hid_slot hid_info[CFG_TUH_HID];

static int find_slot(uint8_t dev_addr, uint8_t instance, bool allocate) {
  for (unsigned i = 0; i < CFG_TUH_HID; ++i)
    if (hid_info[i].dev_addr == dev_addr && hid_info[i].instance == instance)
      return (int)i;
  if (allocate) {
    for (unsigned i = 0; i < CFG_TUH_HID; ++i) {
      if (!hid_info[i].dev_addr) {
        hid_info[i] = {};
        hid_info[i].dev_addr = dev_addr;
        hid_info[i].instance = instance;
        return (int)i;
      }
    }
  }
  return -1;
}

static void keyboard_report(int slot, const uint8_t *report, uint16_t len) {
  if (slot < 0 || !report || len < sizeof(hid_keyboard_report_t)) return;
  hid_keyboard_report_t copy;
  memcpy(&copy, report, sizeof(copy));
  ch_keyboard_usb_report((unsigned)slot, &copy);
}

static void process_mouse_report(hid_mouse_report_t const * report);
static void process_generic_report(uint8_t dev_addr, uint8_t instance, uint8_t const* report, uint16_t len);

//--------------------------------------------------------------------+
// TinyUSB Callbacks
//--------------------------------------------------------------------+

// Invoked when device with hid interface is mounted
// Report descriptor is also available for use. tuh_hid_parse_report_descriptor()
// can be used to parse common/simple enough descriptor.
// Note: if report descriptor length > CFG_TUH_ENUMERATION_BUFSIZE, it will be skipped
// therefore report_desc = NULL, desc_len = 0
void tuh_hid_mount_cb(uint8_t dev_addr, uint8_t instance, uint8_t const* desc_report, uint16_t desc_len)
{
  TU_LOG2("HID device address = %d, instance = %d is mounted\r\n", dev_addr, instance);

  // Interface protocol (hid_interface_protocol_enum_t)
  const char* protocol_str[] = { "None", "Keyboard", "Mouse" };
  (void) protocol_str; // TU_LOG2 may be compiled out
  uint8_t const itf_protocol = tuh_hid_interface_protocol(dev_addr, instance);

  TU_LOG2("HID Interface Protocol = %s\r\n", protocol_str[itf_protocol]);

  // By default host stack will use activate boot protocol on supported interface.
  // Therefore for this simple example, we only need to parse generic report descriptor (with built-in parser)
  const int slot = find_slot(dev_addr, instance, true);
  if (slot >= 0 && itf_protocol == HID_ITF_PROTOCOL_NONE && desc_report && desc_len) {
    auto &info = hid_info[slot];
    info.report_count = tuh_hid_parse_report_descriptor(info.report_info, MAX_REPORT, desc_report, desc_len);
  }
  // gamepads: the device ids and the layout of the descriptor (usb_gamepad.cpp)
  if (slot >= 0)
    ch_usb_gamepad_mount((unsigned)slot, dev_addr, instance, itf_protocol, desc_report, desc_len);

  // request to receive report
  // tuh_hid_report_received_cb() will be invoked when report is available
  if ( !tuh_hid_receive_report(dev_addr, instance) )
  {
    TU_LOG2("Error: cannot request to receive report\r\n");
  }
}

// Invoked when device with hid interface is un-mounted
void tuh_hid_umount_cb(uint8_t dev_addr, uint8_t instance)
{
  TU_LOG2("HID device address = %d, instance = %d is unmounted\r\n", dev_addr, instance);
  const int slot = find_slot(dev_addr, instance, false);
  if (slot >= 0) {
    ch_keyboard_usb_report((unsigned)slot, nullptr);
    ch_usb_gamepad_umount((unsigned)slot);
    hid_info[slot] = {};
  }
}


// Invoked when received report from device via interrupt endpoint
void tuh_hid_report_received_cb(uint8_t dev_addr, uint8_t instance, uint8_t const* report, uint16_t len)
{
  uint8_t const itf_protocol = tuh_hid_interface_protocol(dev_addr, instance);
/*
  FIL f;
  f_open(&f, "1.log", FA_OPEN_APPEND | FA_WRITE);
  char tmp[64];
  snprintf(tmp, 64, "USB report itf_protocol %d; len: %d mod: %02Xh kc0: %02Xh\n",
      itf_protocol,
      len,
      ((hid_keyboard_report_t const*)report)->modifier,
      ((hid_keyboard_report_t const*)report)->keycode[0]
  );
  UINT bw;
  f_write(&f, tmp, strlen(tmp), &bw); 
  f_close(&f);
*/
  // A zero-length report is legal idle traffic of some receivers
  if (!report || !len) {
    tuh_hid_receive_report(dev_addr, instance);
    return;
  }
  // 0810:0001 announces boot keyboard/mouse but sends joystick reports
  {
    const int slot = find_slot(dev_addr, instance, false);
    if (slot >= 0 && ch_usb_gamepad_boot_impostor((unsigned)slot)) {
      ch_usb_gamepad_vendor_report((unsigned)slot, report, len);
      tuh_hid_receive_report(dev_addr, instance);
      return;
    }
  }

  switch (itf_protocol)
  {
    case HID_ITF_PROTOCOL_KEYBOARD:
      TU_LOG2("HID receive boot keyboard report\r\n");
      keyboard_report(find_slot(dev_addr, instance, true), report, len);
    break;

    case HID_ITF_PROTOCOL_MOUSE:
      TU_LOG2("HID receive boot mouse report\r\n");
      if (report && len >= sizeof(hid_mouse_report_t))
          process_mouse_report( (hid_mouse_report_t const*) report );
    break;

    default:
      // Generic report requires matching ReportID and contents with previous parsed report info
      process_generic_report(dev_addr, instance, report, len);
    break;
  }

  // continue to request to receive report
  if ( !tuh_hid_receive_report(dev_addr, instance) )
  {
    TU_LOG2("Error: cannot request to receive report\r\n");
  }
}

//--------------------------------------------------------------------+
// Keyboard
//--------------------------------------------------------------------+

//--------------------------------------------------------------------+
// Mouse
//--------------------------------------------------------------------+

void cursor_movement(int8_t x, int8_t y, int8_t wheel)
{
#if USE_ANSI_ESCAPE
  // Move X using ansi escape
  if ( x < 0)
  {
    TU_LOG2(ANSI_CURSOR_BACKWARD(%d), (-x)); // move left
  }else if ( x > 0)
  {
    TU_LOG2(ANSI_CURSOR_FORWARD(%d), x); // move right
  }

  // Move Y using ansi escape
  if ( y < 0)
  {
    TU_LOG2(ANSI_CURSOR_UP(%d), (-y)); // move up
  }else if ( y > 0)
  {
    TU_LOG2(ANSI_CURSOR_DOWN(%d), y); // move down
  }

  // Scroll using ansi escape
  if (wheel < 0)
  {
    TU_LOG2(ANSI_SCROLL_UP(%d), (-wheel)); // scroll up
  }else if (wheel > 0)
  {
    TU_LOG2(ANSI_SCROLL_DOWN(%d), wheel); // scroll down
  }

  TU_LOG2("\r\n");
#else
  TU_LOG2("(%d %d %d)\r\n", x, y, wheel);
#endif
}

static void process_mouse_report(hid_mouse_report_t const * report)
{
  /**

  //------------- button state  -------------//
  uint8_t button_changed_mask = report->buttons ^ prev_report.buttons;
  if ( button_changed_mask & report->buttons)
  {
    TU_LOG2(" %c%c%c ",
       report->buttons & MOUSE_BUTTON_LEFT   ? 'L' : '-',
       report->buttons & MOUSE_BUTTON_MIDDLE ? 'M' : '-',
       report->buttons & MOUSE_BUTTON_RIGHT  ? 'R' : '-');
  }

  //------------- cursor movement -------------//
  cursor_movement(report->x, report->y, report->wheel);
  */
}

//--------------------------------------------------------------------+
// Generic Report
//--------------------------------------------------------------------+
static void process_generic_report(uint8_t dev_addr, uint8_t instance, uint8_t const* report, uint16_t len)
{
  const int slot = find_slot(dev_addr, instance, false);
  if (slot < 0 || !report || !len) return;
  // known pads whose descriptor cannot be used (DS4, DS5, F710 D mode, clones)
  if (ch_usb_gamepad_vendor_report((unsigned)slot, report, len)) return;
  uint8_t const * const full_report = report;
  uint16_t const full_len = len;
  uint8_t const rpt_count = hid_info[slot].report_count;
  tuh_hid_report_info_t* rpt_info_arr = hid_info[slot].report_info;
  tuh_hid_report_info_t* rpt_info = NULL;

  if ( rpt_count == 1 && rpt_info_arr[0].report_id == 0)
  {
    // Simple report without report ID as 1st byte
    rpt_info = &rpt_info_arr[0];
  }else
  {
    // Composite report, 1st byte is report ID, data starts from 2nd byte
    uint8_t const rpt_id = report[0];

    // Find report id in the array
    for(uint8_t i=0; i<rpt_count; i++)
    {
      if (rpt_id == rpt_info_arr[i].report_id )
      {
        rpt_info = &rpt_info_arr[i];
        break;
      }
    }

    report++;
    len--;
  }

  if (!rpt_info)
  {
    // TinyUSB's parser gave up on this descriptor: a pad decoded by its own
    ch_usb_gamepad_layout_report((unsigned)slot, full_report, full_len);
    TU_LOG2("Couldn't find the report info for this report !\r\n");
    return;
  }

  // For complete list of Usage Page & Usage checkout src/class/hid/hid.h. For examples:
  // - Keyboard                     : Desktop, Keyboard
  // - Mouse                        : Desktop, Mouse
  // - Gamepad                      : Desktop, Gamepad
  // - Consumer Control (Media Key) : Consumer, Consumer Control
  // - System Control (Power key)   : Desktop, System Control
  // - Generic (vendor)             : 0xFFxx, xx
  if ( rpt_info->usage_page == HID_USAGE_PAGE_DESKTOP )
  {
    switch (rpt_info->usage)
    {
      case HID_USAGE_DESKTOP_KEYBOARD:
        TU_LOG1("HID receive keyboard report\r\n");
        // Assume keyboard follow boot report layout
        keyboard_report(slot, report, len);
      break;

      case HID_USAGE_DESKTOP_MOUSE:
        TU_LOG1("HID receive mouse report\r\n");
        // Assume mouse follow boot report layout
        if (report && len >= sizeof(hid_mouse_report_t))
          process_mouse_report( (hid_mouse_report_t const*) report );
      break;

      case HID_USAGE_DESKTOP_GAMEPAD:
      case HID_USAGE_DESKTOP_JOYSTICK:
        ch_usb_gamepad_generic_report((unsigned)slot, full_report, full_len,
                                      full_report != report);
      break;

      default: break;
    }
  }
}
