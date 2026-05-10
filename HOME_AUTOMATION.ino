#include <WiFi.h>
#include <WebServer.h>
#include <BluetoothSerial.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <ESP32Servo.h>
#include <SPI.h>
#include <MFRC522.h>
#include <Keypad.h>

// ════════════════════════════════════════════
//  WIFI CREDENTIALS
// ════════════════════════════════════════════
const char* WIFI_SSID     = "Smart-Campus-STD";
const char* WIFI_PASSWORD = "pafiast##std2021";

// ════════════════════════════════════════════
//  PIN DEFINITIONS
// ════════════════════════════════════════════
#define RFID_SS    5
#define RFID_RST  -1

#define LCD_ADDR   0x27
#define LCD_COLS   16
#define LCD_ROWS    2

#define SERVO_PIN  26
#define BUZZ_PIN   25
#define RELAY_PIN  32
#define FAN_IN1     2
#define FAN_ENA    14
#define MQ5_AO     34
#define MQ5_DO     35

#define KP_ROWS    4
#define KP_COLS    3
byte rowPins[KP_ROWS] = {13, 17, 16, 4};
byte colPins[KP_COLS] = {27, 33, 12};
char keys[KP_ROWS][KP_COLS] = {
  {'1','2','3'},
  {'4','5','6'},
  {'7','8','9'},
  {'*','0','#'}
};

// ════════════════════════════════════════════
//  PASSWORDS & RFID
// ════════════════════════════════════════════
const char* DOOR_PWD      = "1234";
const char* MASTER_PWD    = "9999";
const char* NORMAL_UIDS[] = {"13CBA505", "63CCCD56"};
const int   NORMAL_COUNT  = 2;
const char* MASTER_UID    = "32A9681C";

// ════════════════════════════════════════════
//  OBJECTS
// ════════════════════════════════════════════
LiquidCrystal_I2C lcd(LCD_ADDR, LCD_COLS, LCD_ROWS);
Servo             doorServo;
MFRC522           mfrc(RFID_SS, RFID_RST);
Keypad            kpad = Keypad(makeKeymap(keys),
                                rowPins, colPins,
                                KP_ROWS, KP_COLS);
WebServer         server(80);
BluetoothSerial   BT;

// ════════════════════════════════════════════
//  STATE VARIABLES
// ════════════════════════════════════════════
bool doorLocked  = true;
bool sysLocked   = false;
bool rfidLocked  = false;
int  failCount   = 0;
int  masterCount = 0;
bool awaitMaster = false;
int  wrongCard   = 0;
bool lightOn     = false;
bool fanOn       = false;
int  fanSpd      = 200;
bool gasAlert    = false;
int  gasLevel    = 0;
char kbuf[9]     = "";

// ════════════════════════════════════════════
//  BUZZER non-blocking
// ════════════════════════════════════════════
bool          bCont   = false;
bool          bOn     = false;
bool          bPhase  = false;
int           bTarget = 0;
int           bCount  = 0;
int           bOnMs   = 150;
int           bOffMs  = 100;
unsigned long bPrev   = 0;

void buzzTick() {
  if (!bCont && !bOn) return;
  unsigned long now = millis();
  if (bCont) {
    if (!bPhase) {
      tone(BUZZ_PIN, 2000);
      if (now - bPrev >= 300) {
        noTone(BUZZ_PIN); bPhase = true; bPrev = now;
      }
    } else {
      if (now - bPrev >= 100) { bPhase = false; bPrev = now; }
    }
    return;
  }
  if (!bPhase) {
    tone(BUZZ_PIN, 2000);
    if (now - bPrev >= (unsigned long)bOnMs) {
      noTone(BUZZ_PIN); bPhase = true; bPrev = now;
    }
  } else {
    if (now - bPrev >= (unsigned long)bOffMs) {
      if (++bCount >= bTarget) { bOn = false; bCount = 0; }
      bPhase = false; bPrev = now;
    }
  }
}

void buzz(int n, int on = 150, int off = 100) {
  bCont = false; bOn = true; bTarget = n;
  bCount = 0; bOnMs = on; bOffMs = off;
  bPhase = false; bPrev = millis();
}

void buzzCont() {
  bCont = true; bOn = false;
  bPhase = false; bPrev = millis();
}

void buzzStop() {
  bCont = false; bOn = false;
  noTone(BUZZ_PIN);
}

