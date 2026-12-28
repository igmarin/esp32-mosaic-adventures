# Wake the Mac design

Status: approved on 2026-12-23 (issue #3).

The approval covers the scope of version 1, the first tests (spikes) and the order of the
fallbacks. The spikes then choose how the board reaches the Mac: Bluetooth, decided on 2026-12-27
(issue #26, see "Bluetooth keyboard test").

## Intent

When I come back to my desk, the Mac's screen is already on. The board notices me with its motion sensor and wakes the Mac. I still unlock the Mac myself.

## Goals

- Arriving at the desk turns the Mac's display on without touching anything.
- Nothing is typed into the Mac, and the Mac is never unlocked by the board.
- The app installs and logs like the tuner, through `mosaico.py iris`.

## Non-goals for version 1

- Unlocking or logging in.
- Recognizing who arrived. The camera is a separate decision (see "Camera").
- Turning on a Mac that is shut down.
- Wi-Fi or accounts.

## Anti-goals

- Keeping the display on all day because the sensor sees movement.
- Waking the Mac at night for no reason.
- Storing or publishing anyone's image or face data.

## "Asleep" means two different things

| State | What it is | What it takes to wake it |
|---|---|---|
| Display off | macOS still runs; only the screen is off | User activity, such as a key press |
| System asleep | macOS is suspended | A key from a device that macOS lets wake it |

`pmset -g` shows which one happens by itself: `sleep 0` means the Mac never goes to system sleep on its own, only the display turns off after `displaysleep` minutes. Version 1 must handle display off. Waking from system sleep did not work in the test (see "Bluetooth keyboard test"), so version 1 needs a Mac that only turns its display off.

## Facts checked in the code

- **Motion sensor:** the Interaction module has a PIR. `mosaico_interact_read_inputs()` gives `motion_detected`, the plain level of one pin. We found no range, hold time or false-alarm figures in the board support code, so we measure them. A PIR sees movement, not presence: someone sitting still looks like nobody.
- **USB:** the chip has one USB OTG controller, and ESP-Iris owns it to install firmware and read logs. Its USB descriptor is fixed inside the submodule, which we do not edit.
- **USB wake in the vendor example:** `usb_extend_screen` calls `tud_remote_wakeup()`, but its configuration descriptor does not declare remote wakeup, so by the USB rules the computer has no reason to enable it. It is not proof that this works.
- **Bluetooth:** the ESP32-S31 has Bluetooth LE, and the ESP-IDF example `examples/bluetooth/esp_hid_device` lists it as supported.
- **Camera:** works in the left slot only, so the Interaction module goes in the right slot when both are used. At configure time the camera component tries to patch the ESP-IDF checkout.

## Approaches to wake the Mac

| Approach | For | Against |
|---|---|---|
| **Bluetooth LE keyboard (chosen)** | Leaves USB to ESP-Iris. No software on the Mac. Works at the lock screen | Pairing once by hand. Did not wake the Mac from system sleep |
| USB keyboard | No pairing | Takes the USB port from ESP-Iris, so installing and reading logs need Wi-Fi or UART |
| Program on the Mac that reads the board over USB and runs `caffeinate -u` | Simplest firmware | Needs a program installed and running on the Mac. Cannot wake it from system sleep |

The first spike decided for the Bluetooth keyboard. If it fails later, the fallback is the
program on the Mac: `caffeinate -u` turns the display on, and USB stays with ESP-Iris. The USB
keyboard comes last, because it breaks the goal of installing and logging through ESP-Iris over
USB. Changing the transport changes only `app_keyboard` and its setup; presence detection stays.

## Bluetooth keyboard test

Run on the board on 2026-12-27 with a throwaway app (issue #26). The key is left Shift, pressed for
50 ms and released. macOS writes in its power log which device turned the display on; a try counts
only if a key was sent and that log names the board, or the display stayed off.

| Test | Result |
|---|---|
| 1. Display off, Mac awake and locked | 10 of 10 turned it on, 0.12 to 0.24 s after the key (median 0.16 s) |
| 2. System asleep (`pmset sleepnow`) | 0 of 2 rounds woke it. The keys pressed on the board were never sent: there was no connection |
| 3. Reconnects by itself after a restart | 2 of 2. The one with a complete log connected 2.3 s after the board started. The owner accepted two tries instead of ten |
| 3. Works after an hour without use | Once: after 1 h 40 min without a key, with no disconnection in the log, the next key turned the display on. Ten tries are pending |
| 4. Text field focused | 10 of 10 keys reached the field and nothing was typed |

- **The Mac closes the connection when it is told to sleep**, within about a second, and the board did
  not get it back until something else woke the Mac. A different key would not help, because nothing
  can be sent. A third round is not counted: the Mac was woken by its own input before it slept. We
  stopped there instead of doing ten.
- After those three rounds the board reconnected by itself, about 1 to 8 s after the Mac was awake.
- **Reconnecting turns the display on without a key.** It happened in both restarts done with the
  display off: macOS named "Bluetooth LE HID Activity" as the cause. A connection that drops and
  comes back without a restart might do the same; that was not tested.
- **The fallback works:** in the 12 tries where no key was sent, `caffeinate -u` turned the display
  on every time.
- **Memory** with Bluetooth, the screen and ESP-Iris running: 200,119 bytes of internal RAM free
  (largest block 112,640) and 30,505,516 bytes of PSRAM. Before Bluetooth started, 254,383 bytes of
  internal RAM were free.

## Behavior

1. **Away:** no motion for a set time (first value: 5 minutes).
2. **Arrival:** motion while away. The board presses and releases one modifier key, left Shift, which types nothing and turns the display on (tested).
3. **Present:** more motion only refreshes the timer. No more keys, so the Mac can still turn its display off by itself.

- After starting, the board counts as present until a full away period passes, so a restart sends no key. The reconnection that follows can still turn the display on (see "Bluetooth keyboard test").
- With no Bluetooth connection the arrival is not queued. A key sent minutes later would surprise.
- The screen shows the connection, the state and a pause button. While paused, nothing is sent.
- The screen dims or turns off while away, so it does not light a dark room.

Known limit: the board cannot tell that I am sitting still, so it may go "away" while I read. The next movement then sends one key press, which should do nothing visible if the display is on.

## Parts

| Part | Job | Tests |
|---|---|---|
| `presence_model` (plain C) | Away, arrival and present from motion and time | Unit tests on the computer |
| `app_presence` | Opens the Interaction module and reads the sensor | On the board |
| `app_keyboard` | Bluetooth pairing, reconnection and the key press | On the board |
| `app_wake` (screen) | Connection, state and pause | Simulator |
| `main` | Connects them, as in the tuner | Build and board |

The app lives in `projects/wake_mac` and follows the tuner's layout and rules.

## Camera

Not in version 1. A PIR alone cannot tell me from someone else, a pet or a moving curtain, but a false wake only turns a locked screen on. Decide with data from version 1: if false wakes are rare, the camera is not worth its cost.

If we use it:
- Everything stays on the board. Espressif publishes `human_face_recognition` (MIT), with ESP32-S31 in its published timings.
- No photo is saved. Face data stays on the board, with a visible way to delete it.
- It needs light. A dark room must not block the wake, or must be a choice.

## Security and privacy

- The board acts as a keyboard, so the firmware can send only the wake key: no function takes other keys or text.
- New pairings are accepted only after a button press on the board.
- No personal data, Bluetooth addresses, photos or face data in this public repository or in logs pasted into issues.

## Risks, most serious first

1. Reconnecting over Bluetooth can turn the display on when nobody arrives. It happened in both restarts tested; a dropped connection without a restart is not tested.
2. The PIR may trigger on its own or not reach the chair. Measured first.
3. Bluetooth, the screen and ESP-Iris share memory and radio time. Checked when they are joined.

## Testing

1. Unit tests for `presence_model`: arrival, repeated motion, restart, pause, no connection and clock limits.
2. Screen states in the simulator.
3. On the board: ten arrivals with the display off, and one normal day and one night counting false and missed wakes.

## Decisions made by the owner

- Turning the display on is enough for version 1; waking from system sleep was a measured extra, and it does not work.
- The camera stays out until version 1 has data.
- Version 1 uses the Bluetooth keyboard (2026-12-27), with two restarts tested and one try after an hour without use.
