#include <WiFi.h>
#include <HTTPClient.h>
#include <NTPClient.h>
#include <WiFiUdp.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include "DHT.h"

// ==== WiFi ====
const char* ssid = "";
const char* password = "";

// ==== InfluxDB Cloud ====
const char* influxUrl = ""; // Alamat URL InfluxDB kamu dan Nama bucket
const char* token = ""; // Token InfluxDB kamu

// ==== Sensor Pins ====
#define MQ7_PIN 34
#define MQ135_PIN 35
#define DHTPIN 4
#define DHTTYPE DHT22
DHT dht(DHTPIN, DHTTYPE);

// ==== LCD I2C ====
LiquidCrystal_I2C lcd(0x27, 16, 2);

// ==== Kalibrasi Sensor ====
#define RL 10.0
#define VOLTAGE_RES 3.3
#define ADC_RES 4095.0
#define R0_MQ7 10.09
#define R0_MQ135 251.81
#define A_CO 99.042
#define B_CO -1.518
#define A_CO2 110.47
#define B_CO2 -2.862

// ==== NTP (Waktu WIB) ====
WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org", 25200, 60000); // offset WIB (7 jam)

// ==== Pengaturan waktu ====
const unsigned long intervalKirim = 20000;  // 20 detik antar pengiriman
unsigned long lastSendTime = 0;

// ==== LCD ====
int modeTampilan = 0;
unsigned long lastSwitchTime = 0;
const unsigned long intervalSwitch = 5000; // LCD berganti tiap 5 detik

// ==== Batas data ====
const int batas_kirim = 1440;
int jumlah_kirim = 0;

// ==== Variabel ====
float ppmCO = 0, ppmCO2 = 0, suhu = 0, kelembaban = 0;
char waktu[30];

// ==== Fungsi koneksi WiFi ====
void reconnectWiFi() {
if (WiFi.status() != WL_CONNECTED) {
Serial.println("WiFi terputus! Mencoba menyambung kembali...");
lcd.clear();
lcd.setCursor(0, 0);
lcd.print("Reconnecting WiFi");

WiFi.disconnect();
WiFi.begin(ssid, password);

unsigned long startAttempt = millis();
while (WiFi.status() != WL_CONNECTED && millis() - startAttempt < 15000) { // tunggu 15 detik
  delay(500);
  Serial.print(".");
}

if (WiFi.status() == WL_CONNECTED) {
  Serial.println("\nWiFi tersambung ulang!");
  lcd.clear();
  lcd.print("WiFi Reconnected!");
  delay(1000);
  lcd.clear();
} else {
  Serial.println("\nGagal reconnect WiFi, coba lagi nanti.");
  lcd.clear();
  lcd.print("WiFi reconnect");
  lcd.setCursor(0, 1);
  lcd.print("gagal...");
}

}
}

void setup() {
Serial.begin(115200);
lcd.init();
lcd.backlight();

lcd.setCursor(0, 0);
lcd.print("Menghubungkan...");
WiFi.begin(ssid, password);
while (WiFi.status() != WL_CONNECTED) {
delay(500);
Serial.print(".");
}

lcd.clear();
lcd.print("WiFi Terhubung!");
delay(1000);
lcd.clear();
lcd.print("IP:");
lcd.setCursor(0, 1);
lcd.print(WiFi.localIP());

Serial.println("\nWiFi Terhubung!");
Serial.println(WiFi.localIP());

dht.begin();
timeClient.begin();
delay(2000);
lcd.clear();
}

