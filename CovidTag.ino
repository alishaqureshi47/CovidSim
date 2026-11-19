#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include "protocol.h"
#include "game_logic.h"

const int LED_PIN = 13;
const int BUTTON_PIN = 0; // BOOT, instantly infects player (for testing)
const uint32_t BEACON_MS = 500; // send HELLO/BEACON every 500 ms
const int BEACON_JITTER_MS = 50; // plus or minus up to 50 ms so the boards don't transmit in lockstep
const uint32_t PRINT_MS = 2000; // print status every 2 s
const uint32_t EXPOSURE_TICK_MS = 100; // add exposure every 100 ms
uint8_t broadcastAddr[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

QueueHandle_t rxQueue;
Peer other;
ReliableSender sender; // START / STATUS / INFECTED / END waiting on ACKs

uint8_t myMac[6];
uint8_t myStatus = STATUS_HEALTHY;
float exposure = 0;
uint32_t mySeq = 1; // next seq num to send

Phase phase = PHASE_SEARCHING;
uint32_t currentSession = 0; // 0= not in game
uint8_t currentRound = 0;
bool iAmCoord = false;
uint32_t roundEndMs = 0;
uint32_t savedRemainingMs = 0;
uint32_t pausedSinceMs = 0;
uint32_t searchingSinceMs = 0;
uint32_t gameOverUntilMs = 0;
uint32_t lastExposureTickMs = 0;
uint32_t nextBeaconMs = 0;
uint32_t lastPrintMs = 0;
int lastButton = HIGH;
uint32_t lastButtonChangeMs = 0; //debouncing

bool reached(uint32_t now, uint32_t t) { // true once now is at or past t, even if millis() wrapped
  return (int32_t)(now - t) >= 0;
}

void printMac(const uint8_t mac[6]) {
  for (int i = 0; i < 6; i++) {
    Serial.printf("%02X", mac[i]);
    if (i < 5) {
      Serial.print(":");
    }
  }
}

void onReceive(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len != sizeof(Msg)) {
    return;
  }
  RxItem item;
  memcpy(&item.msg, data, sizeof(Msg));
  if (item.msg.magic != MSG_MAGIC) { //not covid tag packet
    return;
  }
  memcpy(item.mac, info->src_addr, 6);
  item.rssi = info->rx_ctrl->rssi;
  xQueueSend(rxQueue, &item, 0); // drop if full instead of blocking radio
}

void broadcastMsg(const Msg &m) {
  esp_now_send(broadcastAddr, (const uint8_t *)&m, sizeof(m));
}

Msg makeMsg(uint8_t type) { //new msg w/ our header fields filled in
  Msg m;
  memset(&m, 0, sizeof(m));
  m.magic = MSG_MAGIC;
  m.type = type;
  m.sessionId = currentSession;
  m.seq = mySeq;
  mySeq = mySeq + 1;
  m.status = myStatus;
  m.exposure = (uint8_t)exposure;
  m.round = currentRound;
  return m;
}

void sendReliable(const Msg &m, uint32_t now) { //keep resending until  other board acks
  if (!sender.add(m, now)) {
    Serial.println("reliable queue full, message dropped");
  }
}

void sendAck(uint32_t seq) {
  Msg a = makeMsg(MSG_ACK);
  a.ackSeq = seq;
  broadcastMsg(a); //sent once; if lost, retry gets ACKed again
}

uint32_t timeLeft(uint32_t now) { // ms left in round (frozen while paused)
  if (phase == PHASE_PAUSED) {
    return savedRemainingMs;
  }
  if (reached(now, roundEndMs)) {
    return 0;
  }
  return roundEndMs - now;
}

void enterSearching(uint32_t now) {
  phase = PHASE_SEARCHING;
  currentSession = 0;
  iAmCoord = false;
  myStatus = STATUS_HEALTHY;
  exposure = 0;
  searchingSinceMs = now;
}

void startRound(uint32_t session, uint8_t round, bool iAmPZ, uint32_t timeLeftMs, uint32_t now) { //both boards run
  currentSession = session;
  currentRound = round;
  roundEndMs = now + timeLeftMs;
  exposure = 0;
  other.exposure = 0;
  if (iAmPZ) {
    myStatus = STATUS_INFECTED;
    other.status = STATUS_HEALTHY;
  } else {
    myStatus = STATUS_HEALTHY;
    other.status = STATUS_INFECTED;
  }
  phase = PHASE_COUNTDOWN;
  Serial.printf("=== round %u starting (session %08lX) ===\n", round, (unsigned long)session);
  Serial.println(iAmPZ ? "I'm Patient Zero, wait for the head start" : "the other player is Patient Zero, RUN");
}

