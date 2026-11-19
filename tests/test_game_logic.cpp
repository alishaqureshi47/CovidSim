#include <stdio.h>
#include "game_logic.h"

const uint8_t macA[6] = {0xA0, 0xB7, 0x65, 0x07, 0x2A, 0x94}; // Laura's ESP32
const uint8_t macB[6] = {0xA0, 0xB7, 0x65, 0x07, 0x5C, 0x74}; // Alisha's ESP32

int failures = 0;

void check(bool passed, const char *name) {
  if (passed) {
    printf("PASS  %s\n", name);
  } else {
    printf("FAIL  %s\n", name);
    failures++;
  }
}

Msg makeMsg(uint8_t type, uint32_t seq, uint8_t status,
            uint32_t session = 7) {
  Msg msg = {};
  msg.magic = MSG_MAGIC;
  msg.type = type;
  msg.seq = seq;
  msg.status = status;
  msg.sessionId = session;
  return msg;
}

void testMacComparison() {
  check(macLess(macA, macB), "Laura's MAC sorts before Alisha's");
  check(!macLess(macB, macA), "Alisha's MAC does not sort before Laura's");
  check(!macLess(macA, macA), "a MAC does not sort before itself");
  check(macEqual(macA, macA) && !macEqual(macA, macB),
        "MAC comparison distinguishes the two boards");
}

void testMedianRssi() {
  Peer peer;
  peerReset(peer);
  check(peerMedianRssi(peer) == -127, "no RSSI readings");

  peerRecord(peer, macB, makeMsg(MSG_BEACON, 1, STATUS_INFECTED), -60, 0, true);
  peerRecord(peer, macB, makeMsg(MSG_BEACON, 2, STATUS_INFECTED), -90, 100, true);
  peerRecord(peer, macB, makeMsg(MSG_BEACON, 3, STATUS_INFECTED), -55, 200, true);

  check(peerMedianRssi(peer) == -60, "a weak outlier doesn't skew the median");
  check(peer.known && macEqual(peer.mac, macB), "remembers the sender's MAC");

  // Fill the buffer so none of the first three readings remain.
  for (int i = 0; i < RSSI_HISTORY; i++) {
    peerRecord(peer, macB, makeMsg(MSG_BEACON, 4 + i, STATUS_INFECTED),
               -70, 300 + i, true);
  }

  check(peerMedianRssi(peer) == -70, "old readings roll out of the buffer");
}

void testPeerTracking() {
  Peer peer;
  peerReset(peer);
  check(!peerFresh(peer, 0) && !peerConnected(peer, 0),
        "an unknown peer is neither fresh nor connected");

  peerRecord(peer, macB, makeMsg(MSG_BEACON, 1, STATUS_INFECTED), -35, 1000, true);

  check(peerFresh(peer, 2500), "fresh at exactly 1.5 seconds");
  check(!peerFresh(peer, 2501), "stale after 1.5 seconds");
  check(peerConnected(peer, 11000), "connected at exactly 10 seconds");
  check(!peerConnected(peer, 11001), "disconnected after 10 seconds");

  // A rebooted board can announce itself without overwriting its game status.
  peerRecord(peer, macB, makeMsg(MSG_HELLO, 1, STATUS_HEALTHY, 0), -35, 12000, false);
  check(peer.session == 0, "HELLO reports the peer is out of the session");
  check(peer.status == STATUS_INFECTED, "HELLO doesn't erase infection");
}

void testExposure() {
  check(rateForRssi(-35) == 10, "strong signal gives 10 points/sec");
  check(rateForRssi(-40) == 10, "-40 dBm still counts as close");
  check(rateForRssi(-41) == 0, "just outside close range gives no points");
  check(rateForRssi(-68) == 0, "medium range gives no points");
  check(rateForRssi(-69) == 0, "far range gives no points");

  Peer peer;
  peerReset(peer);
  peerRecord(peer, macB, makeMsg(MSG_BEACON, 1, STATUS_INFECTED), -35, 1000, true);

  check(exposureRate(peer, 1100) == 10, "fresh, close infected peer adds points");
  check(exposureRate(peer, 2501) == 0, "stale infected peer adds no points");

  peerRecord(peer, macB, makeMsg(MSG_BEACON, 2, STATUS_HEALTHY), -35, 2600, true);
  check(exposureRate(peer, 2700) == 0, "fresh, close healthy peer adds no points");
}

