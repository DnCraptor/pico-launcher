# Classic Handhelds: browser status and footer extensions

`src/ui/ui_browser_chrome.h` is the internal integration contract for the
resident browser. It is not yet an exported fixed-address ABI.

* Call `ui_browser_set_storage_services()` with the flags for positively
  detected storage or initialized application services. The stock launcher
  reports FLASH only after its JEDEC capacity probe succeeds, and PSRAM
  after the RP2350 CS1 read-ID probe succeeds. It does not allocate PSRAM or
  leave its memory window enabled. The indicator is FLASH, PSRAM, FLASH/PSRAM, or absent. It is not
  the selected cartridge destination; that remains the application's choice.
* Call `ui_browser_set_footer_items(items, count)` with additional key/label
  pairs. This borrows the array and strings, which must remain valid until
  replacement or clearing. Use constant arrays in flash where possible. The
  extension changes presentation only; it does not bind keys or execute
  actions. For application integration prefer `ch_browser_run_ex()` and its
  hotkey registration table, which couples dispatch and footer hints and
  updates them with the selection (see [Common](classic-handhelds-common.md)).
* `ui_browser_set_footer_items(NULL, 0)` clears the extension. The owner must
  clear it before leaving/unloading an application context. The current
  browser draws the hints on its next redraw.
* When all hints fit, the stock right-aligned hints remain right-aligned.
  Otherwise Tab cycles through pages (`Tab+` at the right). Items stay intact
  where possible; a single item wider than a page is clipped to that page.
  The file viewer and editor retain their own footer behavior.

No dynamic memory or PSRAM is used by this module. The future public service
ABI can expose these calls once resident data ownership is established.

Host layout test (no Pico SDK required):

```sh
cc -std=c11 -Wall -Wextra -Werror tests/ui_browser_chrome_test.c \
    src/ui/ui_browser_chrome.c -o /tmp/ui_browser_chrome_test
/tmp/ui_browser_chrome_test
```