void beginRound(uint32_t now) { //coordinator only
  uint32_t session = esp_random(); //random session ID blocks stale packets from old rounds
  if (session == 0) { //0 means "no session"
    session = 1;
  }
  bool iAmPZ = (currentRound % 2 == 0); //even rounds: coordinator is Patient Zero
  startRound(session, currentRound, iAmPZ, HEAD_START_MS + ROUND_MS, now);
  Msg m = makeMsg(MSG_START);  //built after startRound so has the new session
  m.yourStatus = iAmPZ ? STATUS_HEALTHY : STATUS_INFECTED;
  m.timeLeftMs = HEAD_START_MS + ROUND_MS;
  sendReliable(m, now);
}

void handlePacket(const RxItem &item, uint32_t now) {
  if (other.known && !macEqual(item.mac, other.mac)) { // not board we're paired w/
    return;
  }
  const Msg &m = item.msg;
  if (m.type == MSG_START) {
    sendAck(m.seq); // always ACK, even duplicates, so the sender stops retrying
  }
  if (m.type == MSG_ACK) {
    sender.onAck(m.ackSeq);
  }
  bool wasKnown = other.known;
  bool sameSession = (m.sessionId == currentSession); //only trust status from our current session
  peerRecord(other, item.mac, m, item.rssi, now, sameSession);
  if (!wasKnown) {
    Serial.print("found the other player: ");
    printMac(item.mac);
    Serial.println();
  }
  if (m.type == MSG_START) {
    if ((phase == PHASE_SEARCHING || phase == PHASE_GAME_OVER) && !sameSession) { //new round (duplicates ignored)
      iAmCoord = false;
      startRound(m.sessionId, m.round, m.yourStatus == STATUS_INFECTED, m.timeLeftMs, now);
    }
  } else if (m.type == MSG_BEACON) {
    if (sameSession && !iAmCoord && (phase == PHASE_COUNTDOWN || phase == PHASE_PLAYING)) {
      roundEndMs = now + m.timeLeftMs; //coordinator's clock is official one
    }
  }
}

void sendBeacon(uint32_t now) { // HELLO when not in a game, BEACON during one
  bool inGame = (phase != PHASE_SEARCHING);
  Msg m = makeMsg(inGame ? MSG_BEACON : MSG_HELLO);
  if (iAmCoord) {
    m.timeLeftMs = timeLeft(now);
  }
  broadcastMsg(m);
}

void updatePhase(uint32_t now) {
  if (phase == PHASE_SEARCHING) {
    bool ready = peerFresh(other, now) && other.session == 0 && reached(now, searchingSinceMs + DISCOVERY_MS);
    if (ready && macLess(myMac, other.mac)) {  //lower MAC is coordinator
      iAmCoord = true;
      currentRound = 0;
      Serial.println("I'm the coordinator");
      beginRound(now);
    }                                          //other board waits here for our START
  } else if (phase == PHASE_COUNTDOWN) {
    if (reached(now, roundEndMs - ROUND_MS)) { //head start over
      phase = PHASE_PLAYING;
      lastExposureTickMs = now;
      Serial.println("=== GO! exposure is on ===");
    }
  }
}

void printStatus(uint32_t now) {
  Serial.printf("[%s] me: %s%s | time left=%lus | resends=%lu gave up=%lu\n",
                phaseName(phase),
                myStatus == STATUS_INFECTED ? "INFECTED" : "healthy",
                iAmCoord ? " (coordinator)" : "",
                (unsigned long)(timeLeft(now) / 1000),
                (unsigned long)sender.retransmissions,
                (unsigned long)sender.gaveUp);
  if (other.known) {
    int med = peerMedianRssi(other);
    Serial.printf("          other: %s rssi=%d (%s) %s\n",
                  other.status == STATUS_INFECTED ? "INFECTED" : "healthy",
                  med,
                  zoneName(med),
                  peerConnected(other, now) ? "connected" : "DISCONNECTED");
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  rxQueue = xQueueCreate(16, sizeof(RxItem));
  peerReset(other);
  WiFi.mode(WIFI_STA); //radio on w/out joining a network
  esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE); //both boards on channel 1
  WiFi.macAddress(myMac);
  delay(1000);  // give serial monitor time to connect
  Serial.print("My MAC: ");
  printMac(myMac);
  Serial.println();
  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW init failed");
    return;
  }
  esp_now_register_recv_cb(onReceive);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, broadcastAddr, 6);
  peer.channel = 0; // curr channel
  peer.encrypt = false;
  esp_now_add_peer(&peer);
  enterSearching(millis());
  Serial.println("searching for the other player...");
}

void loop() {
  uint32_t now = millis();
  RxItem item;
  while (xQueueReceive(rxQueue, &item, 0) == pdTRUE) {
    handlePacket(item, now);
  }
  if (reached(now, nextBeaconMs)) {
    sendBeacon(now);
    int jitter = (int)(esp_random() % (2 * BEACON_JITTER_MS + 1)) - BEACON_JITTER_MS; // -50 to +50
    nextBeaconMs = now + BEACON_MS + jitter;
  }
  Msg out;
  while (sender.nextToSend(now, out)) { //first sends & retries
    broadcastMsg(out);
  }
  updatePhase(now);
  if (now - lastPrintMs >= PRINT_MS) {
    lastPrintMs = now;
    printStatus(now);
  }
}
