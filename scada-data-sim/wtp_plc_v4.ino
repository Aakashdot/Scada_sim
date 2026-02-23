// ═══════════════════════════════════════════════════════════
// FILE: wtp_plc_v4.ino
// VERSION: 4.0 - CORRECTED MODBUS MAP
// Upload to: ESP32 #3 (PLC / Modbus Gateway)
//
// ════════════════════════════════════════════════════════════
// COMPLETE MODBUS ADDRESS MAP
// ════════════════════════════════════════════════════════════
//
// ── INPUT REGISTERS (Read Only) – Function Code 04 ──────────
// Address  Register   Tag                    Scale
// 30001    IR[0]      raw_inlet_flow          LPM (direct)
// 30002    IR[1]      outlet_dist_flow        LPM (direct)
// 30003    IR[2]      raw_turbidity           ÷100 = NTU
// 30004    IR[3]      treated_turbidity       ÷100 = NTU
// 30005    IR[4]      raw_pH                  ÷100 = pH
// 30006    IR[5]      treated_pH              ÷100 = pH
// 30007    IR[6]      chlorine_dosing         ÷100 = mg/L
// 30008    IR[7]      sump_level              ÷100 = %
// 30009    IR[8]      dist_outlet_pressure    ÷100 = bar
// 30010    IR[9]      oht1_pressure           ÷100 = bar
// 30011    IR[10]     oht2_pressure           ÷100 = bar
// 30012    IR[11]     oht3_pressure           ÷100 = bar
// 30013    IR[12]     oht1_tank_level         ÷100 = %
// 30014    IR[13]     oht2_tank_level         ÷100 = %
// 30015    IR[14]     oht3_tank_level         ÷100 = %
// 30016    IR[15]     oht1_inlet_flow         LPM (direct)
// 30017    IR[16]     oht2_inlet_flow         LPM (direct)
// 30018    IR[17]     oht3_inlet_flow         LPM (direct)
// 30019    IR[18]     oht1_outflow            LPM (direct)
// 30020    IR[19]     oht2_outflow            LPM (direct)
// 30021    IR[20]     oht3_outflow            LPM (direct)
// 30022    IR[21]     dist_flow               LPM (direct)
//
// ── COILS (Read/Write) – Function Code 01/05 ────────────────
// Address  Coil       Tag                    Description
// 00001    Coil[0]    pump1_status           Switch feedback from field (R)
// 00002    Coil[1]    pump2_status           Switch feedback from field (R)
// 00003    Coil[2]    pump3_status           Switch feedback from field (R)
// 00004    Coil[3]    backwash_status        Switch feedback from field (R)
// 00005    Coil[4]    filter_status          Switch feedback from field (R)
// 00006    Coil[5]    pump1_cmd              SCADA writes to START/STOP (R/W)
// 00007    Coil[6]    pump2_cmd              SCADA writes to START/STOP (R/W)
// 00008    Coil[7]    pump3_cmd              SCADA writes to START/STOP (R/W)
//
// ════════════════════════════════════════════════════════════

#include <WiFi.h>
#include <WiFiClient.h>
#include <ModbusIP_ESP8266.h>

// ═══════════════════════════════════════════════════════════
// NETWORK CONFIGURATION
// ═══════════════════════════════════════════════════════════
const char* ssid     = "KMPS";
const char* password = "KMPSdi$1234";

// ► STEP 1: Upload wtp_field1_analog.ino  → note its IP → paste below
// ► STEP 2: Upload wtp_field2_digital.ino → note its IP → paste below
// ► STEP 3: Upload this PLC file last
const char* field1_ip   = "192.168.0.126";  // ← ESP32 #1 Analog device IP
const int   field1_port = 8081;
const char* field2_ip   = "192.168.0.124";  // ← ESP32 #2 Digital device IP
const int   field2_port = 8082;

