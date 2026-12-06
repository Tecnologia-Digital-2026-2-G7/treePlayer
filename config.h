#pragma once

// ---------- DFPlayer wiring ----------
// Pins match the single-sided receiver PCB (receptor_v2): with 43/44/7 the UART
// and audio traces cross, which can't be routed on one copper layer.
#define DF_TX_PIN   4    // ESP32 TX -> DFPlayer RX (through 1k resistor)
#define DF_RX_PIN   2    // ESP32 RX <- DFPlayer TX (through 1k resistor)
#define DF_BAUD     9600

// ---------- Playback defaults ----------
#define DEFAULT_VOLUME       15  // 0..30
#define VOLUME_STEP          1
#define FALLBACK_TRACK_COUNT 5   // used when the module can't report its file count

// ---------- FreeRTOS ----------
// The S3 is dual-core. The player owns the DFPlayer UART (its interrupt is
// installed on the core that calls begin()), so it gets core 1 to itself;
// the console only polls USB Serial and runs on core 0.
#define PLAYER_TASK_CORE      1
#define PLAYER_TASK_STACK     4096
#define PLAYER_TASK_PRIORITY  2
#define PLAYER_QUEUE_LEN      8

#define CONSOLE_TASK_CORE     0
#define CONSOLE_TASK_STACK    3072
#define CONSOLE_TASK_PRIORITY 1

// ---------- Audio-reactive LEDs ----------
// The DFPlayer can't report beats over serial, so its DAC_L output is sampled
// with the ADC (biased to ~1.65 V, see treePlayer.ino for the circuit).
#define AUDIO_PIN       1       // ADC1_CH0 (ADC1 keeps working with ESP-NOW/WiFi on)
#define LED_PIN         8       // WS2812B DIN (through 330 ohm)
#define NUM_LEDS        6
#define LED_BRIGHTNESS  80      // 0..255 (keep low when powering from USB)

#define SAMPLE_US       125     // 8 kHz sampling
#define WINDOW          128     // samples per analysis window (~16 ms)
#define BASS_ALPHA      0.11f   // one-pole low-pass, cutoff ~140 Hz
// The DFPlayer's DAC output scales with its volume (measured RMS at the ADC:
// ~5 counts of noise at volume 0, ~10 paused and ~13-20 with music at volume 15,
// ~190 at volume 29), so all
// thresholds are relative to a noise floor tracked at runtime.
#define NOISE_MARGIN    1.2f    // treat up to this x noise floor as silence
#define FLOOR_RISE      0.002f  // per-frame noise-floor rise (~10 s); it drops fast
#define BEAT_RATIO      1.4f    // bass must exceed its average by this factor
#define BEAT_MIN_SNR    1.0f    // bass above noise must also exceed bass noise x this
#define BEAT_HOLDOFF_MS 180     // minimum time between beats
#define AGC_FLOOR_SNR   1.0f    // lowest gain reference, as a multiple of the noise floor
#define AGC_DECAY       0.996f  // per-frame AGC decay (~3 s half-life)
#define SETTLE_MS       250     // ignore audio this long after play/resume (DFPlayer pop)
#define DEBUG_LEVELS    0       // 1 = print level/bass/agc to Serial for tuning

// Sampling busy-waits for ~16 ms per frame, so it lives on core 0 next to the
// (lightweight) console, leaving core 1 to the DFPlayer.
#define LEDS_TASK_CORE      0
#define LEDS_TASK_STACK     4096
#define LEDS_TASK_PRIORITY  1
#define LEDS_QUEUE_LEN      8