// ════════════════════════════════════════════
//  LCD HELPER
// ════════════════════════════════════════════
void lcdShow(const char* l1, const char* l2 = "") {
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print(l1);
  if (l2[0]) { lcd.setCursor(0, 1); lcd.print(l2); }
}

// ════════════════════════════════════════════
//  DOOR CONTROL
// ════════════════════════════════════════════
void openDoor() {
  doorLocked = false;
  doorServo.write(180);
  buzz(1, 300);
  lcdShow("Door OPEN", "* = lock");
}

void lockDoor() {
  doorLocked = true;
  doorServo.write(90);
  lcdShow("Door LOCKED", "Scan/Enter code");
}

void sysLock() {
  sysLocked = true;
  lockDoor();
  lcdShow("SYSTEM LOCKED", "Master card only");
  buzzCont();
}

void resetAll() {
  failCount   = 0;
  masterCount = 0;
  awaitMaster = false;
  wrongCard   = 0;
  rfidLocked  = false;
  sysLocked   = false;
  buzzStop();
}

// ════════════════════════════════════════════
//  LIGHT & FAN
// ════════════════════════════════════════════
void setLight(bool on) {
  lightOn = on;
  digitalWrite(RELAY_PIN, on ? LOW : HIGH);
}

void setFan(bool on, int spd = -1) {
  fanOn = on;
  if (spd > 0) fanSpd = constrain(spd, 0, 255);
  if (on) {
    digitalWrite(FAN_IN1, HIGH);
    ledcWrite(FAN_ENA, fanSpd);
  } else {
    digitalWrite(FAN_IN1, LOW);
    ledcWrite(FAN_ENA, 0);
  }
}

// ════════════════════════════════════════════
//  MQ5 GAS SENSOR
// ════════════════════════════════════════════
void checkGas() {
  gasLevel = analogRead(MQ5_AO);
  bool alert = (digitalRead(MQ5_DO) == LOW);

  if (alert && !gasAlert) {
    gasAlert = true;
    lcdShow("GAS DETECTED!", "* = stop buzzer");
    buzzCont();
    setFan(true, 255);
    Serial.println("[GAS] Alert!");
  }

  if (!alert && gasAlert) {
    gasAlert = false;
    buzzStop();
    setFan(false);
    lcdShow(doorLocked ? "Door LOCKED" : "Door OPEN",
            doorLocked ? "Scan/Enter code" : "* = lock");
  }
}

// ════════════════════════════════════════════
//  RFID HANDLER
// ════════════════════════════════════════════
bool isNormal(const char* uid) {
  for (int i = 0; i < NORMAL_COUNT; i++)
    if (strcasecmp(NORMAL_UIDS[i], uid) == 0) return true;
  return false;
}

bool isMaster(const char* uid) {
  return strcasecmp(MASTER_UID, uid) == 0;
}

void handleCard(const char* uid) {
  Serial.println(uid);

  if (isMaster(uid)) {
    resetAll();
    openDoor();
    lcdShow("Master Card", "All reset!");
    return;
  }

  if (rfidLocked || sysLocked) {
    buzz(3);
    lcdShow("LOCKED", "Master card only");
    return;
  }

  if (isNormal(uid)) {
    wrongCard   = 0;
    failCount   = 0;
    awaitMaster = false;
    if (doorLocked) openDoor();
    else            lockDoor();
  } else {
    wrongCard++;
    buzz(3);
    if (wrongCard >= 3) {
      rfidLocked = true;
      wrongCard  = 0;
      lcdShow("RFID LOCKED", "Master card only");
      buzzCont();
    } else {
      char b[16];
      snprintf(b, sizeof(b), "%d left", 3 - wrongCard);
      lcdShow("Wrong Card!", b);
      delay(1500);
      lcdShow("Door LOCKED", "Scan/Enter code");
    }
  }
}

