#include <WiFi.h>                             
#include <esp_now.h>                         
#include <esp_wifi.h>
#include "protocol.h"
#include "game_logic.h"

const int LED_PIN = 13;        //LED on ESP32
const int BUTTON_PIN = 0;         // BOOT button for during play, instantly infects player (for testing)
const uint32_t BEACON_MS = 500;            // sending a HELLO/BEACON every 500 ms
const int BEACON_JITTER_MS = 50;         // plus or minus up to 50 ms so the boards don't transmit in lockstep
const uint32_t PRINT_MS = 2000;                // print status every 2 s
const uint32_t EXPOSURE_TICK_MS = 100;         // add exposure every 100 ms
uint8_t broadcastAddr[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}; 

QueueHandle_t rxQueue;                      
Peer other;                                  
ReliableSender sender;                         // START / STATUS / INFECTED / END waiting on ACKs

uint8_t myMac[6];                 // this board's MAC
uint8_t myStatus = STATUS_HEALTHY;     // this board's infection state
float exposure = 0;          // my exposure score
uint32_t mySeq = 1;          // next sequence number to send

Phase phase = PHASE_SEARCHING;                
uint32_t currentSession = 0;                   // 0 = not in a game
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
uint32_t lastButtonChangeMs = 0;               // debouncing