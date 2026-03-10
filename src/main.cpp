#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <VL53L0X.h>
#include <Adafruit_BMP280.h>

// --- PINOUT ---
#define BTN_PREV 2
#define BTN_NEXT 3
#define VOLT_PIN A0
#define OLED_ADDR 0x3C

// --- OGGETTI ---
Adafruit_SSD1306 display(128, 32, &Wire, -1);
VL53L0X sensor;
Adafruit_BMP280 bmp;

// --- CALIBRAZIONE SENSORI (MODIFICATA) ---
const float TEMP_OFFSET = -2.5;
// Offset ricalcolato: Leggeva 130, reale 100 -> Togliamo 30mm
const int LASER_OFFSET = -30;

// --- VARIABILI SISTEMA ---
int currentMode = 0; // 0=Oscilloscopio, 1=Voltmetro, 2=Metro, 3=Meteo
const int MAX_MODES = 4;

unsigned long lastDebounceTime = 0;
const int debounceDelay = 200;

int graphData[128];
const float DIVIDER = 5.0;
const float VREF = 5.0;

void setup()
{
  Serial.begin(9600);
  Wire.begin();

  pinMode(BTN_PREV, INPUT_PULLUP);
  pinMode(BTN_NEXT, INPUT_PULLUP);

  // 1. OLED INIT
  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR))
  {
    for (;;)
      ;
  }

  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println(F("MULTITOOL v4"));
  display.println(F("Calibrated..."));
  display.display();

  // 2. LASER INIT
  sensor.setTimeout(500);
  if (!sensor.init())
  {
    display.setCursor(0, 20);
    display.println(F("Laser Error"));
  }
  else
  {
    // Aumentiamo il tempo per singola misura per più precisione
    sensor.setMeasurementTimingBudget(30000);
    sensor.startContinuous();
  }
  display.display();

  // 3. BMP280 INIT
  if (!bmp.begin(0x76))
  {
    if (!bmp.begin(0x77))
      Serial.println(F("BMP Error"));
  }

  delay(1000);
  for (int i = 0; i < 128; i++)
    graphData[i] = 31;
}

// --- MODALITÀ 0: OSCILLOSCOPIO ---
void screenOscilloscope()
{
  int rawSum = 0;
  for (int i = 0; i < 4; i++)
    rawSum += analogRead(VOLT_PIN);
  float raw = rawSum / 4.0;

  float voltage = (raw * VREF / 1024.0) * DIVIDER;
  if (voltage < 0.1)
    voltage = 0.0;

  int y = map((long)(voltage * 100), 0, 1600, 31, 0);
  if (y < 0)
    y = 0;
  if (y > 31)
    y = 31;

  memmove(&graphData[0], &graphData[1], 127 * sizeof(int));
  graphData[127] = y;

  display.clearDisplay();
  for (int i = 0; i < 127; i++)
  {
    display.drawLine(i, graphData[i], i + 1, graphData[i + 1], WHITE);
  }
  display.fillRect(0, 0, 40, 9, BLACK);
  display.setCursor(0, 0);
  display.setTextSize(1);
  display.print(voltage, 1);
  display.print(F("V"));
}

// --- MODALITÀ 1: VOLTMETRO SEMPLICE ---
void screenSimpleVoltmeter()
{
  int rawSum = 0;
  for (int i = 0; i < 8; i++)
    rawSum += analogRead(VOLT_PIN); // Media su 8 letture
  float raw = rawSum / 8.0;

  float voltage = (raw * VREF / 1024.0) * DIVIDER;
  if (voltage < 0.1)
    voltage = 0.0;

  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print(F("VOLTMETRO DC"));

  display.setTextSize(2);
  display.setCursor(0, 12);
  display.print(voltage, 2);
  display.print(F(" V"));

  int barWidth = map((long)(voltage * 100), 0, 1600, 0, 128);
  if (barWidth > 128)
    barWidth = 128;
  display.fillRect(0, 28, barWidth, 4, WHITE);
}

// --- MODALITÀ 2: METRO LASER (STABILIZZATO) ---
void screenDistance()
{
  // --- ALGORITMO DI SMOOTHING ---
  // Prendiamo 10 letture veloci e facciamo la media
  long total = 0;
  int validReadings = 0;

  for (int i = 0; i < 10; i++)
  {
    uint16_t r = sensor.readRangeContinuousMillimeters();
    if (!sensor.timeoutOccurred() && r < 1200)
    {
      total += r;
      validReadings++;
    }
    // Delay minimo tra le micro-letture non serve, il sensore è il collo di bottiglia
  }

  display.clearDisplay();
  display.setCursor(0, 0);
  display.setTextSize(1);
  display.print(F("METRO LASER"));

  if (validReadings > 0)
  {
    // Calcola la media
    int avg_range = total / validReadings;

    // Applica l'offset ORA, sulla media
    int final_dist = avg_range + LASER_OFFSET;

    if (final_dist < 0)
      final_dist = 0; // Mai numeri negativi

    if (avg_range < 30)
    {
      // Zona cieca hardware
      display.setCursor(10, 15);
      display.print(F("Troppo vicino!"));
    }
    else
    {
      display.setTextSize(2);
      display.setCursor(10, 12);
      display.print(final_dist);
      display.setTextSize(1);
      display.print(F(" mm"));

      int bar = map(final_dist, 0, 1000, 0, 128);
      if (bar > 128)
        bar = 128;
      display.fillRect(0, 30, bar, 2, WHITE);
    }
  }
  else
  {
    display.setTextSize(2);
    display.setCursor(10, 12);
    display.print(F("Errore"));
  }
}

// --- MODALITÀ 3: AMBIENTE ---
void screenEnvironment()
{
  float temp = bmp.readTemperature() + TEMP_OFFSET;
  float press = bmp.readPressure() / 100.0F;

  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println(F("METEO"));

  display.setCursor(0, 12);
  display.print(F("T:"));
  display.print(temp, 1);
  display.print(F("C"));

  display.setCursor(64, 12);
  display.print((int)press);
  display.print(F("hPa"));
}

void loop()
{
  if (digitalRead(BTN_PREV) == LOW)
  {
    if (millis() - lastDebounceTime > debounceDelay)
    {
      currentMode--;
      if (currentMode < 0)
        currentMode = MAX_MODES - 1;
      lastDebounceTime = millis();
      if (currentMode == 0)
        for (int i = 0; i < 128; i++)
          graphData[i] = 31;
    }
  }

  if (digitalRead(BTN_NEXT) == LOW)
  {
    if (millis() - lastDebounceTime > debounceDelay)
    {
      currentMode++;
      if (currentMode >= MAX_MODES)
        currentMode = 0;
      lastDebounceTime = millis();
      if (currentMode == 0)
        for (int i = 0; i < 128; i++)
          graphData[i] = 31;
    }
  }

  switch (currentMode)
  {
  case 0:
    screenOscilloscope();
    break;
  case 1:
    screenSimpleVoltmeter();
    break;
  case 2:
    screenDistance();
    break;
  case 3:
    screenEnvironment();
    break;
  }

  display.display();
}