// ════════════════════════════════════════════
//  KEYPAD HANDLER
// ════════════════════════════════════════════
void handleKey(char k) {
  if (k == '*') {
    if (bCont || bOn) {
      buzzStop();
      lcdShow("Buzzer OFF", "");
      delay(600);
      lcdShow(doorLocked ? "Door LOCKED" : "Door OPEN",
              doorLocked ? "Scan/Enter code" : "* = lock");
      return;
    }
    if (sysLocked || rfidLocked) {
      lcdShow("LOCKED", "Master card only");
      return;
    }
    if (!doorLocked) { lockDoor(); resetAll(); }
    kbuf[0] = '\0';
    lcdShow(awaitMaster ? "Master Code:" : "Enter Code:", "");
    return;
  }

  if (sysLocked || rfidLocked) {
    lcdShow("LOCKED", "Master card only");
    return;
  }

  if (k == '#') {
    if (awaitMaster) {
      if (strcmp(kbuf, MASTER_PWD) == 0) {
        resetAll(); openDoor();
      } else {
        masterCount++; buzz(3);
        if (masterCount >= 2) sysLock();
        else {
          char b[16];
          snprintf(b, sizeof(b), "%d left", 2 - masterCount);
          lcdShow("Wrong Master!", b);
        }
      }
    } else {
      if (strcmp(kbuf, DOOR_PWD) == 0) {
        failCount = 0; awaitMaster = false; openDoor();
      } else {
        failCount++; buzz(3);
        if (failCount >= 3) {
          awaitMaster = true; failCount = 0;
          lcdShow("3 Fails!", "Enter Master:");
        } else {
          char b[16];
          snprintf(b, sizeof(b), "%d left", 3 - failCount);
          lcdShow("Wrong Code!", b);
          delay(1500);
          lcdShow("Enter Code:", "");
        }
      }
    }
    kbuf[0] = '\0';
    return;
  }

  int len = strlen(kbuf);
  if (len < 8) {
    kbuf[len] = k; kbuf[len+1] = '\0';
    char m[9]; memset(m, '*', len+1); m[len+1] = '\0';
    lcdShow(awaitMaster ? "Master Code:" : "Enter Code:", m);
  }
}