// ═══════════════════════════════════════════════════════════
// MODBUS INPUT REGISTER INDICES  (address = index + 30001)
// ═══════════════════════════════════════════════════════════
#define IR_RAW_INLET_FLOW        0   // 30001
#define IR_OUTLET_DIST_FLOW      1   // 30002
#define IR_RAW_TURBIDITY         2   // 30003
#define IR_TREATED_TURBIDITY     3   // 30004
#define IR_RAW_PH                4   // 30005
#define IR_TREATED_PH            5   // 30006
#define IR_CHLORINE_DOSING       6   // 30007
#define IR_SUMP_LEVEL            7   // 30008
#define IR_DIST_OUTLET_PRESSURE  8   // 30009
#define IR_OHT1_PRESSURE         9   // 30010
#define IR_OHT2_PRESSURE         10  // 30011
#define IR_OHT3_PRESSURE         11  // 30012
#define IR_OHT1_TANK_LEVEL       12  // 30013
#define IR_OHT2_TANK_LEVEL       13  // 30014
#define IR_OHT3_TANK_LEVEL       14  // 30015
#define IR_OHT1_INLET_FLOW       15  // 30016
#define IR_OHT2_INLET_FLOW       16  // 30017
#define IR_OHT3_INLET_FLOW       17  // 30018
#define IR_OHT1_OUTFLOW          18  // 30019
#define IR_OHT2_OUTFLOW          19  // 30020
#define IR_OHT3_OUTFLOW          20  // 30021
#define IR_DIST_FLOW             21  // 30022

#define TOTAL_IR  22

// ═══════════════════════════════════════════════════════════
// MODBUS COIL INDICES  (address = index + 00001)
// ═══════════════════════════════════════════════════════════
// STATUS coils  – written by PLC from switch data (SCADA reads)
#define COIL_PUMP1_STATUS     0   // 00001  – switch feedback
#define COIL_PUMP2_STATUS     1   // 00002  – switch feedback
#define COIL_PUMP3_STATUS     2   // 00003  – switch feedback
#define COIL_BACKWASH_STATUS  3   // 00004  – switch feedback
#define COIL_FILTER_STATUS    4   // 00005  – switch feedback

// COMMAND coils – written by SCADA (PLC reads and forwards to field)
#define COIL_PUMP1_CMD        5   // 00006  – SCADA writes 1=START 0=STOP
#define COIL_PUMP2_CMD        6   // 00007  – SCADA writes 1=START 0=STOP
#define COIL_PUMP3_CMD        7   // 00008  – SCADA writes 1=START 0=STOP

#define TOTAL_COILS  8

// ═══════════════════════════════════════════════════════════
// WTP DATA STRUCTURE
// ═══════════════════════════════════════════════════════════
struct WTPData {
  // Analog – from Field Device #1
  int raw_inlet_flow;
  int outlet_dist_flow;
  int raw_turbidity;
  int treated_turbidity;
  int raw_pH;
  int treated_pH;
  int chlorine_dosing;
  int sump_level;
  int dist_outlet_pressure;
  int oht1_pressure;
  int oht2_pressure;
  int oht3_pressure;
  int oht1_tank_level;
  int oht2_tank_level;
  int oht3_tank_level;
  int oht1_inlet_flow;
  int oht2_inlet_flow;
  int oht3_inlet_flow;
  int oht1_outflow;
  int oht2_outflow;
  int oht3_outflow;
  int dist_flow;
  unsigned long field1_last_update;

  // Digital – from Field Device #2
  int pump1_status;
  int pump2_status;
  int pump3_status;
  int backwash_status;
  int filter_status;
  unsigned long field2_last_update;
} wtp;

ModbusIP       mb;
WiFiServer     deviceServer(8080);
SemaphoreHandle_t xMutex;

TaskHandle_t TaskTCPServer;
TaskHandle_t TaskModbusTCP;
TaskHandle_t TaskCommandHandler;
TaskHandle_t TaskStatusDisplay;

#define LED_STATUS 2
#define LED_MODBUS 4

