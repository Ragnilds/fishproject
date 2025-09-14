#include <EEPROM.h>
#include "GravityTDS.h"
#include <OneWire.h>
#include <DallasTemperature.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <WiFi.h>
#include <WiFiClient.h>

// Pin definitions
#define TdsSensorPin A1
#define pHSensorPin A0
#define Offset 0.00
#define samplingInterval 10000
#define ArrayLenth  40
#define ONE_WIRE_BUS 9
#define DO_PIN A2

// Objek sensor
GravityTDS gravityTds;
OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature sensors(&oneWire);

// WiFi dan server
const char* ssid = "SmartRoomPrototype";
const char* password = "Binus123!";
const char* serverHost = "10.37.35.73";
const int serverPort = 80;
const char* serverPath = "/iot_perikanan/install.php";

// Variabel pH
int pHArray[ArrayLenth];
int pHArrayIndex = 0;
float voltage, pHValue;

// Variabel TDS
float temperature = 25, tdsValue = 0;

// Variabel DO
#define VREF 5000
#define ADC_RES 1024
#define READ_TEMP (25)
#define CAL1_V (131)
#define CAL1_T (25)
#define CAL2_V (1300)
#define CAL2_T (15)
#define TWO_POINT_CALIBRATION 0
const uint16_t DO_Table[41] = {
  14460, 14220, 13820, 13440, 13090, 12740, 12420, 12110, 11810, 11530,
  11260, 11010, 10770, 10530, 10300, 10080, 9860, 9660, 9460, 9270,
  9080, 8900, 8730, 8570, 8410, 8250, 8110, 7960, 7820, 7690,
  7560, 7430, 7300, 7180, 7070, 6950, 6840, 6730, 6630, 6530, 6410
};
uint8_t Temperaturet;
uint16_t ADC_Raw;
uint16_t ADC_Voltage;
uint16_t DO;

// LCD I2C
LiquidCrystal_I2C lcd(0x27, 16, 2);

// Timer tampilan LCD
unsigned long displayTimer = 0;
int displayState = 0;  // 0: TDS, 1: pH, 2: Temp, 3: DO

// Kalibrasi pH
float pH1 = 4.01, Voltage1 = 3.31;
float pH2 = 6.86, Voltage2 = 2.92;
float slope = (pH2 - pH1) / (Voltage2 - Voltage1);
float intercept = pH1 - (slope * Voltage1);

void setup() {
  Serial.begin(115200);

  // TDS sensor setup
  gravityTds.setPin(TdsSensorPin);
  gravityTds.setAref(3.3);  // 3.3V untuk Arduino R4
  gravityTds.setAdcRange(1024);  // 10-bit ADC
  gravityTds.begin();

  // Koneksi WiFi
  Serial.print("Connecting to WiFi");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nConnected to WiFi");

  // LCD
  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("WiFi Connected");
  delay(2000);

  // Sensor suhu
  sensors.begin();
}

