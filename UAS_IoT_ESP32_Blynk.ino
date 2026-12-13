// KONFIGURASI BLYNK 
// Salin dari Blynk Console > Devices > (device Anda) > Firmware Configuration
// HARUS berada di paling atas, sebelum semua #include
#define BLYNK_TEMPLATE_ID   "TMPL6dwVP669s"
#define BLYNK_TEMPLATE_NAME "Pemantauan Api dan Cahaya untuk Deteksi Kebakaran"
#define BLYNK_AUTH_TOKEN    "yRFbXXMF5HtDLZZo8zBZCDSQ9grRK7qY"
#define BLYNK_PRINT Serial

#include <WiFi.h>
#include <WiFiClient.h>
#include <BlynkSimpleEsp32.h>
#include <DHT.h>

// WIFI (2,4 GHz)
char ssid[] = "P=NAMA WIFI";
char pass[] = "PASSWORD WIFI";

// PIN (ESP32)
#define DHTPIN     17     // Data DHT11 -> GPIO17
#define DHTTYPE    DHT11

#define LDR_PIN    32     // ADC1_CH4, aman dipakai walau WiFi aktif
#define LED_PIN    13     // LED eksternal (+ resistor 220-330 ohm)
#define BUZZER_PIN 27

// PARAMETER 
// Arduino UNO: ADC 10-bit (0-1023), ambang 408
// ESP32      : ADC 12-bit (0-4095), ambang disetarakan: 408 * 4095 / 1023 ≈ 1633
#define LDR_THRESHOLD   1633
#define TEMP_THRESHOLD  27.0

#define BUZZER_FREQ     3000   // Hz
#define BUZZER_RES      8      // bit (dipakai core 3.x / LEDC)
#define BUZZER_CHANNEL  0      // dipakai core 2.x

// VIRTUAL PIN BLYNK
// V0 = Suhu (Double), V1 = Kelembapan (Double),
// V2 = LDR (Integer), V3 = Status alarm 0/1 (Integer)
#define VPIN_SUHU    V0
#define VPIN_LEMBAB  V1
#define VPIN_LDR     V2
#define VPIN_ALARM   V3

DHT dht(DHTPIN, DHTTYPE);
BlynkTimer timer;

// Jeda minimal antar notifikasi (supaya batas 100 event/hari tidak cepat habis)
const unsigned long JEDA_EVENT = 60000;   // 60 detik
unsigned long terakhirEvent = 0;
bool eventPertama = true;
bool eventSudahDikirim = false;   // true = notifikasi untuk alarm yang sedang aktif sudah terkirim

// Jeda antar percobaan sambung ulang ke Blynk
const unsigned long JEDA_COBA_BLYNK = 10000;   // 10 detik
unsigned long terakhirCobaBlynk = 0;

// BUZZER (kompatibel core 2.x & 3.x)
void buzzerBegin() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(BUZZER_PIN, BUZZER_FREQ, BUZZER_RES);
#else
  ledcSetup(BUZZER_CHANNEL, BUZZER_FREQ, BUZZER_RES);
  ledcAttachPin(BUZZER_PIN, BUZZER_CHANNEL);
#endif
}

void buzzerOn() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWriteTone(BUZZER_PIN, BUZZER_FREQ);
#else
  ledcWriteTone(BUZZER_CHANNEL, BUZZER_FREQ);
#endif
}

void buzzerOff() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWriteTone(BUZZER_PIN, 0);
#else
  ledcWriteTone(BUZZER_CHANNEL, 0);
#endif
}

// BACA SENSOR + ALARM + KIRIM KE BLYNK 
// Dipanggil otomatis tiap 2 detik oleh BlynkTimer
void bacaDanKirim() {
  // Status koneksi (membantu mencari masalah lewat Serial Monitor)
  Serial.print(WiFi.status() == WL_CONNECTED ? "[WiFi OK] " : "[WiFi belum] ");
  Serial.print(Blynk.connected() ? "[Blynk OK] " : "[Blynk belum] ");

  int nilaiLDR = analogRead(LDR_PIN);

  float temperatur = dht.readTemperature();
  float kelembapan = dht.readHumidity();

  // Cek apakah pembacaan berhasil
  if (isnan(temperatur) || isnan(kelembapan)) {
    Serial.println("Gagal membaca DHT11!");
    return;
  }

  Serial.print("LDR: ");
  Serial.print(nilaiLDR);

  Serial.print("  Suhu: ");
  Serial.print(temperatur);
  Serial.print(" °C");

  Serial.print("  Kelembapan: ");
  Serial.print(kelembapan);
  Serial.println(" %");

  // Alarm lokal: tetap bekerja walau WiFi/Blynk tidak tersambung
  bool alarmAktif = (nilaiLDR > LDR_THRESHOLD && temperatur > TEMP_THRESHOLD);

  if (alarmAktif) {
    digitalWrite(LED_PIN, HIGH);
    buzzerOn();
  } else {
    digitalWrite(LED_PIN, LOW);
    buzzerOff();
  }

  // Alarm sudah mati -> siap mengirim notifikasi lagi pada alarm berikutnya
  if (!alarmAktif) eventSudahDikirim = false;

  // Kirim data + notifikasi hanya jika Blynk tersambung
  if (Blynk.connected()) {
    Blynk.virtualWrite(VPIN_SUHU, temperatur);
    Blynk.virtualWrite(VPIN_LEMBAB, kelembapan);
    Blynk.virtualWrite(VPIN_LDR, nilaiLDR);
    Blynk.virtualWrite(VPIN_ALARM, alarmAktif ? 1 : 0);

    // Notifikasi HP: dikirim sekali per alarm, begitu Blynk tersambung
    // Butuh event dengan kode "alarm_aktif" di Blynk Console (Template > Events)
    if (alarmAktif && !eventSudahDikirim &&
        (eventPertama || millis() - terakhirEvent >= JEDA_EVENT)) {
      Blynk.logEvent("alarm_aktif", "Terang dan suhu tinggi terdeteksi!");
      Serial.println(">> Event alarm_aktif dikirim");
      terakhirEvent = millis();
      eventPertama = false;
      eventSudahDikirim = true;
    }
  }
}

// SETUP 
void setup() {
  pinMode(LED_PIN, OUTPUT);

  Serial.begin(115200);   // ubah Serial Monitor ke 115200
  delay(500);
  Serial.println("Memulai sistem...");

  analogReadResolution(12);                   // 0-4095
  analogSetPinAttenuation(LDR_PIN, ADC_11db); // rentang input ~0-3.3V

  buzzerBegin();
  dht.begin();

  // Tidak menunggu koneksi: sensor dan alarm lokal langsung jalan
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, pass);
  Blynk.config(BLYNK_AUTH_TOKEN);

  timer.setInterval(2000L, bacaDanKirim);     // DHT11 stabil dibaca tiap 2 detik
}

// LOOP 
void loop() {
  if (WiFi.status() == WL_CONNECTED) {
    if (!Blynk.connected()) {
      // Coba sambung ke Blynk tiap 10 detik (maksimal menunggu 3 detik)
      if (millis() - terakhirCobaBlynk >= JEDA_COBA_BLYNK) {
        terakhirCobaBlynk = millis();
        Blynk.connect(3000);
      }
    } else {
      Blynk.run();
    }
  }
  timer.run();
}