// ═══════════════════════════════════════════════════════════
// SETUP
// ═══════════════════════════════════════════════════════════
void setup() {
  Serial.begin(115200);
  delay(200);

  Serial.println("\n╔══════════════════════════════════════════════════════════╗");
  Serial.println("║         WTP PLC  v4.0 – CORRECTED MODBUS MAP            ║");
  Serial.println("║   22 Input Registers (Analog) + 8 Coils (Digital)       ║");
  Serial.println("╚══════════════════════════════════════════════════════════╝\n");

  pinMode(LED_STATUS, OUTPUT); digitalWrite(LED_STATUS, LOW);
  pinMode(LED_MODBUS, OUTPUT); digitalWrite(LED_MODBUS, LOW);

  // WiFi
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.print("[WiFi] Connecting");
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println("\n[WiFi] Connected!");
  Serial.println("\n════════════════════════════════════════════════════════════");
  Serial.println("  PLC IP (Modbus TCP) : " + WiFi.localIP().toString() + ":502");
  Serial.println("  Field Device #1 IP  : " + String(field1_ip));
  Serial.println("  Field Device #2 IP  : " + String(field2_ip));
  Serial.println("════════════════════════════════════════════════════════════");
  Serial.println("\n  MODBUS INPUT REGISTERS (FC04):");
  Serial.println("  30001=RawInletFlow  30002=OutletDistFlow");
  Serial.println("  30003=RawTurb       30004=TreatedTurb");
  Serial.println("  30005=RawPH         30006=TreatedPH");
  Serial.println("  30007=Chlorine      30008=SumpLevel");
  Serial.println("  30009=DistPress     30010=OHT1Press  30011=OHT2Press  30012=OHT3Press");
  Serial.println("  30013=OHT1Level     30014=OHT2Level  30015=OHT3Level");
  Serial.println("  30016=OHT1InFlow    30017=OHT2InFlow 30018=OHT3InFlow");
  Serial.println("  30019=OHT1OutFlow   30020=OHT2OutFlow 30021=OHT3OutFlow");
  Serial.println("  30022=DistFlow");
  Serial.println("\n  MODBUS COILS (FC01 read / FC05 write):");
  Serial.println("  00001=Pump1Status(R)  00002=Pump2Status(R)  00003=Pump3Status(R)");
  Serial.println("  00004=BackwashStatus(R)  00005=FilterStatus(R)");
  Serial.println("  00006=Pump1CMD(R/W)   00007=Pump2CMD(R/W)   00008=Pump3CMD(R/W)");
  Serial.println("════════════════════════════════════════════════════════════\n");

  // Start TCP server for field devices
  deviceServer.begin();
  Serial.println("[TCP] Device server started (port 8080)");

  // Start Modbus TCP server
  mb.server();
  Serial.println("[Modbus] TCP server started (port 502)");

  // Register all Modbus addresses
  for (int i = 0; i < TOTAL_IR;    i++) mb.addIreg(i, 0);
  for (int i = 0; i < TOTAL_COILS; i++) mb.addCoil(i, false);
  Serial.println("[Modbus] " + String(TOTAL_IR) + " Input Registers + " + String(TOTAL_COILS) + " Coils registered");

  memset(&wtp, 0, sizeof(wtp));
  xMutex = xSemaphoreCreateMutex();

  xTaskCreatePinnedToCore(TaskTCPServerCode,      "TCPServer",  8192, NULL, 3, &TaskTCPServer,      1);
  xTaskCreatePinnedToCore(TaskModbusTCPCode,      "ModbusTCP",  4096, NULL, 3, &TaskModbusTCP,      1);
  xTaskCreatePinnedToCore(TaskCommandHandlerCode, "CmdHandler", 4096, NULL, 2, &TaskCommandHandler, 0);
  xTaskCreatePinnedToCore(TaskStatusDisplayCode,  "StatusDisp", 4096, NULL, 0, &TaskStatusDisplay,  0);

  Serial.println("\n╔══════════════════════════════════════════════════════════╗");
  Serial.println("║             ✓ PLC READY – WAITING FOR DATA ✓             ║");
  Serial.println("╚══════════════════════════════════════════════════════════╝\n");

  for (int i = 0; i < 5; i++) {
    digitalWrite(LED_STATUS, HIGH); delay(150);
    digitalWrite(LED_STATUS, LOW);  delay(150);
  }
}

