// ═══════════════════════════════════════════════════════════
// FILE: wtp_field1_analog.ino
// VERSION: 3.0 - COMPLETE ANALOG FIELD DEVICE
// Upload to: ESP32 #1 (Analog Sensors)
//
// ANALOG DATA - 9 POTENTIOMETERS:
//   POT1 (GPIO36): Raw Inlet Flow + Outlet/Distribution Flow
//   POT2 (GPIO39): Raw Turbidity + Treated Turbidity
//   POT3 (GPIO34): Raw pH + Treated pH
//   POT4 (GPIO35): Chlorine Dosing
//   POT5 (GPIO32): Sump Level
//   POT6 (GPIO33): Dist Outlet Pressure + OHT-1,2,3 Pressure
//   POT7 (GPIO25): OHT1-1, OHT1-2, OHT1-3 Tank Level
//   POT8 (GPIO26): OHT-1, OHT-2, OHT-3 Inlet Flow
//   POT9 (GPIO27): OHT-1, OHT-2, OHT-3 Outflow + Distribution Flow
// ═══════════════════════════════════════════════════════════

#include <WiFi.h>

// ═══════════════════════════════════════════════════════════
// NETWORK CONFIGURATION
// ═══════════════════════════════════════════════════════════
const char* ssid     = "KMPS";
const char* password = "KMPSdi$1234";
const char* plc_ip   = "192.168.0.125";  // ← UPDATE to ESP32 PLC IP
const int   plc_port = 8080;

// ═══════════════════════════════════════════════════════════
// PIN ASSIGNMENTS
// ═══════════════════════════════════════════════════════════
#define POT1_PIN  39   // Raw Inlet Flow + Outlet/Dist Flow (shared)
#define POT2_PIN  26  // Raw Turbidity + Treated Turbidity (shared)
#define POT3_PIN  25   // Raw pH + Treated pH (shared)
#define POT4_PIN  35   // Chlorine Dosing
#define POT5_PIN  34   // Sump Level
#define POT6_PIN  33   // Dist Outlet Pressure + OHT1/2/3 Pressure (shared)
#define POT7_PIN  32   // OHT1-1, OHT1-2, OHT1-3 Tank Level (shared)
#define POT8_PIN  27   // OHT-1, OHT-2, OHT-3 Inlet Flow (shared)
#define POT9_PIN  36   // OHT-1, OHT-2, OHT-3 Outflow + Dist Flow (shared)

// ═══════════════════════════════════════════════════════════
// DATA STRUCTURE
// ═══════════════════════════════════════════════════════════
struct AnalogData {
  // POT1
  int raw_inlet_flow;         // 0–500 LPM
  int outlet_dist_flow;       // 0–500 LPM (same pot, same reading)

  // POT2
  int raw_turbidity;          // 0–1000 (÷100 = 0.00–10.00 NTU)
  int treated_turbidity;      // 0–1000 (÷100 = 0.00–10.00 NTU)

  // POT3
  int raw_pH;                 // 650–850  (÷100 = 6.50–8.50)
  int treated_pH;             // 650–850  (÷100 = 6.50–8.50)

  // POT4
  int chlorine_dosing;        // 0–1000  (÷100 = 0.00–10.00 mg/L)

  // POT5
  int sump_level;             // 0–10000 (÷100 = 0.00–100.00 %)

  // POT6
  int dist_outlet_pressure;   // 0–1000  (÷100 = 0.00–10.00 bar)
  int oht1_pressure;          // same pot
  int oht2_pressure;          // same pot
  int oht3_pressure;          // same pot

  // POT7
  int oht1_tank_level;        // 0–10000 (÷100 = %)
  int oht2_tank_level;        // same pot
  int oht3_tank_level;        // same pot

  // POT8
  int oht1_inlet_flow;        // 0–500 LPM
  int oht2_inlet_flow;        // same pot
  int oht3_inlet_flow;        // same pot

  // POT9
  int oht1_outflow;           // 0–500 LPM
  int oht2_outflow;           // same pot
  int oht3_outflow;           // same pot
  int dist_flow;              // same pot
} adata;

SemaphoreHandle_t xMutex;
TaskHandle_t TaskAnalogRead;
TaskHandle_t TaskTCPSend;
TaskHandle_t TaskDisplay;

// ═══════════════════════════════════════════════════════════
// SETUP
// ═══════════════════════════════════════════════════════════
void setup() {
  Serial.begin(115200);
  delay(100);

  Serial.println("\n╔══════════════════════════════════════════════════════════╗");
  Serial.println("║   FIELD DEVICE #1 - ANALOG SENSORS  v3.0                ║");
  Serial.println("║   9 Potentiometers → All Analog Parameters               ║");
  Serial.println("╚══════════════════════════════════════════════════════════╝\n");

  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.print("[WiFi] Connecting");
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println("\n[WiFi] Connected! IP: " + WiFi.localIP().toString());

  xMutex = xSemaphoreCreateMutex();

  xTaskCreatePinnedToCore(TaskAnalogReadCode, "AnalogRead", 4096, NULL, 2, &TaskAnalogRead, 0);
  xTaskCreatePinnedToCore(TaskTCPSendCode,    "TCPSend",    8192, NULL, 3, &TaskTCPSend,    1);
  xTaskCreatePinnedToCore(TaskDisplayCode,    "Display",    4096, NULL, 0, &TaskDisplay,    0);

  Serial.println("[READY] Field Device #1 (Analog) running!\n");
}