// ════════════════════════════════════════════
//  WEB SERVER HELPERS
// ════════════════════════════════════════════
void cors() {
  server.sendHeader("Access-Control-Allow-Origin",  "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET,POST,OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}
void optHandler() { cors(); server.send(200); }

bool jBool(const String& b, const char* k) {
  String s = String("\"") + k + "\":";
  int i = b.indexOf(s); if (i < 0) return false;
  return b.substring(i + s.length(), i + s.length() + 4) == "true";
}
int jInt(const String& b, const char* k, int def) {
  String s = String("\"") + k + "\":";
  int i = b.indexOf(s); if (i < 0) return def;
  return b.substring(i + s.length()).toInt();
}
bool jStr(const String& b, const char* k, char* out, int mx) {
  String s = String("\"") + k + "\":\"";
  int i = b.indexOf(s); if (i < 0) return false;
  i += s.length();
  int j = b.indexOf('"', i); if (j < 0) return false;
  strncpy(out, b.substring(i, j).c_str(), mx-1);
  out[mx-1] = '\0'; return true;
}

// ════════════════════════════════════════════
//  API HANDLERS
// ════════════════════════════════════════════
void hStatus() {
  cors();
  char buf[350];
  snprintf(buf, sizeof(buf),
    "{\"door_locked\":%s,\"sys_locked\":%s,"
    "\"rfid_locked\":%s,\"await_master\":%s,"
    "\"fail_count\":%d,\"wrong_card\":%d,"
    "\"light\":%s,\"fan\":%s,\"fan_speed\":%d,"
    "\"gas_alert\":%s,\"gas_level\":%d,"
    "\"buzzer\":%s}",
    doorLocked  ? "true":"false",
    sysLocked   ? "true":"false",
    rfidLocked  ? "true":"false",
    awaitMaster ? "true":"false",
    failCount, wrongCard,
    lightOn  ? "true":"false",
    fanOn    ? "true":"false", fanSpd,
    gasAlert ? "true":"false", gasLevel,
    (bCont||bOn) ? "true":"false");
  server.send(200, "application/json", buf);
}

void hDoor() {
  if (server.method() == HTTP_OPTIONS) { optHandler(); return; }
  cors();
  String body = server.arg("plain");
  char act[8]="", pwd[9]="";
  jStr(body,"action",act,sizeof(act));
  jStr(body,"password",pwd,sizeof(pwd));

  if (strcmp(act,"open")==0) {
    if (strcmp(pwd, MASTER_PWD)==0) {
      resetAll(); openDoor();
      server.send(200,"application/json",
        "{\"ok\":true,\"msg\":\"Master open\"}");
    } else if (!sysLocked && !rfidLocked &&
               strcmp(pwd, DOOR_PWD)==0) {
      openDoor();
      server.send(200,"application/json",
        "{\"ok\":true,\"msg\":\"Door opened\"}");
    } else {
      server.send(200,"application/json",
        "{\"ok\":false,\"msg\":\"Wrong password or locked\"}");
    }
  } else if (strcmp(act,"lock")==0) {
    lockDoor();
    server.send(200,"application/json",
      "{\"ok\":true,\"msg\":\"Door locked\"}");
  } else {
    server.send(400,"application/json",
      "{\"ok\":false,\"msg\":\"Unknown action\"}");
  }
}

void hLight() {
  if (server.method() == HTTP_OPTIONS) { optHandler(); return; }
  cors();
  setLight(jBool(server.arg("plain"),"state"));
  char b[40];
  snprintf(b,sizeof(b),"{\"ok\":true,\"light\":%s}",
           lightOn?"true":"false");
  server.send(200,"application/json",b);
}

void hFan() {
  if (server.method() == HTTP_OPTIONS) { optHandler(); return; }
  cors();
  String body = server.arg("plain");
  setFan(jBool(body,"state"), jInt(body,"speed",fanSpd));
  char b[60];
  snprintf(b,sizeof(b),"{\"ok\":true,\"fan\":%s,\"speed\":%d}",
           fanOn?"true":"false",fanSpd);
  server.send(200,"application/json",b);
}

void hBuzzStop() {
  if (server.method() == HTTP_OPTIONS) { optHandler(); return; }
  cors();
  buzzStop();
  server.send(200,"application/json",
    "{\"ok\":true,\"msg\":\"Buzzer stopped\"}");
}

void hReset() {
  if (server.method() == HTTP_OPTIONS) { optHandler(); return; }
  cors();
  resetAll(); lockDoor();
  server.send(200,"application/json",
    "{\"ok\":true,\"msg\":\"System reset\"}");
}

// ════════════════════════════════════════════
//  BLUETOOTH
// ════════════════════════════════════════════
void handleBT(const char* cmd) {
  if (strncmp(cmd,"OPEN:",5)==0) {
    const char* p = cmd+5;
    if (strcasecmp(p,MASTER_PWD)==0) {
      resetAll(); openDoor(); BT.println("OK:MASTER");
    } else if (!sysLocked&&!rfidLocked&&
               strcasecmp(p,DOOR_PWD)==0) {
      openDoor(); BT.println("OK:OPEN");
    } else BT.println("ERR:WRONG");
  }
  else if (!strcmp(cmd,"LOCK"))      { lockDoor();     BT.println("OK:LOCKED"); }
  else if (!strcmp(cmd,"LIGHT:ON"))  { setLight(true); BT.println("OK:LON"); }
  else if (!strcmp(cmd,"LIGHT:OFF")) { setLight(false);BT.println("OK:LOFF"); }
  else if (!strcmp(cmd,"FAN:ON"))    { setFan(true);   BT.println("OK:FON"); }
  else if (!strcmp(cmd,"FAN:OFF"))   { setFan(false);  BT.println("OK:FOFF"); }
  else if (!strcmp(cmd,"BUZZ:STOP")) { buzzStop();     BT.println("OK:BSTOP"); }
  else if (!strcmp(cmd,"RESET"))     { resetAll(); lockDoor(); BT.println("OK:RESET"); }
  else if (!strncmp(cmd,"FAN:SPEED:",10)) {
    setFan(fanOn,atoi(cmd+10)); BT.println("OK:FSPD");
  }
  else if (!strcmp(cmd,"GAS")) {
    char b[60];
    snprintf(b,sizeof(b),"GAS:%d ALERT:%s",
             gasLevel,gasAlert?"YES":"NO");
    BT.println(b);
  }
  else if (!strcmp(cmd,"STATUS")) {
    char b[220];
    snprintf(b,sizeof(b),
      "door:%s sys:%s rfid:%s light:%s fan:%s spd:%d gas:%s buzz:%s",
      doorLocked?"L":"O",
      sysLocked?"Y":"N",
      rfidLocked?"Y":"N",
      lightOn?"ON":"OFF",
      fanOn?"ON":"OFF",fanSpd,
      gasAlert?"YES":"NO",
      (bCont||bOn)?"ON":"OFF");
    BT.println(b);
  }
  else BT.println("ERR:UNKNOWN");
}

// ════════════════════════════════════════════
//  SETUP
// ════════════════════════════════════════════
void setup() {
  Serial.begin(115200);
  delay(100);

  // Fan — force OFF before anything else
  pinMode(FAN_IN1, OUTPUT); digitalWrite(FAN_IN1, LOW);
  pinMode(FAN_ENA, OUTPUT); digitalWrite(FAN_ENA, LOW);
  delay(50);
  ledcAttach(FAN_ENA, 1000, 8);
  ledcWrite(FAN_ENA, 0);

  // Relay — OFF
  pinMode(RELAY_PIN, OUTPUT); digitalWrite(RELAY_PIN, HIGH);

  // Buzzer
  pinMode(BUZZ_PIN, OUTPUT); noTone(BUZZ_PIN);

  // MQ5
  pinMode(MQ5_AO, INPUT);
  pinMode(MQ5_DO, INPUT);

  // LCD — init first so warmup message shows
  Wire.begin(21, 22);
  lcd.init(); lcd.backlight();

  // MQ5 warmup
  lcdShow("MQ5 Warming up", "Please wait...");
  delay(5000);

  lcdShow("Home Automation", "Starting...");

  // Servo
  doorServo.attach(SERVO_PIN);
  doorServo.write(90);

  // RFID
  SPI.begin();
  mfrc.PCD_Init();
  delay(50);
  Serial.println("RFID OK");

  // WiFi
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  lcdShow("Connecting WiFi", "Please wait...");
  Serial.print("WiFi connecting");
  int tries = 0;
  while (WiFi.status() != WL_CONNECTED && tries < 40) {
    delay(500); Serial.print("."); tries++;
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi OK: " + WiFi.localIP().toString());
    lcd.clear();
    lcd.setCursor(0,0); lcd.print("WiFi OK!");
    lcd.setCursor(0,1); lcd.print(WiFi.localIP());
    delay(2500);
  } else {
    Serial.println("\nWiFi FAILED");
    lcdShow("WiFi FAILED", "Check credentials");
    delay(2000);
  }

  // Web server routes
  server.on("/status",      HTTP_GET,     hStatus);
  server.on("/status",      HTTP_OPTIONS, optHandler);
  server.on("/door",        HTTP_POST,    hDoor);
  server.on("/door",        HTTP_OPTIONS, optHandler);
  server.on("/light",       HTTP_POST,    hLight);
  server.on("/light",       HTTP_OPTIONS, optHandler);
  server.on("/fan",         HTTP_POST,    hFan);
  server.on("/fan",         HTTP_OPTIONS, optHandler);
  server.on("/buzzer/stop", HTTP_POST,    hBuzzStop);
  server.on("/buzzer/stop", HTTP_OPTIONS, optHandler);
  server.on("/reset",       HTTP_POST,    hReset);
  server.on("/reset",       HTTP_OPTIONS, optHandler);
  server.begin();
  Serial.println("Web server started");

  // Bluetooth
  BT.begin("HomeAuto_ESP32");
  Serial.println("BT ready");

  lcdShow("System Ready!", "Scan/Enter code");
  buzz(2, 200, 100);
}

// ════════════════════════════════════════════
//  LOOP
// ════════════════════════════════════════════
void loop() {
  server.handleClient();
  buzzTick();

  // Gas check every 2 seconds
  static unsigned long lastGas = 0;
  if (millis() - lastGas > 2000) {
    lastGas = millis();
    checkGas();
  }

  // Keypad
  char k = kpad.getKey();
  if (k) handleKey(k);

  // RFID
  if (mfrc.PICC_IsNewCardPresent() && mfrc.PICC_ReadCardSerial()) {
    char uid[9] = "";
    for (byte i = 0; i < mfrc.uid.size && i < 4; i++) {
      char h[3];
      snprintf(h, sizeof(h), "%02X", mfrc.uid.uidByte[i]);
      strcat(uid, h);
    }
    handleCard(uid);
    mfrc.PICC_HaltA();
    mfrc.PCD_StopCrypto1();
  }

  // Bluetooth
  static char btBuf[32];
  static int  btLen = 0;
  while (BT.available()) {
    char c = BT.read();
    if (c == '\n' || c == '\r') {
      if (btLen > 0) {
        btBuf[btLen] = '\0';
        for (int i = 0; i < btLen; i++)
          btBuf[i] = toupper((unsigned char)btBuf[i]);
        handleBT(btBuf);
        btLen = 0;
      }
    } else if (btLen < 31) btBuf[btLen++] = c;
  }
}