void loop() {
  static unsigned long samplingTime = millis();

  if (millis() - samplingTime > samplingInterval) {
    samplingTime = millis();

    // Baca pH sensor
    pHArray[pHArrayIndex++] = analogRead(pHSensorPin);
    if (pHArrayIndex == ArrayLenth) pHArrayIndex = 0;
    voltage = averageArray(pHArray, ArrayLenth) * 5.0 / 1024;
    pHValue = slope * voltage + intercept;

    // Baca suhu dan TDS
    sensors.requestTemperatures();
    temperature = sensors.getTempCByIndex(0);
    if (temperature > -50 && temperature < 100) { // validasi suhu
      gravityTds.setTemperature(temperature);
      gravityTds.update();
      tdsValue = gravityTds.getTdsValue();

      // Baca DO
      Temperaturet = (uint8_t)READ_TEMP;
      ADC_Raw = analogRead(DO_PIN);
      ADC_Voltage = uint32_t(VREF) * ADC_Raw / ADC_RES;
      DO = readDO(ADC_Voltage, Temperaturet);

      // Kirim data
      sendDataToServer(pHValue, tdsValue, temperature, DO);
    } else {
      Serial.println("❌ Error: Sensor suhu tidak terbaca.");
    }
  }

  // Ganti tampilan LCD setiap 5 detik
  if (millis() - displayTimer > 5000) {
    displayTimer = millis();
    displayState = (displayState + 1) % 4;

    lcd.clear();
    switch (displayState) {
      case 0:
        lcd.setCursor(0, 0); lcd.print("TDS");
        lcd.setCursor(0, 1); lcd.print(tdsValue, 0); lcd.print(" ppm");
        break;
      case 1:
        lcd.setCursor(0, 0); lcd.print("pH");
        lcd.setCursor(0, 1); lcd.print(pHValue, 2);
        break;
      case 2:
        lcd.setCursor(0, 0); lcd.print("Temp");
        lcd.setCursor(0, 1); lcd.print(temperature, 1); lcd.print(" C");
        break;
      case 3:
        lcd.setCursor(0, 0); lcd.print("DO");
        lcd.setCursor(0, 1); lcd.print(DO, 2); lcd.print(" mg/L");
        break;
    }
  }
}

void sendDataToServer(float pHValue, float tdsValue, float temperature, float DO) {
  WiFiClient client;

  if (client.connect(serverHost, serverPort)) {
    String httpRequestData = "ph=" + String(pHValue, 2) +
                             "&tds=" + String(tdsValue, 0) +
                             "&temperature=" + String(temperature, 1) +
                             "&do=" + String(DO, 2);

    client.println("POST " + String(serverPath) + " HTTP/1.1");
    client.println("Host: " + String(serverHost));
    client.println("Content-Type: application/x-www-form-urlencoded");
    client.print("Content-Length: ");
    client.println(httpRequestData.length());
    client.println();
    client.print(httpRequestData);

    String response = "";
    unsigned long timeout = millis();
    while (client.available() == 0) {
      if (millis() - timeout > 5000) {
        Serial.println("Timeout waiting for server");
        return;
      }
    }

    while (client.available()) {
      String line = client.readStringUntil('\n');
      response += line + "\n";
    }
    Serial.println("Server Response:");
    Serial.println(response);

    if (response.indexOf("Data berhasil disimpan") >= 0) {
      Serial.println("✅ Data terkirim ke server.");
    } else {
      Serial.println("❌ Gagal mengirim data.");
    }
  } else {
    Serial.println("❌ Gagal koneksi ke server.");
  }

  client.stop();
}

// Fungsi menghitung rata-rata dengan buang nilai ekstrim
double averageArray(int* arr, int number) {
  int i, min, max;
  double avg;
  long amount = 0;

  if (number <= 0) return 0;
  if (number < 5) {
    for (i = 0; i < number; i++) amount += arr[i];
    return (double)amount / number;
  } else {
    if (arr[0] < arr[1]) { min = arr[0]; max = arr[1]; }
    else { min = arr[1]; max = arr[0]; }

    for (i = 2; i < number; i++) {
      if (arr[i] < min) { amount += min; min = arr[i]; }
      else if (arr[i] > max) { amount += max; max = arr[i]; }
      else amount += arr[i];
    }
    avg = (double)amount / (number - 2);
  }
  return avg;
}

// Fungsi hitung DO
int16_t readDO(uint32_t voltage_mv, uint8_t temperature_c) {
#if TWO_POINT_CALIBRATION == 0
  uint16_t V_saturation = (uint32_t)CAL1_V + (uint32_t)35 * temperature_c - (uint32_t)CAL1_T * 35;
  return (voltage_mv * DO_Table[temperature_c] / V_saturation);
#else
  uint16_t V_saturation = (int16_t)((int8_t)temperature_c - CAL2_T) * ((uint16_t)CAL1_V - CAL2_V) / ((uint8_t)CAL1_T - CAL2_T) + CAL2_V;
  return (voltage_mv * DO_Table[temperature_c] / V_saturation);
#endif
}