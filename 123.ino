#define BLYNK_TEMPLATE_ID "TMPL68bbtSh3l"
#define BLYNK_TEMPLATE_NAME "Smart Lighting"
#define BLYNK_AUTH_TOKEN "YaSF8F0HIkrd_K1wEpESv-gwOWIrN9KD"

#include <ESP8266WiFi.h>
#include <BlynkSimpleEsp8266.h>
#include <SoftwareSerial.h>

char ssid[] = "Jeremy 17";
char pass[] = "qqqqqqqq";

const uint8_t RELAY_PINS[3] = {D5, D6, D7};
const uint8_t SW1_PIN = D3;
const uint8_t IR_PIN = D1;
const uint8_t PIR_PIN = D4;

const bool IR_ACTIVE_LOW = true;   // true if IR outputs LOW when triggered
const bool DARK_IS_HIGH = true;  // true if D4 reads HIGH when dark; false if LOW when dark

const uint8_t VC02_RX_PIN = D2;    // connect vc-02 tx1 -> d2
const long VC02_BAUD = 9600;       // change to 115200 if your vc-02 uses 115200

SoftwareSerial vcSerial(VC02_RX_PIN, -1);

const unsigned long VOICE_OVERRIDE_MS = 8000UL;
const unsigned long IR_TIMEOUT_MS = 10000UL;
const unsigned long IR_DEBOUNCE_MS = 100UL;
const unsigned long SW_DEBOUNCE_MS = 50UL;
const unsigned long WIFI_RETRY_MS = 30000UL;
const unsigned long BLYNK_RETRY_MS = 10000UL;

bool relayState[3] = {false, false, false};
int lastSw1 = HIGH;
int rawIr = LOW;
int debouncedIr = LOW;
unsigned long lastIrChangeAt = 0;
unsigned long lastSw1ChangeAt = 0;
bool irDrivenOn = false;
bool irArmed = true;
unsigned long irOffAt = 0;
unsigned long voiceOverrideUntil = 0;

bool blynkConfigured = false;
unsigned long lastWifiAttemptAt = 0;
unsigned long lastBlynkAttemptAt = 0;

bool isIrTriggered(int pinState) {
  return IR_ACTIVE_LOW ? (pinState == LOW) : (pinState == HIGH);
}

bool isDarkDetected(int pinState) {
  return DARK_IS_HIGH ? (pinState == HIGH) : (pinState == LOW);
}

void applyRelay(uint8_t ch, bool state) {
  if (ch >= 3) return;
  relayState[ch] = state;
  digitalWrite(RELAY_PINS[ch], state ? LOW : HIGH);
  if (WiFi.status() == WL_CONNECTED && Blynk.connected()) {
    Blynk.virtualWrite(V0 + ch, state ? 1 : 0);
  }
}

void setAllRelays(bool state) {
  voiceOverrideUntil = millis() + VOICE_OVERRIDE_MS;
  if (!state) {
    irDrivenOn = false;
    irArmed = false;
  }
  for (uint8_t i = 0; i < 3; i++) {
    applyRelay(i, state);
  }
}

void handleVcByte(uint8_t b) {
  Serial.print("vc02 byte: 0x");
  if (b < 0x10) Serial.print("0");
  Serial.println(b, HEX);

  switch (b) {
    case 0x11: applyRelay(0, true);  break;
    case 0x10: applyRelay(0, false); break;

    case 0x21:
      voiceOverrideUntil = millis() + VOICE_OVERRIDE_MS;
      irDrivenOn = false;
      irArmed = false;
      applyRelay(1, true);
      break;
    case 0x20:
      voiceOverrideUntil = millis() + VOICE_OVERRIDE_MS;
      irDrivenOn = false;
      irArmed = false;
      applyRelay(1, false);
      break;

    case 0x31:
      voiceOverrideUntil = millis() + VOICE_OVERRIDE_MS;
      applyRelay(2, true);
      break;
    case 0x30:
      voiceOverrideUntil = millis() + VOICE_OVERRIDE_MS;
      applyRelay(2, false);
      break;

    case 0x91: setAllRelays(true);  break;
    case 0x90: setAllRelays(false); break;

    default: break;
  }
}

BLYNK_WRITE(V0) { applyRelay(0, param.asInt() == 1); }
BLYNK_WRITE(V1) {
  bool val = (param.asInt() == 1);
  if (!val) {
    irDrivenOn = false;
    irArmed = false;
  }
  applyRelay(1, val);
}
BLYNK_WRITE(V2) { applyRelay(2, param.asInt() == 1); }

