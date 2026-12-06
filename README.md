# Tree Player

MP3 player with audio-reactive LEDs, built on an **ESP32-S3 SuperMini** and a
**DFPlayer Mini (MP3-TF-16P V3.0)**. Songs play from an SD card. A WS2812B
strip shows a VU bar that follows the music and changes color on every bass
beat. Playback is controlled with single-key commands over USB serial or
with the wireless [`esp_remote`](../esp_remote) over ESP-NOW.

## Table of contents

- [Tree Player](#tree-player)
  - [Table of contents](#table-of-contents)
  - [Hardware](#hardware)
    - [Wiring](#wiring)
      - [DFPlayer (UART1, 9600 baud)](#dfplayer-uart1-9600-baud)
      - [Audio tap (GPIO1 = ADC1\_CH0)](#audio-tap-gpio1--adc1_ch0)
      - [WS2812B strip](#ws2812b-strip)
  - [SD card layout](#sd-card-layout)
  - [Building and uploading](#building-and-uploading)
  - [Usage](#usage)
  - [Remote control (ESP-NOW)](#remote-control-esp-now)
  - [How it works](#how-it-works)
    - [Audio analysis (`leds.cpp`)](#audio-analysis-ledscpp)
  - [Configuration](#configuration)
    - [Tuning tips](#tuning-tips)
  - [Troubleshooting](#troubleshooting)
  - [Files](#files)

## Hardware

| Part | Notes |
| ---- | ----- |
| ESP32-S3 SuperMini | Main controller |
| DFPlayer Mini (MP3-TF-16P) | MP3 decoder and 3 W amplifier |
| 8 Ω speaker | On SPK1 / SPK2 |
| WS2812B strip | 4 LEDs by default (`NUM_LEDS`) |
| microSD card | FAT32 |
| Passives | 1 kΩ (2 of these), 10 kΩ (2 of these), 330 Ω, 1-10 µF capacitor, 1000 µF capacitor (optional) |

### Wiring

#### DFPlayer (UART1, 9600 baud)

```txt
GPIO4 (TX) -> 1k -> DFPlayer RX
GPIO2 (RX) <- 1k <- DFPlayer TX
5V          -> DFPlayer VCC
GND         -> DFPlayer GND
Speaker     -> DFPlayer SPK1 + SPK2
```

#### Audio tap (GPIO1 = ADC1_CH0)

The DFPlayer can't report beats over serial, so the ESP32 listens to its
analog line output. The signal is AC-coupled and biased to mid-supply so the
ADC sees both halves of the waveform:

```text
DFPlayer DAC_L -> 1-10uF cap -> node A
node A -> 10k -> 3V3
node A -> 10k -> GND        (bias to ~1.65 V)
node A -> 1k  -> GPIO1
```

#### WS2812B strip

```text
GPIO8 -> 330 ohm -> DIN
5V    -> strip +5V   (1000uF cap across 5V/GND at the strip)
GND   -> strip GND
```

Keep `LED_BRIGHTNESS` low when the board is powered from USB.

## SD card layout

Format the card as FAT32 and put the songs in an `MP3` folder with 4-digit
names:

```tree
/MP3/0001.mp3
/MP3/0002.mp3
...
```

At boot the firmware asks the module how many files it has. Many MP3-TF-16P
clones don't answer that query; in that case it assumes
`FALLBACK_TRACK_COUNT` (5).

## Building and uploading

Use the Arduino IDE or `arduino-cli` with the **esp32 by Espressif** core
(tested with 3.3.12).

- **Board:** ESP32S3 Dev Module (`esp32:esp32:esp32s3`)
- **USB CDC On Boot: Enabled.** This is required: `Serial` must use the USB
  port (the SuperMini has native USB and no USB-UART chip).
- **Libraries:** `DFRobotDFPlayerMini`, `Adafruit NeoPixel` (tested with 1.15.6)

```sh
arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc -u -p /dev/ttyACM0 .
```

Close the Serial Monitor before uploading; it holds the port.

## Usage

Open a serial terminal at **115200 baud** and send single characters:

| Key | Action |
| --- | --- |
| `n` / `p` | Next / previous track |
| `s` / `r` | Pause / resume |
| `+` / `-` | Volume up / down (steps of 2, range 0-30, default 15) |
| `1`-`9` | Play `/MP3/000N.mp3` |

When a track ends, the next one starts automatically, wrapping around after
the last.

## Remote control (ESP-NOW)

The `esp_remote` board sends the same commands wirelessly. This firmware is
the source of truth for what can be sent: `remote_protocol.h` lists only
commands the player implements, and the remote keeps an identical copy of it.

At boot the player prints its MAC:

```text
ESP-NOW ready. Tree player MAC (RECEIVER_MAC on the remote): A4:CF:12:34:56:78
```

Put that address in `RECEIVER_MAC` in `esp_remote.ino`.

Each packet is 4 bytes:

| Byte | Field | Meaning |
| --- | --- | --- |
| 0 | `cmd` | `RemoteCmd` code (table below) |
| 1 | `seq` | Sender's packet counter (wraps after 255) |
| 2-3 | `arg` | `int16_t`, little-endian; track number for `PLAY_TRACK`, 0 otherwise |

| Code | `RemoteCmd` | Player command |
| --- | --- | --- |
| 1 | `REMOTE_CMD_NEXT` | `Next` |
| 2 | `REMOTE_CMD_PREV` | `Prev` |
| 3 | `REMOTE_CMD_PAUSE` | `Pause` |
| 4 | `REMOTE_CMD_RESUME` | `Resume` |
| 5 | `REMOTE_CMD_VOLUME_UP` | `VolumeUp` |
| 6 | `REMOTE_CMD_VOLUME_DOWN` | `VolumeDown` |
| 7 | `REMOTE_CMD_PLAY_TRACK` | `PlayTrack` (`arg` = track) |

Packets of the wrong size and unknown codes (including 0) are ignored and
logged. Valid ones are logged as `Remote: command C arg A (seq S)`.

**Adding a command:** add it to `PlayerCmdType` and `handleCommand()` in
`player.cpp`, append a code to `RemoteCmd` (never renumber), map it in
`toPlayerCmd()` in `remote.cpp`, then copy `remote_protocol.h` to the remote.

The receiver accepts packets from any sender and doesn't use `seq`; both
boards must be on the same Wi-Fi channel (the default, since neither joins a
network).

## How it works

The firmware runs as three FreeRTOS tasks, plus an ESP-NOW receive callback.
They communicate only through queues and share no mutable state.

```console
            commands                      playback events
console ───────────────▶ player ───────────────────────▶ leds
(core 0)  playerQueue   (core 1)        ledsQueue        (core 0)
 USB Serial     ▲         DFPlayer UART                   ADC + WS2812B
                │
ESP-NOW ────────┘
(Wi-Fi task, core 0)
```

| Task | Core | Role |
| --- | --- | --- |
| `player` | 1 | Owns the DFPlayer. Runs commands from its queue, polls module events (track finished, errors) and posts `Playing` / `Paused` / `VolumeChanged` to the LED queue. |
| `console` | 0 | Reads USB Serial and turns key presses into player commands. |
| `leds` | 0 | Samples the audio, detects level and beats, and drives the strip. |
| ESP-NOW callback | 0 | Runs in the Wi-Fi driver's task. Validates remote packets and posts them to the player queue. |

The `player` task has core 1 to itself because the DFPlayer UART interrupt is
installed on the core that calls `begin()`. The `leds` task busy-waits while
sampling, so it shares core 0 with the lightweight console instead.

### Audio analysis (`leds.cpp`)

Each frame (~17 ms):

1. **Sample:** 128 ADC readings at 8 kHz (`WINDOW`, `SAMPLE_US`).
2. **Measure:** remove the DC bias with a slow tracker, then take the RMS of
   the whole signal (*level*) and of a ~140 Hz low-pass (*bass*).
3. **Remove noise:** track the noise floor of each measurement with a minimum
   follower (drops fast, rises over ~10 s) and subtract it.
4. **Gain:** an automatic gain control (AGC) follows the loudest recent level
   and decays slowly. The bar length is *level / AGC*, with fast attack and
   slow release.
5. **Beats:** a beat is bass that exceeds its running average by
   `BEAT_RATIO` and is above the bass noise floor. Each beat flashes the
   strip and shifts the hue.

Playback events from the player adjust the analysis:

- **Playing** (track start, resume, auto-advance): reset the gain and ignore
  the first 250 ms (`SETTLE_MS`), so the DFPlayer's start-up pop isn't taken
  as music.
- **VolumeChanged:** reset the gain so a quieter signal shows up right away.
- **Paused:** fade the strip out.

**Why all thresholds are relative:** the DFPlayer's line output scales with
its volume. Measured RMS at the ADC, in counts:

| Condition | Level |
| --- | --- |
| Volume 0 (ADC noise) | ~5 |
| Paused, volume 15 | ~10 |
| Music, volume 15 | ~13-20 |
| Music, volume 29 | ~190 |

Fixed thresholds tuned for loud playback never trigger at the default volume.
That's why the noise gate, beat threshold and AGC floor are expressed relative
to the measured noise floor.

## Configuration

Everything is set in `config.h`:

| Setting | Default | Meaning |
| --- | --- | --- |
| `DEFAULT_VOLUME` | 15 | Volume at boot (0-30) |
| `VOLUME_STEP` | 2 | Change per `+` / `-` |
| `FALLBACK_TRACK_COUNT` | 5 | Track count if the module can't report it |
| `NUM_LEDS` | 4 | LEDs on the strip |
| `LED_BRIGHTNESS` | 80 | Global brightness (0-255) |
| `NOISE_MARGIN` | 1.2 | Multiple of the noise floor treated as silence |
| `FLOOR_RISE` | 0.002 | How fast the noise floor rises (per frame) |
| `BEAT_RATIO` | 1.4 | How far bass must jump above its average to count as a beat |
| `BEAT_MIN_SNR` | 1.0 | Minimum bass relative to bass noise for a beat |
| `BEAT_HOLDOFF_MS` | 180 | Minimum time between beats |
| `AGC_FLOOR_SNR` | 1.0 | Lowest gain reference, as a multiple of the noise floor |
| `AGC_DECAY` | 0.996 | Per-frame gain decay (~3 s half-life) |
| `SETTLE_MS` | 250 | Audio ignored after play/resume |
| `DEBUG_LEVELS` | 0 | Set to 1 to print level, bass, noise and gain to Serial |

### Tuning tips

- Set `DEBUG_LEVELS 1` and watch the serial output while music plays.
- **Too many beats:** raise `BEAT_RATIO` or `BEAT_MIN_SNR`.
- **Too few beats:** lower them.
- **Bar flickers during quiet passages:** raise `NOISE_MARGIN`.
- **Weak response at low volume:** at volume 15, music is only ~7 mV RMS above
  the noise. A small amplifier stage (one transistor or an op-amp) between
  DAC_L and GPIO1 gives a much cleaner signal.

## Troubleshooting

| Symptom | Likely cause |
| --- | --- |
| `DFPlayer init failed ... Retrying...` | Check wiring, 5 V power and the SD card (FAT32, `/MP3` folder). Resetting only the ESP32 can leave the DFPlayer mid-command; power-cycle both. |
| `File count not supported by this module` | Normal for many clones; set `FALLBACK_TRACK_COUNT` to the number of songs. |
| Upload fails: port busy | Close the Serial Monitor. |
| No serial output or commands ignored | Enable **USB CDC On Boot**. |
| LEDs barely react | Check the audio tap wiring, then tune with `DEBUG_LEVELS 1`. |
| Remote shows `sin receptor` | `RECEIVER_MAC` on the remote doesn't match the MAC printed at boot, or the player is off. |
| `Remote: ignored N-byte packet` | The remote has an old copy of `remote_protocol.h`; copy it again. |

## Files

| File | Contents |
| --- | --- |
| `treePlayer.ino` | Wiring notes, queue and task creation |
| `config.h` | Pins, defaults, tuning constants, task settings |
| `player.h/.cpp` | DFPlayer task, command queue, playback state |
| `console.h/.cpp` | Serial command task |
| `leds.h/.cpp` | Audio analysis and LED rendering task |
| `remote.h/.cpp` | ESP-NOW receiver for the remote |
| `remote_protocol.h` | Wire format shared with `esp_remote` (source of truth) |