void loop() {
reconnectWiFi(); // Pastikan WiFi selalu tersambung
timeClient.update();

// ==== Cek batas data ====
if (jumlah_kirim >= batas_kirim) {
Serial.println("Batas 1440 data tercapai.");
lcd.clear();
lcd.setCursor(0, 0);
lcd.print("Selesai 1440 data");
lcd.setCursor(0, 1);
lcd.print("Stop kirim data");
while (true) delay(1000);
}

unsigned long currentMillis = millis();

// ==== Kirim data setiap 20 detik ====
if (currentMillis - lastSendTime >= intervalKirim) {
lastSendTime = currentMillis;

// === Ambil waktu WIB ===
time_t epochTime = timeClient.getEpochTime();
struct tm *ptm = localtime(&epochTime);
sprintf(waktu, "%04d-%02d-%02d %02d:%02d:%02d WIB",
        (ptm->tm_year + 1900),
        (ptm->tm_mon + 1),
        (ptm->tm_mday),
        (ptm->tm_hour),
        (ptm->tm_min),
        (ptm->tm_sec));

// === Baca sensor MQ-7 ===
int adcMQ7 = analogRead(MQ7_PIN);
float voltageMQ7 = (adcMQ7 / ADC_RES) * VOLTAGE_RES;
float Rs_MQ7 = ((VOLTAGE_RES * RL) / voltageMQ7) - RL;
ppmCO = A_CO * pow(Rs_MQ7 / R0_MQ7, B_CO);

// === Baca sensor MQ-135 ===
int adcMQ135 = analogRead(MQ135_PIN);
float voltageMQ135 = (adcMQ135 / ADC_RES) * VOLTAGE_RES;
float Rs_MQ135 = ((VOLTAGE_RES * RL) / voltageMQ135) - RL;
ppmCO2 = A_CO2 * pow(Rs_MQ135 / R0_MQ135, B_CO2);

// === Baca DHT22 ===
suhu = dht.readTemperature();
kelembaban = dht.readHumidity();
if (isnan(suhu) || isnan(kelembaban)) {
  Serial.println("Error baca DHT22!");
  return;
}

// === Buat payload ===
String data = "sensor_data ";
data += "CO=" + String(ppmCO, 2) + ",";
data += "CO2=" + String(ppmCO2, 2) + ",";
data += "Suhu=" + String(suhu, 2) + ",";
data += "Kelembaban=" + String(kelembaban, 2) + ",";
data += "Waktu=\"" + String(waktu) + "\"";

Serial.println("\nKirim data ke InfluxDB:");
Serial.println(data);

// === Kirim ke InfluxDB ===
if (WiFi.status() == WL_CONNECTED) {
  HTTPClient http;
  http.begin(influxUrl);
  http.addHeader("Authorization", String("Token ") + token);
  http.addHeader("Content-Type", "text/plain; charset=utf-8");

  int httpResponseCode = http.POST(data);
  if (httpResponseCode > 0) {
    Serial.printf("Data terkirim! Status: %d\n", httpResponseCode);
    jumlah_kirim++;
    Serial.printf("Jumlah data terkirim: %d / %d\n", jumlah_kirim, batas_kirim);
  } else {
    Serial.printf("Gagal kirim: %s\n", http.errorToString(httpResponseCode).c_str());
  }
  http.end();
}

}

// ==== Tampilkan ke LCD ====
unsigned long currentMillisLCD = millis();
if (currentMillisLCD - lastSwitchTime >= intervalSwitch) {
lastSwitchTime = currentMillisLCD;
modeTampilan++;
if (modeTampilan > 4) modeTampilan = 1;

lcd.clear();
switch (modeTampilan) {
  case 1:
    lcd.setCursor(0, 0);
    lcd.print("CO:");
    lcd.print(ppmCO, 2);
    lcd.print(" ppm");
    lcd.setCursor(0, 1);
    lcd.print("Udara CO");
    break;
  case 2:
    lcd.setCursor(0, 0);
    lcd.print("CO2:");
    lcd.print(ppmCO2, 2);
    lcd.print(" ppm");
    lcd.setCursor(0, 1);
    lcd.print("Udara CO2");
    break;
  case 3:
    lcd.setCursor(0, 0);
    lcd.print("Suhu:");
    lcd.print(suhu, 1);
    lcd.print((char)223);
    lcd.print("C ");
    lcd.setCursor(0, 1);
    lcd.print("Hum:");
    lcd.print(kelembaban, 0);
    lcd.print("%");
    break;
  case 4:
    lcd.setCursor(0, 0);
    lcd.print("Data:");
    lcd.print(jumlah_kirim);
    lcd.print("/");
    lcd.print(batas_kirim);
    lcd.setCursor(0, 1);
    lcd.print(timeClient.getFormattedTime());
    break;
}

}
}