BLYNK_CONNECTED() {
  Serial.println("blynk connected");
  Blynk.syncVirtual(V0, V1, V2);
}

void serviceNetwork(unsigned long now) {
  if (WiFi.status() != WL_CONNECTED) {
    if (now - lastWifiAttemptAt >= WIFI_RETRY_MS) {
      lastWifiAttemptAt = now;
      Serial.println("checking wifi in background...");
      WiFi.begin(ssid, pass);
    }
    return;
  }

  if (!blynkConfigured) {
    Blynk.config(BLYNK_AUTH_TOKEN);
    blynkConfigured = true;
    lastBlynkAttemptAt = now;
    Blynk.connect(1500);
  } else if (!Blynk.connected()) {
    if (now - lastBlynkAttemptAt >= BLYNK_RETRY_MS) {
      lastBlynkAttemptAt = now;
      Blynk.connect(1500);
    }
  } else {
    Blynk.run();
  }
}

void setup() {
  Serial.begin(9600);
  delay(200);
  Serial.println("\nbooting lighting controller...");

  vcSerial.begin(VC02_BAUD);

  for (uint8_t i = 0; i < 3; i++) {
    pinMode(RELAY_PINS[i], OUTPUT);
    digitalWrite(RELAY_PINS[i], HIGH);  // active-low off at boot
    relayState[i] = false;
  }

  pinMode(SW1_PIN, INPUT_PULLUP);
  pinMode(IR_PIN, INPUT);
  pinMode(PIR_PIN, INPUT);

  lastSw1 = digitalRead(SW1_PIN);
  rawIr = digitalRead(IR_PIN);
  debouncedIr = rawIr;

  unsigned long startMs = millis();
  lastIrChangeAt = startMs;
  lastSw1ChangeAt = startMs;
  lastWifiAttemptAt = startMs;

  Serial.print("connecting to wifi: ");
  Serial.println(ssid);

  WiFi.mode(WIFI_STA);
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
  WiFi.begin(ssid, pass);

  int tries = 0;
  while (WiFi.status() != WL_CONNECTED && tries < 12) {
    delay(250);
    Serial.print(".");
    tries++;
    yield();
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("wifi connected! ip: ");
    Serial.println(WiFi.localIP());
    Blynk.config(BLYNK_AUTH_TOKEN);
    blynkConfigured = true;
    lastBlynkAttemptAt = millis();
    Blynk.connect(1500);
  } else {
    Serial.println("wifi unavailable; running local controls and retrying automatically");
  }
}

void loop() {
  unsigned long now = millis();

  serviceNetwork(now);

  while (vcSerial.available() > 0) {
    handleVcByte((uint8_t)vcSerial.read());
  }

  int sw1 = digitalRead(SW1_PIN);
  if (sw1 != lastSw1 && (now - lastSw1ChangeAt) >= SW_DEBOUNCE_MS) {
    lastSw1ChangeAt = now;
    lastSw1 = sw1;
    applyRelay(0, sw1 == LOW);
  }

  int readingIr = digitalRead(IR_PIN);
  if (readingIr != rawIr) {
    rawIr = readingIr;
    lastIrChangeAt = now;
  }

  if ((now - lastIrChangeAt) >= IR_DEBOUNCE_MS && debouncedIr != rawIr) {
    debouncedIr = rawIr;
    bool nowDetected = isIrTriggered(debouncedIr);
    Serial.print("ir state: ");
    Serial.println(nowDetected ? "1 (detected)" : "0 (clear)");
    if (!nowDetected) {
      irArmed = true;
    }
  }

  bool voiceActive = (long)(voiceOverrideUntil - now) > 0;

  if (!voiceActive) {
    bool irDetected = isIrTriggered(debouncedIr);
    if (irDetected && irArmed) {
      if (!irDrivenOn) {
        applyRelay(1, true);
        irDrivenOn = true;
        Serial.println("ir detected -> light 2 on");
      }
      irOffAt = now + IR_TIMEOUT_MS;
    } else if (!irDetected && irDrivenOn && (long)(now - irOffAt) >= 0) {
      applyRelay(1, false);
      irDrivenOn = false;
      Serial.println("10s timeout -> light 2 off");
    }

    int pir = digitalRead(PIR_PIN);
    if (isDarkDetected(pir)) {
      applyRelay(2, true);   // dark -> light 3 on
    } else {
      applyRelay(2, false);  // bright -> light 3 off
    }
  }
}