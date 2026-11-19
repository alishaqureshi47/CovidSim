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

bool macLess(const uint8_t a[6], const uint8_t b[6]) {   //compares byte by byte, first byte first
  for (int i = 0; i < 6; i++) {
    if (a[i] < b[i]) {
      return true;
    }
    if (a[i] > b[i]) {
      return false;
    }
  }
  return false; //equal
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
  if (!p.known) {  // first packet from them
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
  if (takeState) { // only trust status from our current session
    p.status = m.status;
    p.exposure = m.exposure;
  }
}

int peerMedianRssi(const Peer &p) {
  if (p.rssiCount == 0) {
    return -127;  //no readings counts as far
  }
  int sorted[RSSI_HISTORY];
  for (int i = 0; i < p.rssiCount; i++) {
    sorted[i] = p.rssiHist[i];
  }
  for (int i = 1; i < p.rssiCount; i++) { //insertion sort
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
  return p.known && (nowMs - p.lastHeardMs <= FRESH_MS);   //unsigned subtraction handles millis() wraparound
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

int exposureRate(const Peer &other, uint32_t nowMs) { //points per second I'm getting right now
  if (other.status != STATUS_INFECTED) {
    return 0;
  }
  if (!peerFresh(other, nowMs)) { //stale, counts for nothing
    return 0;
  }
  return rateForRssi(peerMedianRssi(other));
}

ReliableSender::ReliableSender() {
  retransmissions = 0;
  gaveUp = 0;
  for (int s = 0; s < MAX_PENDING; s++) {
    slots[s].active = false;
  }
}

bool ReliableSender::add(const Msg &m, uint32_t nowMs) {
  for (int s = 0; s < MAX_PENDING; s++) {
    if (slots[s].active) {
      continue;
    }
    slots[s].active = true;
    slots[s].msg = m;
    slots[s].sends = 0;
    slots[s].nextSendMs = nowMs;           // send right away
    slots[s].backoffMs = RETRY_BASE_MS;
    return true;
  }
  return false;                            // every slot was busy
}

void ReliableSender::onAck(uint32_t ackSeq) {
  for (int s = 0; s < MAX_PENDING; s++) {
    if (slots[s].active && slots[s].msg.seq == ackSeq) {
      slots[s].active = false;
    }
  }
}

bool ReliableSender::nextToSend(uint32_t nowMs, Msg &out) {
  for (int s = 0; s < MAX_PENDING; s++) {
    Pending &p = slots[s];
    if (!p.active) {
      continue;
    }
    if ((int32_t)(nowMs - p.nextSendMs) < 0) {   // not time yet (signed compare handles wraparound)
      continue;
    }
    if (p.sends >= MAX_SENDS) {            // tried enough, give up
      p.active = false;
      gaveUp = gaveUp + 1;
      continue;
    }
    out = p.msg;
    if (p.sends > 0) {                     // a resend, not the first send
      retransmissions = retransmissions + 1;
    }
    p.sends = p.sends + 1;
    p.nextSendMs = nowMs + p.backoffMs;
    p.backoffMs = p.backoffMs * 2;         // exponential backoff
    if (p.backoffMs > RETRY_MAX_MS) {
      p.backoffMs = RETRY_MAX_MS;
    }
    return true;
  }
  return false;
}

bool ReliableSender::hasPending(uint8_t type) const {
  for (int s = 0; s < MAX_PENDING; s++) {
    if (slots[s].active && slots[s].msg.type == type) {
      return true;
    }
  }
  return false;
}

int ReliableSender::activeCount() const {
  int n = 0;
  for (int s = 0; s < MAX_PENDING; s++) {
    if (slots[s].active) {
      n = n + 1;
    }
  }
  return n;
}

LedPattern choosePattern(Phase phase, uint8_t myStatus, const Peer &other, uint32_t nowMs) {
  if (phase == PHASE_SEARCHING) {
    return LED_SLOW;
  }
  if (phase == PHASE_GAME_OVER) {
    return LED_FIVE;
  }
  if (phase == PHASE_PAUSED) {
    return LED_TRIPLE;
  }
  int rssi = -127;                         // not heard recently counts as far
  if (peerFresh(other, nowMs)) {
    rssi = peerMedianRssi(other);
  }
  if (myStatus == STATUS_INFECTED) {    
    if (other.status == STATUS_HEALTHY && rssi >= RSSI_CLOSE) {
      return LED_INF_CLOSE;
    }
    if (other.status == STATUS_HEALTHY && rssi >= RSSI_MEDIUM) {
      return LED_INF_MEDIUM;
    }
    return LED_SOLID;
  }
  if (other.status == STATUS_INFECTED && rssi >= RSSI_CLOSE) { // healthy: LED warns about the infected player
    return LED_RAPID;
  }
  if (other.status == STATUS_INFECTED && rssi >= RSSI_MEDIUM) {
    return LED_DOUBLE;
  }
  return LED_SINGLE;
}

bool ledOnAt(LedPattern p, uint32_t nowMs) {  
  uint32_t t = nowMs % 2000;
  switch (p) {
    case LED_SLOW:
      return t < 1000;
    case LED_SINGLE:
      return t < 100;
    case LED_DOUBLE:
      return t < 100 || (t >= 200 && t < 300);
    case LED_RAPID:
      return (nowMs % 200) < 100;
    case LED_SOLID:
      return true;
    case LED_INF_MEDIUM:
      return !(t < 100 || (t >= 200 && t < 300));   // double blink flipped: two dark gaps
    case LED_INF_CLOSE:
      return (nowMs % 300) >= 60;     
    case LED_TRIPLE:
      return t < 500 && (t % 200) < 100;
    case LED_FIVE:
      return t < 800 && (t % 160) < 80;
  }
  return false;
}

const char *zoneName(int rssi) {
  if (rssi >= RSSI_CLOSE) {
    return "close";
  }
  if (rssi >= RSSI_MEDIUM) {
    return "medium";
  }
  return "far";
}

const char *phaseName(Phase p) {
  switch (p) {
    case PHASE_SEARCHING:
      return "SEARCHING";
    case PHASE_COUNTDOWN:
      return "COUNTDOWN";
    case PHASE_PLAYING:
      return "PLAYING";
    case PHASE_PAUSED:
      return "PAUSED";
    case PHASE_GAME_OVER:
      return "GAME OVER";
  }
  return "?";
}