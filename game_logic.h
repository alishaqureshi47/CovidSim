#pragma once
#include <stdint.h>
#include "protocol.h"

const int RSSI_CLOSE = -40;                // boards nearly touching
const int RSSI_MEDIUM = -68;               // medium range, LED warning only
const int RATE_CLOSE = 5;                  // exposure points per second when close
const int RATE_MEDIUM = 0;                 // only close contact infects
const float INFECTION_THRESHOLD = 100.0f;
const int RSSI_HISTORY = 5;                // median over  last 5 packets

const uint32_t FRESH_MS = 1500;            // other player only counts for exposure if heard within 1.5 s
const uint32_t DISCONNECT_MS = 10000;      // disconnected after 10 s of silence

enum Phase {
  PHASE_SEARCHING,
  PHASE_COUNTDOWN,              
  PHASE_PLAYING,
  PHASE_PAUSED,                          
  PHASE_GAME_OVER
};

struct Peer {                              // everything we know about the other player
  bool known;
  uint8_t mac[6];
  uint8_t status;
  uint8_t exposure;                        // kept so we can restore it if they reboot
  uint32_t session;                        // session from their latest packet (0 = not in a game)
  int rssiHist[RSSI_HISTORY];              // circular buffer
  int rssiCount;
  int rssiNext;
  uint32_t lastHeardMs;
};

void peerReset(Peer &p);
void peerRecord(Peer &p, const uint8_t mac[6], const Msg &m, int rssi, uint32_t nowMs, bool takeState);
int peerMedianRssi(const Peer &p);
bool peerFresh(const Peer &p, uint32_t nowMs);
bool peerConnected(const Peer &p, uint32_t nowMs);

bool macEqual(const uint8_t a[6], const uint8_t b[6]);
bool macLess(const uint8_t a[6], const uint8_t b[6]);   // lower MAC = coordinator
int rateForRssi(int rssi);
int exposureRate(const Peer &other, uint32_t nowMs);