// ═══════════════════════════════════════════════════════════
// HELPER: Stable ADC read (average 10 samples)
// ═══════════════════════════════════════════════════════════
int readStableADC(int pin) {
  long sum = 0;
  for (int i = 0; i < 10; i++) {
    sum += analogRead(pin);
    vTaskDelay(pdMS_TO_TICKS(2));
  }
  return (int)(sum / 10);
}

// ═══════════════════════════════════════════════════════════
// TASK 1: ANALOG READ – 100 ms cycle
// ═══════════════════════════════════════════════════════════
void TaskAnalogReadCode(void* parameter) {
  TickType_t xLastWake = xTaskGetTickCount();

  for (;;) {
    int adc1 = readStableADC(POT1_PIN);
    int adc2 = readStableADC(POT2_PIN);
    int adc3 = readStableADC(POT3_PIN);
    int adc4 = readStableADC(POT4_PIN);
    int adc5 = readStableADC(POT5_PIN);
    int adc6 = readStableADC(POT6_PIN);
    int adc7 = readStableADC(POT7_PIN);
    int adc8 = readStableADC(POT8_PIN);
    int adc9 = readStableADC(POT9_PIN);

    if (xSemaphoreTake(xMutex, portMAX_DELAY) == pdTRUE) {

      // POT1 → Flow (0–500 LPM)
      int flow1 = map(adc1, 0, 4095, 0, 500);
      adata.raw_inlet_flow   = flow1;
      adata.outlet_dist_flow = flow1;   // same physical pot

      // POT2 → Turbidity (0–10.00 NTU stored as 0–1000)
      int turb = map(adc2, 0, 4095, 0, 1000);
      adata.raw_turbidity     = turb;
      adata.treated_turbidity = turb;

      // POT3 → pH (6.50–8.50 stored as 650–850)
      int ph = map(adc3, 0, 4095, 650, 850);
      adata.raw_pH     = ph;
      adata.treated_pH = ph;

      // POT4 → Chlorine dosing (0–10.00 mg/L stored as 0–1000)
      adata.chlorine_dosing = map(adc4, 0, 4095, 0, 1000);

      // POT5 → Sump level (0–100.00 % stored as 0–10000)
      adata.sump_level = map(adc5, 0, 4095, 0, 10000);

      // POT6 → Pressures (0–10.00 bar stored as 0–1000)
      int press = map(adc6, 0, 4095, 0, 1000);
      adata.dist_outlet_pressure = press;
      adata.oht1_pressure        = press;
      adata.oht2_pressure        = press;
      adata.oht3_pressure        = press;

      // POT7 → OHT Tank Levels (0–100.00 % stored as 0–10000)
      int lvl = map(adc7, 0, 4095, 0, 10000);
      adata.oht1_tank_level = lvl;
      adata.oht2_tank_level = lvl;
      adata.oht3_tank_level = lvl;

      // POT8 → OHT Inlet Flows (0–500 LPM)
      int ohtInFlow = map(adc8, 0, 4095, 0, 500);
      adata.oht1_inlet_flow = ohtInFlow;
      adata.oht2_inlet_flow = ohtInFlow;
      adata.oht3_inlet_flow = ohtInFlow;

      // POT9 → OHT Outflows + Dist Flow (0–500 LPM)
      int ohtOut = map(adc9, 0, 4095, 0, 500);
      adata.oht1_outflow = ohtOut;
      adata.oht2_outflow = ohtOut;
      adata.oht3_outflow = ohtOut;
      adata.dist_flow    = ohtOut;

      xSemaphoreGive(xMutex);
    }

    vTaskDelayUntil(&xLastWake, pdMS_TO_TICKS(100));
  }
}

