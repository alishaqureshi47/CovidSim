#pragma once
#include <stdint.h>
#include "protocol.h"

const int RSSI_CLOSE = -40;
const int RSSI_MEDIUM = -68;
const int RATE_CLOSE = 5;
const int RATE_MEDIUM = 0;
const float INFECTION_THRESHOLD = 100.0f;
const int RSSI_HISTORY = 5; //median over last 5 packets

const uint32_t FRESH_MS = 1500;
const uint32_t DISCONNECT_MS = 10000; //disconnect after 10s silence
const uint32_t DISCOVERY_MS = 2000;   //wait 2s after finding other board before starting
const uint32_t HEAD_START_MS = 10000; //Patient Zero's head start, no exposure
const uint32_t ROUND_MS = 120000;     //120s of play after head start
const uint32_t GAME_OVER_MS = 8000; // show game-over blinks for 8 s before the next round
const uint32_t END_GRACE_MS = 3000; // end the round ourselves if END doesn't arrive 3 s after time's up
const uint32_t RECONNECT_MS = 30000; //end w/ no winner if still paused after 30s

const int MAX_PENDING = 3;
const int MAX_SENDS = 10; //give up after this many txns
const uint32_t RETRY_BASE_MS = 100; //first retry aftre 100ms
const uint32_t RETRY_MAX_MS = 800;

enum Phase {
  PHASE_SEARCHING,
  PHASE_COUNTDOWN,
  PHASE_PLAYING,
  PHASE_PAUSED,
  PHASE_GAME_OVER
};

enum LedPattern {
  LED_SLOW, // searching
  LED_SINGLE, // healthy, infected player far
  LED_DOUBLE, // healthy, infected player at medium range
  LED_RAPID, // healthy, infected player close
  LED_SOLID, // infected, healthy player far
  LED_INF_MEDIUM, // infected, healthy player at medium range
  LED_INF_CLOSE, // infected, healthy player close
  LED_TRIPLE, // paused
  LED_FIVE  // game over
};

struct Peer { //everything we know ab other player
  bool known;
  uint8_t mac[6];
  uint8_t status;
  uint8_t exposure;
  uint32_t session;
  int rssiHist[RSSI_HISTORY];
  int rssiCount;
  int rssiNext;
  uint32_t lastHeardMs;
};

void peerReset(Peer &p);
void peerRecord(Peer &p, const uint8_t mac[6], const Msg &m, int rssi, uint32_t nowMs, bool takeState);
int peerMedianRssi(const Peer &p);
bool peerFresh(const Peer &p, uint32_t nowMs);
bool peerConnected(const Peer &p, uint32_t nowMs);

struct Pending {     
  bool active;
  Msg msg;                                
  int sends;
  uint32_t nextSendMs;
  uint32_t backoffMs;
};

class ReliableSender { //ACK + retry for START, STATUS, INFECTED, & END
public:
  Pending slots[MAX_PENDING];
  uint32_t retransmissions;
  uint32_t gaveUp;        
  ReliableSender();
  bool add(const Msg &m, uint32_t nowMs); //flase if every slot busy
  void onAck(uint32_t ackSeq);
  bool nextToSend(uint32_t nowMs, Msg &out); //true if out should be broadcast now
  bool hasPending(uint8_t type) const;
  int activeCount() const;
};

bool macEqual(const uint8_t a[6], const uint8_t b[6]);
bool macLess(const uint8_t a[6], const uint8_t b[6]);   //lower MAC=coordinator
int rateForRssi(int rssi);
int exposureRate(const Peer &other, uint32_t nowMs);

LedPattern choosePattern(Phase phase, uint8_t myStatus, const Peer &other, uint32_t nowMs);
bool ledOnAt(LedPattern p, uint32_t nowMs);  
const char *zoneName(int rssi);
const char *phaseName(Phase p);