#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DHT.h>
#include <RTClib.h>
#include <Keypad.h>
#include <EEPROM.h>

#define DHT_PIN 4
#define DHT_TYPE DHT22
#define RELAY_PIN 18
#define SOIL_MOISTURE_PIN 34  // Chân analog để đọc cảm biến độ ẩm đất

DHT dhtSensor(DHT_PIN, DHT_TYPE);
RTC_DS1307 rtc;
LiquidCrystal_I2C lcd(0x27, 16, 2);

const byte ROWS = 4, COLS = 4;
char keys[ROWS][COLS] = {
    {'1', '2', '3', 'A'},
    {'4', '5', '6', 'B'},
    {'7', '8', '9', 'C'},
    {'*', '0', '#', 'D'}
};
byte rowPins[ROWS] = {13, 12, 14, 27}, colPins[COLS] = {26, 25, 33, 32};
Keypad keypad = Keypad(makeKeymap(keys), rowPins, colPins, ROWS, COLS);

bool autoMode = false;
float tempThreshold = 30.0, soilMoistureThreshold = 30.0;
int alarmHour = 7, alarmMinute = 0;
bool relayState = false;
unsigned long relayStartTime = 0, modeChangeTime = 0;
bool showModeMessage = false;
bool showMenu = false;
unsigned long menuStartTime = 0;
unsigned long lastKeyPressTime = 0;
const unsigned long debounceDelay = 50;
unsigned long lcdUpdateTime = 0;
const unsigned long lcdDelay = 500;

int readSoilMoisture() {
  int sensorValue = analogRead(SOIL_MOISTURE_PIN);
  int dryValue = 4095;
  int wetValue = 1500;
  int percentage = map(sensorValue, dryValue, wetValue, 0, 100);
  return constrain(percentage, 0, 100);
}

void saveSettings() {
    EEPROM.put(0, tempThreshold);
    EEPROM.put(4, soilMoistureThreshold);
    EEPROM.put(8, alarmHour);
    EEPROM.put(10, alarmMinute);
    EEPROM.commit();
}

void loadSettings() {
    EEPROM.get(0, tempThreshold);
    EEPROM.get(4, soilMoistureThreshold);
    EEPROM.get(8, alarmHour);
    EEPROM.get(10, alarmMinute);
}

void displayMode() {
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Mode: ");
    lcd.print(autoMode ? "AUTO" : "MANUAL");
    modeChangeTime = millis();
    showModeMessage = true;
}

void displayMenu() {
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("A:Auto  B:Manual");
    lcd.setCursor(0, 1);
    lcd.print("C:Temps #:Times");
    showMenu = true;
    menuStartTime = millis();
}

void updateLCD() {
    DateTime now = rtc.now();
    float temperature = dhtSensor.readTemperature();
    int soilMoisture = readSoilMoisture();

    if (showModeMessage && millis() - modeChangeTime >= 3000) {
        showModeMessage = false;
    }

    if (showMenu && millis() - menuStartTime >= 5000) {
        showMenu = false;
    }

    if (!showModeMessage && !showMenu && millis() - lcdUpdateTime >= lcdDelay) {
        lcd.clear();
        lcd.setCursor(0, 0);
        lcd.printf("%.1fC  %d%%", temperature, soilMoisture);
        lcd.setCursor(3, 1);
        lcd.printf("%02d:%02d:%02d", now.hour(), now.minute(), now.second());
        if (relayState) {
            lcd.setCursor(14, 1);
            lcd.print("RL");
        }
        lcdUpdateTime = millis();
    }
}

int getNumberInput(const char *prompt) {
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print(prompt);
    String input = "";

    while (input.length() < 2) {
        char key = keypad.getKey();
        if (key >= '0' && key <= '9') {
            input += key;
            lcd.setCursor(input.length(), 1);
            lcd.print(key);
        }
    }
    return input.toInt();
}

void setThresholds() {
    tempThreshold = getNumberInput("Set Nhiet do:");
    soilMoistureThreshold = getNumberInput("Set Do am dat:");
    saveSettings();
    displayMode();
}

void setAlarm() {
    bool validInput = false;
    while (!validInput) {
        alarmHour = getNumberInput("Gio (00-23):");
        if (alarmHour < 0 || alarmHour >= 24) {
            lcd.clear();
            lcd.setCursor(0, 0);
            lcd.print("Gio sai! Nhap lai.");
            delay(1000);
            continue;
        }

        alarmMinute = getNumberInput("Phut (00-59):");
        if (alarmMinute < 0 || alarmMinute >= 60) {
            lcd.clear();
            lcd.setCursor(0, 0);
            lcd.print("Phut sai! Nhap lai.");
            delay(1000);
            continue;
        }

        validInput = true;
    }

    saveSettings();
    displayMode();
}

void controlRelay(bool state) {
    relayState = state;
    digitalWrite(RELAY_PIN, state ? HIGH : LOW);
    if (state && autoMode) {
        relayStartTime = millis();
    }
}

void checkAutoMode() {
    DateTime now = rtc.now();
    float temperature = dhtSensor.readTemperature();
    int soilMoisture = readSoilMoisture();

    bool tempExceed = (temperature > tempThreshold);
    bool soilDry = (soilMoisture < soilMoistureThreshold);
    bool alarmTime = (now.hour() == alarmHour && now.minute() == alarmMinute && now.second() == 0);

    if ((tempExceed || soilDry || alarmTime) && !relayState) {
        controlRelay(true);
    }
}

void checkRelayTimeout() {
    if (relayState && millis() - relayStartTime >= 3000) {
        controlRelay(false);
    }
}

void setup() {
    Serial.begin(115200);
    Wire.begin();
    EEPROM.begin(20);

    dhtSensor.begin();
    lcd.init();
    lcd.backlight();
    pinMode(RELAY_PIN, OUTPUT);
    pinMode(SOIL_MOISTURE_PIN, INPUT);
    controlRelay(false);

    if (!rtc.begin()) {
        Serial.println("Không tìm thấy RTC!");
        while (1);
    }

    if (!rtc.isrunning()) {
        rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
    }

    loadSettings();
    displayMode();
}

void loop() {
    updateLCD();

    if (autoMode) {
        checkRelayTimeout();
    }

    char key = keypad.getKey();
    unsigned long currentMillis = millis();

    if (key) {
        if (currentMillis - lastKeyPressTime >= debounceDelay) {
            lastKeyPressTime = currentMillis;

            if (key == '*') {
                displayMenu();
            } else if (key == 'A') {
                autoMode = true;
                displayMode();
            } else if (key == 'B') {
                autoMode = false;
                controlRelay(false);
                displayMode();
            } else if (key == 'C') {
                setThresholds();
            } else if (key == '#') {
                setAlarm();
            } else if (key == 'D' && !autoMode) {
                controlRelay(!relayState);  // Đảo trạng thái và giữ nguyên
            }
        }
    }

    if (autoMode) {
        checkAutoMode();
    }

    delay(50);
}
