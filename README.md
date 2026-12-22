# CYD QRIS Display

Firmware for the 2.8-inch ESP32-2432S028 CYD. It shows a WIB clock, date,
connection status and daily total; QRIS payment messages received by a Telegram
bot produce an animated green "LUNAS" screen with the amount, a saved
transaction and an Indonesian spoken notification. The touch screen opens a
five-item history. Daily totals and settings survive reboot.

## Wi-Fi and Telegram setup

No credentials are compiled into the firmware. Settings are saved in the
ESP32's local Preferences storage and survive restart or firmware updates.

- **First boot:** CYD starts its setup Wi-Fi. Scan the Wi-Fi QR code shown on
  the screen, then open `http://192.168.4.1` in a browser.
- Connect a phone to that network. If Android says it has no internet, choose
  to stay connected.
- Tap **Pindai Wi-Fi**, choose the internet network, enter its password and
  configure the Telegram bot token and chat ID. Press **Simpan dan sambungkan**.
  CYD restarts and joins the selected Wi-Fi.
- **Change Wi-Fi later:** tap **AKTIFKAN WEBUI** on the standby screen (or
  **WEBUI** on the history screen). Follow the same steps; no code change or
  re-flashing is needed. The web page can also update the Telegram token/chat ID.
- The setup UI also shows Wi-Fi and Telegram polling diagnostics, can send a
  Telegram test message, test the speaker, adjust speech volume/mute and screen
  brightness, choose one of three clock layouts and an animation style, and
  set a daily report hour.
- The **Media pembayaran** section can store up to four payment GIFs and four
  separate short WAV sounds. Choose and preview the active animation and sound
  independently, then delete files you no longer need. The selected GIF and
  sound play together; the built-in spoken “Pembayaran diterima” and transaction
  amount are announced afterwards. Choosing the built-in option restores the
  built-in animation or disables the custom sound.
- Media is stored in internal flash. GIF files must be at most 320×84 pixels
  and 320 KB. WAV files must be uncompressed PCM, mono, 8-bit, 8 kHz, and at
  most 80 KB. The WebUI shows used and remaining media storage; the four-slot
  limits are also subject to the partition's total free space. Convert audio
  to that format before uploading.
- Firmware code is organized by responsibility: `main.cpp` coordinates the
  device, `WebUI.cpp` serves the setup interface, and `MediaManager.cpp`
  handles media storage, validation, selection and upload routes.
- The clock and date remain visible in standby. Payment notifications replace
  that screen temporarily, then return to standby after 15 seconds.
- The setup WebUI is available only while its setup Wi-Fi is active. Touch the
  device screen to turn it off, or leave it idle for 10 minutes for automatic
  shutdown. The setup password is random for each activation and is encoded in
  the on-screen Wi-Fi QR code.

The setup network uses WPA2 with a fresh random password whenever WebUI is
activated. Scan the Wi-Fi QR code or read the password printed beside it. The
local setup page uses HTTP, not HTTPS; only enter credentials while connected
to your own CYD setup network.

## Telegram flow

The ESP32 polls the Telegram Bot API over HTTPS, so it can work remotely without
port-forwarding. Create a bot with [@BotFather](https://t.me/BotFather), then
send it a private message from your Telegram account. For payment notices,
MacroDroid must forward the notification as a **normal Telegram user message**
to that bot. The ESP32 accepts messages only from the configured chat ID and
only counts text containing `QRIS` and an amount such as `Rp 25.000`.

Important: calling the Bot API `sendMessage` with the bot token sends a message
as the bot; that message is not a user update for the ESP32's `getUpdates`
polling. If MacroDroid can only send messages using a bot token, use a cloud
relay (for example an HTTPS endpoint plus MQTT) instead of this direct bot
polling flow.

Get your numeric Telegram chat ID from a trusted chat-ID lookup bot. Do not
share the Telegram bot token: anyone with it can control your bot.

Supported commands from the allowed Telegram chat:

- `/status`, `/hariini`, `/riwayat`
- `/mute`, `/suara`, `/volume 0-100`
- `/test` to play a sample spoken amount

The device remembers the last processed Telegram update and recent payment
update IDs, preventing those updates from being counted again after a restart.
It sends one daily total/count report at 21:00 WIB by default; change the time
or disable the report in the setup UI.

## Build and flash

Open **Actions → Build CYD firmware → Run workflow** and download the
`cyd-qris-firmware` artifact. `cyd-qris-merged.bin` is the factory image to
flash at **address `0x0`** with an ESP32-compatible flasher. It contains no
Wi-Fi password or Telegram token; configure those using the setup page after
flashing. The artifact also includes the individual firmware, bootloader and
partition files.

For a local build, install PlatformIO and run:

```sh
pio run -e cyd
```

The application image is `.pio/build/cyd/firmware.bin`. GitHub Actions also
creates the merged factory image.

## Hardware notes

- Target: ESP32-2432S028, 320×240 ILI9341 display and XPT2046 touch controller.
- Common CYD pin map: display SPI GPIO 12/13/14, TFT CS 15, DC 2, backlight 21;
  touch SPI GPIO 25/39/32, touch CS 33 and IRQ 36.
- RGB LED defaults to GPIO 4/16/17 and active-low. The buzzer/speaker output
  defaults to GPIO 26.
- Speech uses the ESP32's 8-bit DAC on GPIO 26. It needs the CYD speaker's
  amplifier/driver path; do not connect a low-impedance speaker directly to a
  bare GPIO. If your board has only a piezo buzzer, spoken audio may not be
  intelligible.
- CYD revisions and clones may differ. Verify the silkscreen/pinout before
  connecting anything; edit the pin definitions in `platformio.ini` or
  `src/main.cpp` if needed.
- Touch raw coordinates vary by panel. If taps are misplaced, adjust the
  `TOUCH_*` calibration values and orientation flags near the top of
  `src/main.cpp`.

The clock uses NTP with WIB (UTC+7). The device needs internet access to
synchronize time and poll Telegram. History is local to the device; it is not
accounting or proof of payment.

The offline Indonesian voice pack is generated locally by
`tools/generate_voice_clips.py` with eSpeak NG's Indonesian voice. It is
synthetic, but uses slower pacing and a short pause before announcing the
amount. Regenerate it with `espeak-ng` installed; normal firmware builds use
the checked-in clips and need no speech service or extra API key.
