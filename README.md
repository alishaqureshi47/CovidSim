# COVID Tag

CS60: Computer Networks Final Project

**Presentation video:** https://youtu.be/nM8kAD4sNgw

## About

COVID Tag is a two-player, real-world proximity game implemented using ESP32 microcontrollers. Inspired by the original Zombie Tag game, our project replaces traditional tagging with a COVID-inspired exposure system, where infection depends on how close players are to one another and how long they remain nearby.

One player starts as Patient Zero and the other starts healthy. The healthy player accumulates exposure points based on wireless signal strength (RSSI) and contact duration, and becomes infected once their exposure reaches 100 points. Devices communicate directly using ESP-NOW, without a Wi-Fi router or server.

The game is designed for two players. Players switch roles between rounds, so each player gets a turn as Patient Zero.

## Requirements Specification

See [cs60_final_requirements_spec.pdf](cs60_final_requirements_spec.pdf).

## Tech

- ESP32 microcontrollers (SparkFun ESP32 Thing Plus C)
- ESP-NOW for peer-to-peer wireless communication
- C/C++ using Arduino IDE (Espressif ESP32 board package, version 3.x)

## Project Structure

```
firmware/CovidTag/
  CovidTag.ino       radio, game state machine, LEDs
  protocol.h         message format shared by both boards
  game_logic.h/.cpp  peer tracking, exposure, ACK/retry, LED patterns (no Arduino code, so it can be unit tested)
tests/
  test_game_logic.cpp  unit tests for game_logic
```

## How to Run

1. In Arduino IDE, install **esp32 by Espressif** (3.x) from Boards Manager.
2. Open `firmware/CovidTag/CovidTag.ino`. The other files in that folder open as tabs.
3. Select **SparkFun ESP32 Thing Plus C** (or ESP32 Dev Module) and the board's port. If uploads fail, set **Tools → Upload Speed** to 115200.
4. Upload to both boards and open the Serial Monitor at 115200 baud.
5. Power both boards on. They find each other, the board with the lower MAC address becomes the coordinator, and the first round starts.

Pressing BOOT on the healthy player's board infects them instantly (for testing).

## Gameplay

- The healthy player gets a 10 second head start, then the round lasts 120 seconds.
- Exposure only counts when the boards are nearly touching (RSSI ≥ -40 dBm), at 10 points per second.
- The round ends when the healthy player reaches 100 points (Patient Zero wins) or the timer runs out (the healthy player wins).
- If a board goes silent for 10 seconds, the game pauses. It resumes when the board comes back, or ends with no winner after 30 more seconds. A board that reboots mid-round gets the game state back from the other board.

| LED | Meaning |
|---|---|
| Slow blinking | Searching for the other player |
| Short blink / double blink / rapid blinking | Healthy: infected player far / within about 6 m / close enough to infect |
| Solid / two dark gaps / fast flicker | Infected: healthy player far / within about 6 m / close enough to infect |
| Three blinks | Paused, lost the other board |
| Five quick blinks | Game over |

## RSSI Calibration

We measured median RSSI over 20 packets at each distance.

| Setup | Distance | Median RSSI (dBm) |
|---|---|---|
| Hand-held | Next to each other | about -57 to -60 |
| Hand-held | 3 m | about -63 |
| Hand-held | 12.4 m | about -73 |
| Hand-held, clear path | 2 m | -62 |
| Hand-held, behind someone's back | 2 m | -75 |
| Head-mounted | 1 m | -55 |
| Head-mounted, facing each other | 2 m | -60 |
| Head-mounted, one person turned around | 2 m | -60 |

A body between the boards dropped RSSI by about 13 dB, so players wear the boards on their heads. Fitting the path loss model RSSI(d) = RSSI(1 m) − 10·n·log10(d) to our hand-held data gives n ≈ 1.6. We first set the close threshold to about 1 to 2 m, but in playtesting we wanted infection to require real contact, so we raised it to -40 dBm.

## Testing

### Unit tests

From the repo root:

```
g++ -std=c++17 -I firmware/CovidTag tests/test_game_logic.cpp firmware/CovidTag/game_logic.cpp -o run_tests && ./run_tests
```

These test the exposure thresholds, RSSI median smoothing, timeouts, ACK/retry with exponential backoff, and LED patterns, without needing the boards.

### Hardware tests

| Test | What we did | What the Serial Monitor shows |
|---|---|---|
| Device discovery | Power on both boards | `found the other player`, `I'm the coordinator` on the lower-MAC board |
| Exposure and infection | Hold the boards together after `GO!` | `exposure=` goes up about 10 per second, then `I've been INFECTED` |
| Game termination | Let a round end each way | `GAME OVER: infected...` or `GAME OVER: time's up...`, then the next round with roles switched |
| Packet loss | Move far apart during play | `resends=` counts retransmissions, game keeps going |
| Disconnection | Move out of range for 10+ seconds | `game PAUSED` |
| Reconnection | Come back in range | `game RESUMED` with the same time left and exposure |
| Reboot | Press RESET on one board mid-round | `sending it the game state` on one board, `rejoined round` on the other |
| No reconnection | Unplug one board for 40+ seconds | `GAME OVER: no winner` |