// ═══════════════════════════════════════════════════════════
// TASK 2: TCP SEND TO PLC – 2 s cycle
// ═══════════════════════════════════════════════════════════
void TaskTCPSendCode(void* parameter) {
  TickType_t xLastWake = xTaskGetTickCount();

  for (;;) {
    WiFiClient client;
    if (client.connect(plc_ip, plc_port, 3000)) {
      String json = "";

      if (xSemaphoreTake(xMutex, portMAX_DELAY) == pdTRUE) {
        json  = "{\"device\":\"field1_analog\",";
        json += "\"raw_inlet_flow\":"         + String(adata.raw_inlet_flow)         + ",";
        json += "\"outlet_dist_flow\":"        + String(adata.outlet_dist_flow)       + ",";
        json += "\"raw_turbidity\":"           + String(adata.raw_turbidity)          + ",";
        json += "\"treated_turbidity\":"       + String(adata.treated_turbidity)      + ",";
        json += "\"raw_pH\":"                  + String(adata.raw_pH)                 + ",";
        json += "\"treated_pH\":"              + String(adata.treated_pH)             + ",";
        json += "\"chlorine_dosing\":"         + String(adata.chlorine_dosing)        + ",";
        json += "\"sump_level\":"              + String(adata.sump_level)             + ",";
        json += "\"dist_outlet_pressure\":"    + String(adata.dist_outlet_pressure)   + ",";
        json += "\"oht1_pressure\":"           + String(adata.oht1_pressure)          + ",";
        json += "\"oht2_pressure\":"           + String(adata.oht2_pressure)          + ",";
        json += "\"oht3_pressure\":"           + String(adata.oht3_pressure)          + ",";
        json += "\"oht1_tank_level\":"         + String(adata.oht1_tank_level)        + ",";
        json += "\"oht2_tank_level\":"         + String(adata.oht2_tank_level)        + ",";
        json += "\"oht3_tank_level\":"         + String(adata.oht3_tank_level)        + ",";
        json += "\"oht1_inlet_flow\":"         + String(adata.oht1_inlet_flow)        + ",";
        json += "\"oht2_inlet_flow\":"         + String(adata.oht2_inlet_flow)        + ",";
        json += "\"oht3_inlet_flow\":"         + String(adata.oht3_inlet_flow)        + ",";
        json += "\"oht1_outflow\":"            + String(adata.oht1_outflow)           + ",";
        json += "\"oht2_outflow\":"            + String(adata.oht2_outflow)           + ",";
        json += "\"oht3_outflow\":"            + String(adata.oht3_outflow)           + ",";
        json += "\"dist_flow\":"               + String(adata.dist_flow)              + "}";
        xSemaphoreGive(xMutex);
      }

      if (json.length() > 0) {
        client.print(json);
        client.flush();
        delay(50);
        Serial.println("[TCP] Analog data sent to PLC ✓");
      }
      client.stop();
    } else {
      Serial.println("[TCP] Cannot connect to PLC – retrying in 2s");
    }

    vTaskDelayUntil(&xLastWake, pdMS_TO_TICKS(2000));
  }
}

// ═══════════════════════════════════════════════════════════
// TASK 3: SERIAL DISPLAY – 5 s cycle
// ═══════════════════════════════════════════════════════════
void TaskDisplayCode(void* parameter) {
  TickType_t xLastWake = xTaskGetTickCount();

  for (;;) {
    if (xSemaphoreTake(xMutex, portMAX_DELAY) == pdTRUE) {
      Serial.println("\n╔══════════════════════════════════════════════════════════╗");
      Serial.println("║          FIELD DEVICE #1 – ANALOG STATUS                 ║");
      Serial.println("╠══════════════════════════════════════════════════════════╣");
      Serial.printf( "║ Raw Inlet Flow: %3d LPM  |  Outlet/Dist Flow: %3d LPM   ║\n",
                     adata.raw_inlet_flow, adata.outlet_dist_flow);
      Serial.printf( "║ Raw Turbidity: %d NTU/100  | Treated Turbidity: %d/100   ║\n",
                     adata.raw_turbidity, adata.treated_turbidity);
      Serial.printf( "║ Raw pH: %d/100            | Treated pH: %d/100           ║\n",
                     adata.raw_pH, adata.treated_pH);
      Serial.printf( "║ Chlorine Dosing: %d/100 mg/L                             ║\n",
                     adata.chlorine_dosing);
      Serial.printf( "║ Sump Level: %d%%                                          ║\n",
                     adata.sump_level / 100);
      Serial.printf( "║ Pressures (bar×100): Dist=%d OHT1=%d OHT2=%d OHT3=%d    ║\n",
                     adata.dist_outlet_pressure, adata.oht1_pressure,
                     adata.oht2_pressure, adata.oht3_pressure);
      Serial.printf( "║ Tank Levels (%%): OHT1=%d OHT2=%d OHT3=%d                ║\n",
                     adata.oht1_tank_level/100, adata.oht2_tank_level/100, adata.oht3_tank_level/100);
      Serial.printf( "║ OHT InFlow (LPM): OHT1=%d OHT2=%d OHT3=%d               ║\n",
                     adata.oht1_inlet_flow, adata.oht2_inlet_flow, adata.oht3_inlet_flow);
      Serial.printf( "║ OHT OutFlow (LPM): OHT1=%d OHT2=%d OHT3=%d Dist=%d     ║\n",
                     adata.oht1_outflow, adata.oht2_outflow, adata.oht3_outflow, adata.dist_flow);
      Serial.println("╚══════════════════════════════════════════════════════════╝\n");
      xSemaphoreGive(xMutex);
    }
    vTaskDelayUntil(&xLastWake, pdMS_TO_TICKS(5000));
  }
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));
}
