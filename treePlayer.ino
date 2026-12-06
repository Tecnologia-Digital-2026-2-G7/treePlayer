/*
  ESP32-S3 SuperMini + DFPlayer Mini (MP3-TF-16P V3.0) + audio-reactive WS2812B
  Libraries: DFRobotDFPlayerMini, Adafruit NeoPixel

  Wiring:
    DFPlayer link (UART):
      ESP32 TX (GPIO4) -> 1k resistor -> DFPlayer RX
      ESP32 RX (GPIO2) <- 1k resistor <- DFPlayer TX
      ESP32 5V          -> DFPlayer VCC
      ESP32 GND         -> DFPlayer GND
      Speaker (8 ohm)   -> DFPlayer SPK1 and SPK2

    Audio tap (GPIO1 = ADC1_CH0):
      DFPlayer DAC_L -> 1-10uF cap -> node A
      node A -> 10k -> 3V3
      node A -> 10k -> GND            (bias the signal to ~1.65 V)
      node A -> 1k   -> GPIO1

    WS2812B strip:
      GPIO8 -> 330 ohm -> DIN
      5V -> strip +5V (1000uF cap across 5V/GND at the strip), GND -> GND

  SD card (FAT32): /MP3/0001.mp3 ... /MP3/NNNN.mp3

  Serial commands (115200 baud):
    n = next, p = previous, s = pause, r = resume,
    + = volume up, - = volume down, 1..9 = play /MP3/000N.mp3

  Remote control: the esp_remote board sends the same commands over ESP-NOW
  (see remote_protocol.h). The MAC to put in its RECEIVER_MAC is printed at boot.

  FreeRTOS tasks:
    player  (core 1) - owns the DFPlayer: runs commands from its queue, polls module events
    console (core 0) - reads Serial and posts commands to the player queue
    leds    (core 0) - samples the DFPlayer's analog output and drives the LED strip;
                       the player posts playback events (play/pause/volume) to its queue
    ESP-NOW packets are received in the Wi-Fi driver's task (core 0) and posted
    to the player queue (remote.cpp)
*/

#include <Arduino.h>
#include "config.h"
#include "player.h"
#include "console.h"
#include "leds.h"
#include "remote.h"

// ---------- Hardware ----------
HardwareSerial dfSerial(1);
DFRobotDFPlayerMini dfPlayer;
Adafruit_NeoPixel strip(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);

// ---------- Queues ----------
QueueHandle_t playerQueue = nullptr;
QueueHandle_t ledsQueue = nullptr;

// ---------- State ----------
PlayerState playerState = {
  .volume = DEFAULT_VOLUME,
  .currentTrack = 1,
  .trackCount = FALLBACK_TRACK_COUNT,
  .lastPlayMs = 0,
};

// ---------- Task handles & arguments (must outlive the tasks) ----------
TaskHandle_t playerTaskHandle = nullptr;
TaskHandle_t consoleTaskHandle = nullptr;
TaskHandle_t ledsTaskHandle = nullptr;

PlayerTaskArgs playerArgs = { nullptr, &dfSerial, &dfPlayer, &playerState, nullptr };
ConsoleTaskArgs consoleArgs = { nullptr };
LedsTaskArgs ledsArgs = { &strip, nullptr };

static void halt(const __FlashStringHelper* msg) {
  Serial.println(msg);
  for (;;) delay(1000);
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println();

  // Queues
  playerQueue = xQueueCreate(PLAYER_QUEUE_LEN, sizeof(PlayerCmd));
  if (!playerQueue) halt(F("Failed to create player queue!"));

  ledsQueue = xQueueCreate(LEDS_QUEUE_LEN, sizeof(LedsEvent));
  if (!ledsQueue) halt(F("Failed to create LEDs queue!"));

  playerArgs.cmdQueue = playerQueue;
  playerArgs.ledsQueue = ledsQueue;
  consoleArgs.playerQueue = playerQueue;
  ledsArgs.eventQueue = ledsQueue;

  // Tasks
  if (
    xTaskCreatePinnedToCore(playerTask,
                            "player",
                            PLAYER_TASK_STACK,
                            &playerArgs,
                            PLAYER_TASK_PRIORITY,
                            &playerTaskHandle,
                            PLAYER_TASK_CORE)
    != pdPASS) {
    halt(F("Failed to start player task!"));
  }

  if (
    xTaskCreatePinnedToCore(consoleTask,
                            "console",
                            CONSOLE_TASK_STACK,
                            &consoleArgs,
                            CONSOLE_TASK_PRIORITY,
                            &consoleTaskHandle,
                            CONSOLE_TASK_CORE)
    != pdPASS) {
    halt(F("Failed to start console task!"));
  }

  if (
    xTaskCreatePinnedToCore(ledsTask,
                            "leds",
                            LEDS_TASK_STACK,
                            &ledsArgs,
                            LEDS_TASK_PRIORITY,
                            &ledsTaskHandle,
                            LEDS_TASK_CORE)
    != pdPASS) {
    halt(F("Failed to start LEDs task!"));
  }

  // Not fatal: the serial console keeps working without the remote.
  remoteBegin(playerQueue);
}

void loop() {
  // All work happens in FreeRTOS tasks; remove the Arduino loop task.
  vTaskDelete(NULL);
}
