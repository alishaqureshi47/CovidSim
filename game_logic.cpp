#include "game_logic.h"
#include <string.h>

bool macEqual(const uint8_t a[6], const uint8_t b[6]) {
  for (int i = 0; i < 6; i++) {
    if (a[i] != b[i]) {
      return false;
    }
  }
  return true;
}

bool macLess(const uint8_t a[6], const uint8_t b[6]) {   // compares byte by byte, first byte first
  for (int i = 0; i < 6; i++) {
    if (a[i] < b[i]) {
      return true;
    }
    if (a[i] > b[i]) {
      return false;
    }
  }
  return false;                            // equal
}

void peerReset(Peer &p) {
  p.known = false;
  p.status = STATUS_HEALTHY;
  p.exposure = 0;
  p.session = 0;
  p.rssiCount = 0;
  p.rssiNext = 0;
  p.lastHeardMs = 0;
}

void peerRecord(Peer &p, const uint8_t mac[6], const Msg &m, int rssi, uint32_t nowMs, bool takeState) {
  if (!p.known) {                          // first packet from them
    p.known = true;
    memcpy(p.mac, mac, 6);
  }
  p.lastHeardMs = nowMs;
  p.session = m.sessionId;
  p.rssiHist[p.rssiNext] = rssi;
  p.rssiNext = (p.rssiNext + 1) % RSSI_HISTORY;
  if (p.rssiCount < RSSI_HISTORY) {
    p.rssiCount = p.rssiCount + 1;
  }
  if (takeState) {                         // only trust status from our current session
    p.status = m.status;
    p.exposure = m.exposure;
  }
}

int peerMedianRssi(const Peer &p) {
  if (p.rssiCount == 0) {
    return -127;                           // no readings counts as far
  }
  int sorted[RSSI_HISTORY];
  for (int i = 0; i < p.rssiCount; i++) {
    sorted[i] = p.rssiHist[i];
  }
  for (int i = 1; i < p.rssiCount; i++) {  // insertion sort
    int key = sorted[i];
    int j = i - 1;
    while (j >= 0 && sorted[j] > key) {
      sorted[j + 1] = sorted[j];
      j = j - 1;
    }
    sorted[j + 1] = key;
  }
  int mid = p.rssiCount / 2;
  if (p.rssiCount % 2 == 1) {
    return sorted[mid];
  }
  return (sorted[mid - 1] + sorted[mid]) / 2;
}

bool peerFresh(const Peer &p, uint32_t nowMs) {
  return p.known && (nowMs - p.lastHeardMs <= FRESH_MS);   // unsigned subtraction handles millis() wraparound
}

bool peerConnected(const Peer &p, uint32_t nowMs) {
  return p.known && (nowMs - p.lastHeardMs <= DISCONNECT_MS);
}

int rateForRssi(int rssi) {
  if (rssi >= RSSI_CLOSE) {
    return RATE_CLOSE;
  }
  if (rssi >= RSSI_MEDIUM) {
    return RATE_MEDIUM;
  }
  return 0;
}

int exposureRate(const Peer &other, uint32_t nowMs) {     // points per second I'm getting right now
  if (other.status != STATUS_INFECTED) {
    return 0;
  }
  if (!peerFresh(other, nowMs)) {          // stale, counts for nothing
    return 0;
  }
  return rateForRssi(peerMedianRssi(other));
}