// ═══════════════════════════════════════════════════════════
// HELPER: Extract integer from JSON string
// ═══════════════════════════════════════════════════════════
int extractInt(const String& json, const String& key) {
  String searchKey = "\"" + key + "\":";
  int keyPos = json.indexOf(searchKey);
  if (keyPos < 0) return 0;

  int vs = keyPos + searchKey.length();
  while (vs < (int)json.length() && json.charAt(vs) == ' ') vs++;

  int ve = vs;
  while (ve < (int)json.length()) {
    char c = json.charAt(ve);
    if (c == ',' || c == '}' || c == ' ' || c == '\n' || c == '\r') break;
    ve++;
  }
  return json.substring(vs, ve).toInt();
}

// ═══════════════════════════════════════════════════════════
// TASK 1: TCP SERVER – receives JSON from both field devices
// ═══════════════════════════════════════════════════════════
void TaskTCPServerCode(void* parameter) {
  for (;;) {
    WiFiClient client = deviceServer.available();

    if (client) {
      digitalWrite(LED_STATUS, HIGH);
      String message = "";
      unsigned long t0 = millis();

      while (client.connected() && (millis() - t0 < 1500)) {
        while (client.available()) {
          message += (char)client.read();
          t0 = millis();
        }
        if (message.endsWith("}")) break;
        vTaskDelay(pdMS_TO_TICKS(5));
      }
      client.stop();
      digitalWrite(LED_STATUS, LOW);

      if (message.length() > 10) {
        parseFieldDeviceData(message);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ─── Parse JSON and store into wtp struct ───────────────────
void parseFieldDeviceData(const String& json) {
  if (xSemaphoreTake(xMutex, portMAX_DELAY) != pdTRUE) return;

  if (json.indexOf("\"field1_analog\"") >= 0) {
    // ── Analog data ───────────────────────────────────────
    wtp.raw_inlet_flow       = extractInt(json, "raw_inlet_flow");
    wtp.outlet_dist_flow     = extractInt(json, "outlet_dist_flow");
    wtp.raw_turbidity        = extractInt(json, "raw_turbidity");
    wtp.treated_turbidity    = extractInt(json, "treated_turbidity");
    wtp.raw_pH               = extractInt(json, "raw_pH");
    wtp.treated_pH           = extractInt(json, "treated_pH");
    wtp.chlorine_dosing      = extractInt(json, "chlorine_dosing");
    wtp.sump_level           = extractInt(json, "sump_level");
    wtp.dist_outlet_pressure = extractInt(json, "dist_outlet_pressure");
    wtp.oht1_pressure        = extractInt(json, "oht1_pressure");
    wtp.oht2_pressure        = extractInt(json, "oht2_pressure");
    wtp.oht3_pressure        = extractInt(json, "oht3_pressure");
    wtp.oht1_tank_level      = extractInt(json, "oht1_tank_level");
    wtp.oht2_tank_level      = extractInt(json, "oht2_tank_level");
    wtp.oht3_tank_level      = extractInt(json, "oht3_tank_level");
    wtp.oht1_inlet_flow      = extractInt(json, "oht1_inlet_flow");
    wtp.oht2_inlet_flow      = extractInt(json, "oht2_inlet_flow");
    wtp.oht3_inlet_flow      = extractInt(json, "oht3_inlet_flow");
    wtp.oht1_outflow         = extractInt(json, "oht1_outflow");
    wtp.oht2_outflow         = extractInt(json, "oht2_outflow");
    wtp.oht3_outflow         = extractInt(json, "oht3_outflow");
    wtp.dist_flow            = extractInt(json, "dist_flow");
    wtp.field1_last_update   = millis();
    Serial.println("[RX] Analog data received from Field #1 ✓");

  } else if (json.indexOf("\"field2_digital\"") >= 0) {
    // ── Digital data ──────────────────────────────────────
    wtp.pump1_status        = extractInt(json, "pump1_status");
    wtp.pump2_status        = extractInt(json, "pump2_status");
    wtp.pump3_status        = extractInt(json, "pump3_status");
    wtp.backwash_status     = extractInt(json, "backwash_status");
    wtp.filter_status       = extractInt(json, "filter_status");
    wtp.field2_last_update  = millis();
    Serial.printf("[RX] Digital data received – P1:%d P2:%d P3:%d BW:%d FT:%d ✓\n",
                  wtp.pump1_status, wtp.pump2_status, wtp.pump3_status,
                  wtp.backwash_status, wtp.filter_status);
  }

  xSemaphoreGive(xMutex);
}

// ═══════════════════════════════════════════════════════════
// TASK 2: MODBUS TCP – 10 ms cycle
// Updates all registers and coils from wtp struct
// ═══════════════════════════════════════════════════════════
void TaskModbusTCPCode(void* parameter) {
  TickType_t xLastWake = xTaskGetTickCount();
  int blinkCnt = 0;

  for (;;) {
    mb.task();
    updateModbusRegisters();

    if (++blinkCnt > 50) {
      digitalWrite(LED_MODBUS, !digitalRead(LED_MODBUS));
      blinkCnt = 0;
    }
    vTaskDelayUntil(&xLastWake, pdMS_TO_TICKS(10));
  }
}

void updateModbusRegisters() {
  if (xSemaphoreTake(xMutex, pdMS_TO_TICKS(10)) != pdTRUE) return;

  // ── Input Registers – Analog values ───────────────────────
  mb.Ireg(IR_RAW_INLET_FLOW,       (uint16_t)wtp.raw_inlet_flow);
  mb.Ireg(IR_OUTLET_DIST_FLOW,     (uint16_t)wtp.outlet_dist_flow);
  mb.Ireg(IR_RAW_TURBIDITY,        (uint16_t)wtp.raw_turbidity);
  mb.Ireg(IR_TREATED_TURBIDITY,    (uint16_t)wtp.treated_turbidity);
  mb.Ireg(IR_RAW_PH,               (uint16_t)wtp.raw_pH);
  mb.Ireg(IR_TREATED_PH,           (uint16_t)wtp.treated_pH);
  mb.Ireg(IR_CHLORINE_DOSING,      (uint16_t)wtp.chlorine_dosing);
  mb.Ireg(IR_SUMP_LEVEL,           (uint16_t)wtp.sump_level);
  mb.Ireg(IR_DIST_OUTLET_PRESSURE, (uint16_t)wtp.dist_outlet_pressure);
  mb.Ireg(IR_OHT1_PRESSURE,        (uint16_t)wtp.oht1_pressure);
  mb.Ireg(IR_OHT2_PRESSURE,        (uint16_t)wtp.oht2_pressure);
  mb.Ireg(IR_OHT3_PRESSURE,        (uint16_t)wtp.oht3_pressure);
  mb.Ireg(IR_OHT1_TANK_LEVEL,      (uint16_t)wtp.oht1_tank_level);
  mb.Ireg(IR_OHT2_TANK_LEVEL,      (uint16_t)wtp.oht2_tank_level);
  mb.Ireg(IR_OHT3_TANK_LEVEL,      (uint16_t)wtp.oht3_tank_level);
  mb.Ireg(IR_OHT1_INLET_FLOW,      (uint16_t)wtp.oht1_inlet_flow);
  mb.Ireg(IR_OHT2_INLET_FLOW,      (uint16_t)wtp.oht2_inlet_flow);
  mb.Ireg(IR_OHT3_INLET_FLOW,      (uint16_t)wtp.oht3_inlet_flow);
  mb.Ireg(IR_OHT1_OUTFLOW,         (uint16_t)wtp.oht1_outflow);
  mb.Ireg(IR_OHT2_OUTFLOW,         (uint16_t)wtp.oht2_outflow);
  mb.Ireg(IR_OHT3_OUTFLOW,         (uint16_t)wtp.oht3_outflow);
  mb.Ireg(IR_DIST_FLOW,            (uint16_t)wtp.dist_flow);

  // ── Status Coils – Digital switch feedback (PLC writes, SCADA reads) ──
  mb.Coil(COIL_PUMP1_STATUS,    wtp.pump1_status    == 1);
  mb.Coil(COIL_PUMP2_STATUS,    wtp.pump2_status    == 1);
  mb.Coil(COIL_PUMP3_STATUS,    wtp.pump3_status    == 1);
  mb.Coil(COIL_BACKWASH_STATUS, wtp.backwash_status == 1);
  mb.Coil(COIL_FILTER_STATUS,   wtp.filter_status   == 1);

  // NOTE: COIL_PUMP1_CMD / PUMP2_CMD / PUMP3_CMD (00006–00008)
  // are written by SCADA and read by TaskCommandHandler below.
  // We do NOT overwrite them here so SCADA commands are preserved.

  xSemaphoreGive(xMutex);
}

// ═══════════════════════════════════════════════════════════
// TASK 3: COMMAND HANDLER
// Reads SCADA pump command coils → sends to Field Device #2
// ═══════════════════════════════════════════════════════════
void TaskCommandHandlerCode(void* parameter) {
  TickType_t xLastWake = xTaskGetTickCount();
  bool last_p1 = false, last_p2 = false, last_p3 = false;

  for (;;) {
    bool p1 = mb.Coil(COIL_PUMP1_CMD);
    bool p2 = mb.Coil(COIL_PUMP2_CMD);
    bool p3 = mb.Coil(COIL_PUMP3_CMD);

    // Only send when something changed
    if (p1 != last_p1 || p2 != last_p2 || p3 != last_p3) {
      sendPumpCommandsToField2(p1, p2, p3);
      last_p1 = p1;
      last_p2 = p2;
      last_p3 = p3;
    }
    vTaskDelayUntil(&xLastWake, pdMS_TO_TICKS(50));
  }
}

void sendPumpCommandsToField2(bool p1, bool p2, bool p3) {
  WiFiClient client;
  if (client.connect(field2_ip, field2_port, 1000)) {
    String cmd  = "{";
    cmd += "\"pump1\":" + String(p1 ? 1 : 0) + ",";
    cmd += "\"pump2\":" + String(p2 ? 1 : 0) + ",";
    cmd += "\"pump3\":" + String(p3 ? 1 : 0);
    cmd += "}";
    client.print(cmd);
    client.flush();
    client.stop();
    Serial.printf("[CMD] → Field#2 LEDs: P1=%s P2=%s P3=%s\n",
                  p1 ? "ON" : "OFF", p2 ? "ON" : "OFF", p3 ? "ON" : "OFF");
  } else {
    Serial.println("[CMD] ✗ Cannot reach Field Device #2");
  }
}

// ═══════════════════════════════════════════════════════════
// TASK 4: STATUS DISPLAY – 5 s cycle
// ═══════════════════════════════════════════════════════════
void TaskStatusDisplayCode(void* parameter) {
  TickType_t xLastWake = xTaskGetTickCount();

  for (;;) {
    if (xSemaphoreTake(xMutex, portMAX_DELAY) == pdTRUE) {
      unsigned long age1 = (millis() - wtp.field1_last_update) / 1000;
      unsigned long age2 = (millis() - wtp.field2_last_update) / 1000;

      Serial.println("\n╔═══════════════════════════════════════════════════════════════╗");
      Serial.println("║           WTP PLC v4.0 – FULL MODBUS STATUS                  ║");
      Serial.println("╠═══════════════════════════════════════════════════════════════╣");
      Serial.println("║  INPUT REGISTERS (30001–30022) – Analog                      ║");
      Serial.println("╠═══════════════════════════════════════════════════════════════╣");
      Serial.printf( "║  Field#1 last rx: %lu s ago  %s                             ║\n",
                     age1, age1 > 10 ? "⚠ TIMEOUT" : "✓ OK   ");
      Serial.printf( "║  30001 Raw Inlet Flow    : %4d LPM                           ║\n", wtp.raw_inlet_flow);
      Serial.printf( "║  30002 Outlet/Dist Flow  : %4d LPM                           ║\n", wtp.outlet_dist_flow);
      Serial.printf( "║  30003 Raw Turbidity     : %4d  (÷100=NTU)                   ║\n", wtp.raw_turbidity);
      Serial.printf( "║  30004 Treated Turbidity : %4d  (÷100=NTU)                   ║\n", wtp.treated_turbidity);
      Serial.printf( "║  30005 Raw pH            : %4d  (÷100=pH)                    ║\n", wtp.raw_pH);
      Serial.printf( "║  30006 Treated pH        : %4d  (÷100=pH)                    ║\n", wtp.treated_pH);
      Serial.printf( "║  30007 Chlorine Dosing   : %4d  (÷100=mg/L)                  ║\n", wtp.chlorine_dosing);
      Serial.printf( "║  30008 Sump Level        : %4d  (÷100=%%)                    ║\n", wtp.sump_level);
      Serial.printf( "║  30009 Dist Out Pressure : %4d  (÷100=bar)                   ║\n", wtp.dist_outlet_pressure);
      Serial.printf( "║  30010 OHT1 Pressure     : %4d  (÷100=bar)                   ║\n", wtp.oht1_pressure);
      Serial.printf( "║  30011 OHT2 Pressure     : %4d  (÷100=bar)                   ║\n", wtp.oht2_pressure);
      Serial.printf( "║  30012 OHT3 Pressure     : %4d  (÷100=bar)                   ║\n", wtp.oht3_pressure);
      Serial.printf( "║  30013 OHT1 Tank Level   : %4d  (÷100=%%)                    ║\n", wtp.oht1_tank_level);
      Serial.printf( "║  30014 OHT2 Tank Level   : %4d  (÷100=%%)                    ║\n", wtp.oht2_tank_level);
      Serial.printf( "║  30015 OHT3 Tank Level   : %4d  (÷100=%%)                    ║\n", wtp.oht3_tank_level);
      Serial.printf( "║  30016 OHT1 Inlet Flow   : %4d LPM                           ║\n", wtp.oht1_inlet_flow);
      Serial.printf( "║  30017 OHT2 Inlet Flow   : %4d LPM                           ║\n", wtp.oht2_inlet_flow);
      Serial.printf( "║  30018 OHT3 Inlet Flow   : %4d LPM                           ║\n", wtp.oht3_inlet_flow);
      Serial.printf( "║  30019 OHT1 Outflow      : %4d LPM                           ║\n", wtp.oht1_outflow);
      Serial.printf( "║  30020 OHT2 Outflow      : %4d LPM                           ║\n", wtp.oht2_outflow);
      Serial.printf( "║  30021 OHT3 Outflow      : %4d LPM                           ║\n", wtp.oht3_outflow);
      Serial.printf( "║  30022 Dist Flow         : %4d LPM                           ║\n", wtp.dist_flow);
      Serial.println("╠═══════════════════════════════════════════════════════════════╣");
      Serial.println("║  COILS (00001–00008) – Digital                                ║");
      Serial.println("╠═══════════════════════════════════════════════════════════════╣");
      Serial.printf( "║  Field#2 last rx: %lu s ago  %s                             ║\n",
                     age2, age2 > 10 ? "⚠ TIMEOUT" : "✓ OK   ");
      Serial.printf( "║  00001 Pump1 Status  (R)  : %s                               ║\n", wtp.pump1_status    ? "ON " : "OFF");
      Serial.printf( "║  00002 Pump2 Status  (R)  : %s                               ║\n", wtp.pump2_status    ? "ON " : "OFF");
      Serial.printf( "║  00003 Pump3 Status  (R)  : %s                               ║\n", wtp.pump3_status    ? "ON " : "OFF");
      Serial.printf( "║  00004 Backwash Status(R) : %s                               ║\n", wtp.backwash_status ? "ON " : "OFF");
      Serial.printf( "║  00005 Filter Status (R)  : %s                               ║\n", wtp.filter_status   ? "ON " : "OFF");
      Serial.printf( "║  00006 Pump1 CMD   (R/W)  : %s  ← SCADA writes here         ║\n", mb.Coil(COIL_PUMP1_CMD) ? "ON " : "OFF");
      Serial.printf( "║  00007 Pump2 CMD   (R/W)  : %s  ← SCADA writes here         ║\n", mb.Coil(COIL_PUMP2_CMD) ? "ON " : "OFF");
      Serial.printf( "║  00008 Pump3 CMD   (R/W)  : %s  ← SCADA writes here         ║\n", mb.Coil(COIL_PUMP3_CMD) ? "ON " : "OFF");
      Serial.println("╚═══════════════════════════════════════════════════════════════╝\n");

      xSemaphoreGive(xMutex);
    }
    vTaskDelayUntil(&xLastWake, pdMS_TO_TICKS(5000));
  }
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));
}
