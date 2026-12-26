
  #include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include "MAX30100_PulseOximeter.h"

LiquidCrystal_I2C lcd(0x27, 16, 2);
PulseOximeter pox;
const int BUZZER = 8;    // active buzzer
const int BUTTON = 2;    // button to GND
const int TEMP_PIN = A0; // LM35 output

// Alarm limits
const int BPM_LOW = 50, BPM_HIGH = 100, SPO2_LOW = 92;
const float TEMP_HIGH = 38.0;
const float TEMP_CAL = 1.0;  // thermometer reading / LCD reading
const unsigned long MUTE_TIME = 120000UL;  // 2 minutes

bool muted = false, signalLost = false, handOn = false;
unsigned long lastShow = 0, lastSample = 0, lastValid = 0, mutedAt = 0;

long tempSum = 0;
int tempCount = 0;
float tempC = 0, roomTemp = 0;

int hist[7], spHist[7];
int count = 0, pos = 0;
int badCount = 0;

int median(const int *h) {
  if (count < 3) return 0;
  int s[7];
  for (int i = 0; i < count; i++) {
    int v = h[i], j = i - 1;
    while (j >= 0 && s[j] > v) { s[j + 1] = s[j]; j--; }
    s[j + 1] = v;
  }
  return s[count / 2];
}

void resetReadings() {
  if (count >= 3) signalLost = true;
  count = 0;
  pos = 0;
}

float toCelsius(float raw) {
  return raw * 110.0 / 1024.0 * TEMP_CAL;  // 1.1 V ref, 10 mV per C
}

void readTemperature() {
  if (millis() - lastSample < 20) return;
  lastSample = millis();
  tempSum += analogRead(TEMP_PIN);
  if (++tempCount == 50) {  // average over about 1 s
    tempC = toCelsius(tempSum / 50.0);
    tempSum = 0;
    tempCount = 0;
    if (tempC >= roomTemp + 1.5) handOn = true;
    else if (tempC < roomTemp + 1.0) handOn = false;
  }
}

void readButton() {
  static bool last = HIGH, stable = HIGH;
  static unsigned long changed = 0;
  bool now = digitalRead(BUTTON);
  if (now != last) { last = now; changed = millis(); }
  if (millis() - changed > 30 && now != stable) {
    stable = now;
    if (stable == LOW) {
      muted = !muted;
      mutedAt = millis();
      if (muted) digitalWrite(BUZZER, LOW);
    }
  }
}

void takeReading() {
  int bpm = (int)(pox.getHeartRate() + 0.5);
  int ox = pox.getSpO2();

  if (bpm > 0 && ox > 0 && ox <= 100) {
    hist[pos] = bpm;
    spHist[pos] = ox;
    pos = (pos + 1) % 7;
    if (count < 7) count++;
    badCount = 0;
    signalLost = false;
    lastValid = millis();
  } else if (++badCount >= 5) {
    resetReadings();
  }

  if (count > 0 && millis() - lastValid > 5000) resetReadings();
}

void showAndAlarm() {
  int bpm = median(hist);
  int spo2 = median(spHist);
  char line[17], temp[8], out[17];

  if (bpm > 0) snprintf(line, sizeof(line), "BPM:%3d SpO2:%3d", bpm, spo2);
  else snprintf(line, sizeof(line), "%-16s", signalLost ? "No signal!" : "Place finger");
  lcd.setCursor(0, 0);
  lcd.print(line);

  bool alarm = signalLost ||
               (handOn && tempC >= TEMP_HIGH) ||
               (bpm > 0 && (bpm < BPM_LOW || bpm > BPM_HIGH || spo2 < SPO2_LOW));

  if (handOn) dtostrf(tempC, 4, 1, temp);
  else strcpy(temp, "--.-");
  snprintf(line, sizeof(line), "T:%sC %s", temp,
           muted ? "MUTED" : (alarm ? "ALERT" : ""));
  snprintf(out, sizeof(out), "%-16s", line);
  lcd.setCursor(0, 1);
  lcd.print(out);

  // beep on alternate seconds while the alarm is active
  static bool beep = false;
  beep = !beep;
  digitalWrite(BUZZER, alarm && !muted && beep);

  Serial.print(bpm);  Serial.print(',');
  Serial.print(spo2); Serial.print(',');
  Serial.println(tempC, 1);
}

void setup() {
  Serial.begin(115200);
  analogReference(INTERNAL);  // Uno/Nano: 1.1 V
  pinMode(BUZZER, OUTPUT);
  digitalWrite(BUZZER, LOW);
  pinMode(BUTTON, INPUT_PULLUP);

  lcd.init();
  lcd.backlight();
  lcd.print("Starting...");

  // room temperature (do not touch the LM35 now)
  analogRead(TEMP_PIN);
  delay(500);
  long sum = 0;
  for (int i = 0; i < 50; i++) {
    sum += analogRead(TEMP_PIN);
    delay(10);
  }
  roomTemp = toCelsius(sum / 50.0);
  tempC = roomTemp;

  if (!pox.begin()) {
    lcd.clear();
    lcd.print("Sensor error");
    while (true) {}
  }
  pox.setIRLedCurrent(MAX30100_LED_CURR_7_6MA);
  lcd.clear();
}

void loop() {
  pox.update();  // must run often, so never use delay() here
  readTemperature();
  readButton();

  if (muted && millis() - mutedAt > MUTE_TIME) muted = false;

  if (millis() - lastShow >= 1000) {
    lastShow = millis();
    takeReading();
    showAndAlarm();
  }
}


