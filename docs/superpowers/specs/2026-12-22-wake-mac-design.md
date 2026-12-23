# Wake the Mac design

Status: draft, waiting for the owner's approval (issue #3). No code before that.

Approving it accepts the scope of version 1, the first tests (spikes) and the order of the
fallbacks. The spikes then choose how the board reaches the Mac.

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

`pmset -g` shows which one happens by itself: `sleep 0` means the Mac never goes to system sleep on its own, only the display turns off after `displaysleep` minutes. Version 1 must handle display off. Waking from system sleep is a goal to be measured, not promised: reports about keyboards waking Apple silicon Macs disagree.

## Facts checked in the code

- **Motion sensor:** the Interaction module has a PIR. `mosaico_interact_read_inputs()` gives `motion_detected`, the plain level of one pin. We found no range, hold time or false-alarm figures in the board support code, so we measure them. A PIR sees movement, not presence: someone sitting still looks like nobody.
- **USB:** the chip has one USB OTG controller, and ESP-Iris owns it to install firmware and read logs. Its USB descriptor is fixed inside the submodule, which we do not edit.
- **USB wake in the vendor example:** `usb_extend_screen` calls `tud_remote_wakeup()`, but its configuration descriptor does not declare remote wakeup, so by the USB rules the computer has no reason to enable it. It is not proof that this works.
- **Bluetooth:** the ESP32-S31 has Bluetooth LE, and the ESP-IDF example `examples/bluetooth/esp_hid_device` lists it as supported.
- **Camera:** works in the left slot only, so the Interaction module goes in the right slot when both are used. At configure time the camera component tries to patch the ESP-IDF checkout.

## Approaches to wake the Mac

| Approach | For | Against |
|---|---|---|
| **Bluetooth LE keyboard (recommended)** | Leaves USB to ESP-Iris. No software on the Mac. Works at the lock screen | Pairing once by hand. Waking from system sleep must be measured |
| USB keyboard | No pairing | Takes the USB port from ESP-Iris, so installing and reading logs need Wi-Fi or UART |
| Program on the Mac that reads the board over USB and runs `caffeinate -u` | Simplest firmware | Needs a program installed and running on the Mac. Cannot wake it from system sleep |

The first spike decides. If the Bluetooth keyboard cannot turn the display on, the fallback is the
program on the Mac: `caffeinate -u` turns the display on, and USB stays with ESP-Iris. The USB
keyboard comes last, because it breaks the goal of installing and logging through ESP-Iris over
USB. Changing the transport changes only `app_keyboard` and its setup; presence detection stays.

## Behavior

1. **Away:** no motion for a set time (first value: 5 minutes).
2. **Arrival:** motion while away. The board presses and releases one modifier key, which types nothing. First candidate: left Shift. Whether it turns the display on is not verified; the spike tests it and names another key if it fails.
3. **Present:** more motion only refreshes the timer. No more keys, so the Mac can still turn its display off by itself.

- After starting, the board counts as present until a full away period passes, so a restart never wakes the Mac.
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

1. The Bluetooth keyboard may not wake the display or the Mac. Tested first.
2. The PIR may trigger on its own or not reach the chair. Measured first.
3. Bluetooth, the screen and ESP-Iris share memory and radio time. Checked when they are joined.

## Testing

1. Unit tests for `presence_model`: arrival, repeated motion, restart, pause, no connection and clock limits.
2. Screen states in the simulator.
3. On the board: ten arrivals with the display off, and one normal day and one night counting false and missed wakes.

## Decisions for the owner

- Is turning the display on enough for version 1, with system sleep as a measured extra? (Proposed: yes.)
- Is it fine to leave the camera out until version 1 has data? (Proposed: yes.)