void testReliableSender() {
  ReliableSender sender;
  Msg msg = makeMsg(MSG_INFECTED, 42, STATUS_INFECTED);
  sender.add(msg, 0);
  Msg out;

  check(sender.nextToSend(0, out) && out.seq == 42, "first send goes out immediately");
  check(!sender.nextToSend(0, out), "nothing more due right after sending");
  check(!sender.nextToSend(99, out), "no retry before 100 ms");
  check(sender.nextToSend(100, out), "retry at 100 ms");
  check(!sender.nextToSend(299, out), "backoff doubled: no retry before 300 ms");
  check(sender.nextToSend(300, out), "retry at 300 ms");
  check(sender.retransmissions == 2, "two retransmissions counted");
  check(sender.hasPending(MSG_INFECTED) && !sender.hasPending(MSG_END),
        "hasPending finds the right message type");

  sender.onAck(41);
  check(sender.activeCount() == 1, "ACK for a different message doesn't count");
  sender.onAck(42);
  check(sender.activeCount() == 0 && !sender.nextToSend(5000, out),
        "stops resending once ACKed");

  ReliableSender noAck;
  noAck.add(msg, 0);
  int sends = 0;
  for (uint32_t ms = 0; ms < 20000; ms += 10) {
    if (noAck.nextToSend(ms, out)) {
      sends++;
    }
  }
  check(sends == MAX_SENDS, "sends exactly MAX_SENDS times with no ACK");
  check(noAck.gaveUp == 1 && noAck.activeCount() == 0, "gives up and frees the slot");

  ReliableSender two;
  two.add(makeMsg(MSG_START, 1, STATUS_INFECTED), 0);
  two.add(makeMsg(MSG_END, 2, STATUS_INFECTED), 0);
  two.onAck(2);
  check(two.hasPending(MSG_START) && !two.hasPending(MSG_END),
        "an ACK only clears its own message");

  ReliableSender full;
  for (int i = 0; i < MAX_PENDING; i++) {
    full.add(makeMsg(MSG_STATUS, 100 + i, STATUS_HEALTHY), 0);
  }
  check(!full.add(makeMsg(MSG_STATUS, 200, STATUS_HEALTHY), 0),
        "a full queue rejects a new message");
}

int countBlinks(LedPattern p) {
  int count = 0;
  bool wasOn = false;
  for (uint32_t ms = 0; ms < 2000; ms++) {
    bool on = ledOnAt(p, ms);
    if (on && !wasOn) {
      count++;
    }
    wasOn = on;
  }
  return count;
}

void testLedPatterns() {
  Peer peer;
  peerReset(peer);
  check(choosePattern(PHASE_SEARCHING, STATUS_HEALTHY, peer, 0) == LED_SLOW, "searching = slow blink");
  check(choosePattern(PHASE_PAUSED, STATUS_HEALTHY, peer, 0) == LED_TRIPLE, "paused = three blinks");
  check(choosePattern(PHASE_GAME_OVER, STATUS_HEALTHY, peer, 0) == LED_FIVE, "game over = five blinks");

  // Healthy player: LED warns about the infected player.
  peerRecord(peer, macB, makeMsg(MSG_BEACON, 1, STATUS_INFECTED), -35, 0, true);
  check(choosePattern(PHASE_PLAYING, STATUS_HEALTHY, peer, 100) == LED_RAPID,
        "healthy, infected player close = rapid blink");
  check(choosePattern(PHASE_PLAYING, STATUS_HEALTHY, peer, 5000) == LED_SINGLE,
        "healthy, infected player not heard recently = single blink");

  peerReset(peer);
  peerRecord(peer, macB, makeMsg(MSG_BEACON, 1, STATUS_INFECTED), -60, 0, true);
  check(choosePattern(PHASE_PLAYING, STATUS_HEALTHY, peer, 100) == LED_DOUBLE,
        "healthy, infected player at medium range = double blink");

  // Infected player: LED tracks the healthy player
  peerReset(peer);
  peerRecord(peer, macB, makeMsg(MSG_BEACON, 1, STATUS_HEALTHY), -35, 0, true);
  check(choosePattern(PHASE_PLAYING, STATUS_INFECTED, peer, 100) == LED_INF_CLOSE,
        "infected, healthy player close = fast flicker");

  peerReset(peer);
  peerRecord(peer, macB, makeMsg(MSG_BEACON, 1, STATUS_HEALTHY), -60, 0, true);
  check(choosePattern(PHASE_PLAYING, STATUS_INFECTED, peer, 100) == LED_INF_MEDIUM,
        "infected, healthy player at medium range = two dark gaps");

  peerReset(peer);
  peerRecord(peer, macB, makeMsg(MSG_BEACON, 1, STATUS_HEALTHY), -80, 0, true);
  check(choosePattern(PHASE_PLAYING, STATUS_INFECTED, peer, 100) == LED_SOLID,
        "infected, healthy player far = solid");

  // Blink counts match the spec #yay
  check(countBlinks(LED_SINGLE) == 1, "single blink pattern blinks once");
  check(countBlinks(LED_DOUBLE) == 2, "double blink pattern blinks twice");
  check(countBlinks(LED_TRIPLE) == 3, "paused pattern blinks 3 times");
  check(countBlinks(LED_FIVE) == 5, "game over pattern blinks 5 times");
  check(ledOnAt(LED_SOLID, 0) && ledOnAt(LED_SOLID, 1999), "solid is always on");
}

int main() {
  testMacComparison();
  testMedianRssi();
  testPeerTracking();
  testExposure();
  testReliableSender();
  testLedPatterns();

  printf("\n%d failure(s)\n", failures);
  return failures == 0 ? 0 : 1;
}