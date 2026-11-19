#pragma once                             
#include <stdint.h>                    

const uint8_t MSG_MAGIC = 0xC7;               

enum MsgType : uint8_t {                     
  MSG_HELLO = 1, // broadcast identity while not in a game (also signals a reboot)
  MSG_START = 3,        // Announce player roles and begin a round
  MSG_BEACON = 4,       // Periodically announce presence and support RSSI measurements
  MSG_STATUS = 5,      // game state sent to a board that rebooted mid-round
  MSG_INFECTED = 6,     // healthy player announces they got infected
  MSG_END = 7,          // Announce the end of a round and its result
  MSG_ACK = 8           // Confirm receipt of important messages
};                                  

enum PlayerStatus : uint8_t {                
  STATUS_HEALTHY = 0,                          // not infected
  STATUS_INFECTED = 1                          // infected (including Patient Zero)
};                                     

enum RoundResult : uint8_t {       
  RESULT_NONE = 0,                          
  RESULT_INFECTED_WIN = 1,                   
  RESULT_HEALTHY_WIN = 2                   
};                                         

struct __attribute__((packed)) Msg {        
  uint8_t magic;                            // always MSG_MAGIC
  uint8_t type;                             // which MsgType this is
  uint32_t sessionId;                       // which round this belongs to (0 = not in a game)
  uint32_t seq;                             // sender's sequence number, goes up by 1 every message (ACKs refer to it)
  uint8_t status;                           // sender's PlayerStatus
  uint8_t exposure;                         // sender's exposure score, 0 to 100
  uint32_t ackSeq;                          // ACK only: the seq number we're acknowledging
  uint32_t timeLeftMs;                      // START, STATUS, coordinator BEACONs: ms until the round ends (includes head start)
  uint8_t round;                            // round number (even rounds: coordinator is Patient Zero)
  uint8_t result;                           // END only: a RoundResult
  uint8_t yourStatus;                       // START and STATUS: the receiver's status
  uint8_t yourExposure;                     // STATUS only: the receiver's exposure before it rebooted
};                                         

struct RxItem {                             
  uint8_t mac[6];                              // sender's MAC
  Msg msg;                                  
  int rssi;                                    // signal strength it arrived with
};                                          
