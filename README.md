# COVID Tag

CS60: Computer Networks Final Project

## About

COVID Tag is a multiplayer, real-world proximity game implemented using ESP32 microcontrollers. Inspired by the original Zombie Tag game, our project replaces traditional tagging with a COVID-inspired exposure system, where infection depends on how close players are to one another and how long they remain nearby.

One player starts as Patient Zero and the rest start healthy. Healthy players accumulate exposure points based on wireless signal strength (RSSI) and contact duration, and become infected once their exposure reaches 100 points. Devices communicate directly using ESP-NOW, without a Wi-Fi router or server.

Our initial implementation and demo will use two ESP32s, with the software designed to support additional players.

## Requirements Specification

See [cs60_final_requirements_spec.pdf](cs60_final_requirements_spec.pdf).

## Tech

- ESP32 microcontrollers
- ESP-NOW for peer-to-peer wireless communication
- C/C++ using Arduino IDE
