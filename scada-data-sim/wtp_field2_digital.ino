// ═══════════════════════════════════════════════════════════
// FILE: wtp_field2_digital.ino
// VERSION: 3.0 - COMPLETE DIGITAL FIELD DEVICE
// Upload to: ESP32 #2 (Digital Switches)
//
// DIGITAL DATA - 5 ROCKER SWITCHES:
//   SW1 (GPIO19): Pump-1 Status
//   SW2 (GPIO18): Pump-2 Status
//   SW3 (GPIO5 ): Pump-3 Status
//   SW4 (GPIO16): Backwash Status
//   SW5 (GPIO17): Filter Status
//
// ALSO RECEIVES pump commands from PLC and shows on LEDs:
//   LED_PUMP1 (GPIO14)
//   LED_PUMP2 (GPIO12)
//   LED_PUMP3 (GPIO13)
// ═══════════════════════════════════════════════════════════

#include <WiFi.h>

// ═══════════════════════════════════════════════════════════
// NETWORK CONFIGURATION
// ═══════════════════════════════════════════════════════════
const char* ssid     = "KMPS";
const char* password = "KMPSdi$1234";
const char* plc_ip   = "192.168.0.125";   // ← UPDATE to ESP32 PLC IP
const int   plc_port = 8080;
const int   listen_port = 8082;           // Port for incoming PLC commands

// ═══════════════════════════════════════════════════════════
// PIN ASSIGNMENTS
// ═══════════════════════════════════════════════════════════

// ROCKER SWITCHES – Use INPUT_PULLDOWN (switch connects pin to 3.3V when ON)
// If your switches are wired to GND instead, change to INPUT_PULLUP and invert the read.
#define SW_PUMP1     19   // Pump-1 status rocker switch
#define SW_PUMP2     18   // Pump-2 status rocker switch
#define SW_PUMP3     23   // Pump-3 status rocker switch
#define SW_BACKWASH  21   // Backwash status rocker switch
#define SW_FILTER    22   // Filter status rocker switch

// COMMAND LEDs (from PLC via Modbus coils)
#define LED_PUMP1    14
#define LED_PUMP2    12
#define LED_PUMP3    13

// ═══════════════════════════════════════════════════════════
// DATA STRUCTURE
// ═══════════════════════════════════════════════════════════
struct DigitalData {
  // Switch states (read from physical switches)
  volatile int pump1_status;      // 0=OFF, 1=ON
  volatile int pump2_status;
  volatile int pump3_status;
  volatile int backwash_status;   // 0=NORMAL, 1=BACKWASH
  volatile int filter_status;     // 0=OFF, 1=ON

  // Pump commands (received from PLC)
  volatile int pump1_command;     // 0=STOP, 1=START
  volatile int pump2_command;
  volatile int pump3_command;
} ddata;

SemaphoreHandle_t  xMutex;
TaskHandle_t       TaskDigitalRead;
TaskHandle_t       TaskTCPSend;
TaskHandle_t       TaskCommandReceive;
TaskHandle_t       TaskLEDOutput;
TaskHandle_t       TaskDisplay;

WiFiServer commandServer(listen_port);

// ═══════════════════════════════════════════════════════════
// SETUP
// ═══════════════════════════════════════════════════════════
void setup() {
  Serial.begin(115200);
  delay(200);

  Serial.println("\n╔══════════════════════════════════════════════════════════╗");
  Serial.println("║   FIELD DEVICE #2 – DIGITAL SWITCHES  v3.0              ║");
  Serial.println("║   5 Rocker Switches (Pump1/2/3, Backwash, Filter)        ║");
  Serial.println("╚══════════════════════════════════════════════════════════╝\n");

  // ── Configure switch pins ──────────────────────────────────
  // Rocker switches wired: one terminal → GPIO, other → 3.3 V
  // Use INPUT_PULLDOWN so the pin reads LOW when switch is OFF,
  // HIGH (3.3 V) when switch is ON.
  //
  // ⚠ If your rockers connect to GND when ON, change to
  //   INPUT_PULLUP and flip the read: status = !digitalRead(pin)
  pinMode(SW_PUMP1,    INPUT_PULLDOWN);
  pinMode(SW_PUMP2,    INPUT_PULLDOWN);
  pinMode(SW_PUMP3,    INPUT_PULLDOWN);
  pinMode(SW_BACKWASH, INPUT_PULLDOWN);
  pinMode(SW_FILTER,   INPUT_PULLDOWN);

  // ── Configure LED pins ────────────────────────────────────
  pinMode(LED_PUMP1, OUTPUT); digitalWrite(LED_PUMP1, LOW);
  pinMode(LED_PUMP2, OUTPUT); digitalWrite(LED_PUMP2, LOW);
  pinMode(LED_PUMP3, OUTPUT); digitalWrite(LED_PUMP3, LOW);

  Serial.println("[GPIO] All pins configured");

  // ── WiFi ──────────────────────────────────────────────────
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.print("[WiFi] Connecting");
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println("\n[WiFi] Connected! IP: " + WiFi.localIP().toString());

  // ── Command server ────────────────────────────────────────
  commandServer.begin();
  Serial.println("[Server] Command server listening on port " + String(listen_port));

  // ── Mutex ─────────────────────────────────────────────────
  xMutex = xSemaphoreCreateMutex();

  // ── Initialise data ───────────────────────────────────────
  memset(&ddata, 0, sizeof(ddata));

  // ── Create FreeRTOS tasks ─────────────────────────────────
  xTaskCreatePinnedToCore(TaskDigitalReadCode,    "DigRead",  4096, NULL, 3, &TaskDigitalRead,    0);
  xTaskCreatePinnedToCore(TaskCommandReceiveCode, "CmdRecv",  8192, NULL, 3, &TaskCommandReceive, 1);
  xTaskCreatePinnedToCore(TaskLEDOutputCode,      "LEDOut",   4096, NULL, 3, &TaskLEDOutput,      1);
  xTaskCreatePinnedToCore(TaskTCPSendCode,        "TCPSend",  8192, NULL, 2, &TaskTCPSend,        1);
  xTaskCreatePinnedToCore(TaskDisplayCode,        "Display",  4096, NULL, 0, &TaskDisplay,        0);

  Serial.println("\n╔══════════════════════════════════════════════════════════╗");
  Serial.println("║              ✓ FIELD DEVICE #2 READY ✓                   ║");
  Serial.println("╚══════════════════════════════════════════════════════════╝\n");
}

// ═══════════════════════════════════════════════════════════
// TASK 1: READ DIGITAL SWITCHES – 50 ms cycle
// Uses debounce: reads pin 5 times over 50 ms, requires 4/5
// ═══════════════════════════════════════════════════════════
int debounceRead(int pin) {
  int count = 0;
  for (int i = 0; i < 5; i++) {
    if (digitalRead(pin) == HIGH) count++;
    delay(8);
  }
  return (count >= 4) ? 1 : 0;   // confident HIGH → 1, else 0
}

void TaskDigitalReadCode(void* parameter) {
  TickType_t xLastWake = xTaskGetTickCount();

  for (;;) {
    // Read all 5 switches with debounce
    int p1 = debounceRead(SW_PUMP1);
    int p2 = debounceRead(SW_PUMP2);
    int p3 = debounceRead(SW_PUMP3);
    int bw = debounceRead(SW_BACKWASH);
    int ft = debounceRead(SW_FILTER);

    if (xSemaphoreTake(xMutex, portMAX_DELAY) == pdTRUE) {
      ddata.pump1_status    = p1;
      ddata.pump2_status    = p2;
      ddata.pump3_status    = p3;
      ddata.backwash_status = bw;
      ddata.filter_status   = ft;
      xSemaphoreGive(xMutex);
    }

    vTaskDelayUntil(&xLastWake, pdMS_TO_TICKS(50));
  }
}

// ═══════════════════════════════════════════════════════════
// TASK 2: RECEIVE PUMP COMMANDS FROM PLC
// PLC sends JSON like: {"pump1":1,"pump2":0,"pump3":1}
// ═══════════════════════════════════════════════════════════
void TaskCommandReceiveCode(void* parameter) {
  for (;;) {
    WiFiClient client = commandServer.available();

    if (client) {
      Serial.println("[CMD] Incoming command from PLC...");
      String cmd = "";
      unsigned long startTime = millis();

      // Read until '}' or 1 second timeout
      while (client.connected() && (millis() - startTime < 1000)) {
        while (client.available()) {
          char c = client.read();
          cmd += c;
          startTime = millis();
        }
        if (cmd.endsWith("}")) break;
        vTaskDelay(pdMS_TO_TICKS(5));
      }
      client.stop();

      if (cmd.length() > 5) {
        Serial.println("[CMD] Received: " + cmd);

        if (xSemaphoreTake(xMutex, portMAX_DELAY) == pdTRUE) {
          // Parse pump1
          int idx = cmd.indexOf("\"pump1\":");
          if (idx >= 0) ddata.pump1_command = (cmd.charAt(idx + 8) == '1') ? 1 : 0;

          idx = cmd.indexOf("\"pump2\":");
          if (idx >= 0) ddata.pump2_command = (cmd.charAt(idx + 8) == '1') ? 1 : 0;

          idx = cmd.indexOf("\"pump3\":");
          if (idx >= 0) ddata.pump3_command = (cmd.charAt(idx + 8) == '1') ? 1 : 0;

          xSemaphoreGive(xMutex);

          Serial.printf("[CMD] Commands applied → P1:%d P2:%d P3:%d\n",
                        ddata.pump1_command, ddata.pump2_command, ddata.pump3_command);
        }
      }
    }

    vTaskDelay(pdMS_TO_TICKS(20));  // poll every 20 ms
  }
}

// ═══════════════════════════════════════════════════════════
// TASK 3: LED OUTPUT – 20 ms cycle
// ═══════════════════════════════════════════════════════════
void TaskLEDOutputCode(void* parameter) {
  TickType_t xLastWake = xTaskGetTickCount();

  for (;;) {
    int c1, c2, c3;

    if (xSemaphoreTake(xMutex, portMAX_DELAY) == pdTRUE) {
      c1 = ddata.pump1_command;
      c2 = ddata.pump2_command;
      c3 = ddata.pump3_command;
      xSemaphoreGive(xMutex);
    }

    digitalWrite(LED_PUMP1, c1 ? HIGH : LOW);
    digitalWrite(LED_PUMP2, c2 ? HIGH : LOW);
    digitalWrite(LED_PUMP3, c3 ? HIGH : LOW);

    vTaskDelayUntil(&xLastWake, pdMS_TO_TICKS(20));
  }
}

// ═══════════════════════════════════════════════════════════
// TASK 4: SEND DATA TO PLC – 2 s cycle
// ═══════════════════════════════════════════════════════════
void TaskTCPSendCode(void* parameter) {
  TickType_t xLastWake = xTaskGetTickCount();

  for (;;) {
    WiFiClient client;
    if (client.connect(plc_ip, plc_port, 3000)) {
      String json = "";

      if (xSemaphoreTake(xMutex, portMAX_DELAY) == pdTRUE) {
        json  = "{\"device\":\"field2_digital\",";
        json += "\"pump1_status\":"    + String(ddata.pump1_status)    + ",";
        json += "\"pump2_status\":"    + String(ddata.pump2_status)    + ",";
        json += "\"pump3_status\":"    + String(ddata.pump3_status)    + ",";
        json += "\"backwash_status\":" + String(ddata.backwash_status) + ",";
        json += "\"filter_status\":"   + String(ddata.filter_status)   + "}";
        xSemaphoreGive(xMutex);
      }

      if (json.length() > 0) {
        client.print(json);
        client.flush();
        delay(50);
        Serial.println("[TCP] Digital data sent to PLC ✓");
      }
      client.stop();
    } else {
      Serial.println("[TCP] Cannot reach PLC – will retry");
    }

    vTaskDelayUntil(&xLastWake, pdMS_TO_TICKS(2000));
  }
}

// ═══════════════════════════════════════════════════════════
// TASK 5: SERIAL DISPLAY – 5 s cycle
// ═══════════════════════════════════════════════════════════
void TaskDisplayCode(void* parameter) {
  TickType_t xLastWake = xTaskGetTickCount();

  for (;;) {
    if (xSemaphoreTake(xMutex, portMAX_DELAY) == pdTRUE) {
      Serial.println("\n╔══════════════════════════════════════════════════════════╗");
      Serial.println("║          FIELD DEVICE #2 – DIGITAL STATUS                ║");
      Serial.println("╠══════════════════════════════════════════════════════════╣");
      Serial.printf( "║  SWITCH STATUS (from physical rocker switches)           ║\n");
      Serial.printf( "║  Pump-1:   %-4s | Pump-2:   %-4s | Pump-3:   %-4s       ║\n",
                     ddata.pump1_status ? "ON" : "OFF",
                     ddata.pump2_status ? "ON" : "OFF",
                     ddata.pump3_status ? "ON" : "OFF");
      Serial.printf( "║  Backwash: %-4s | Filter:   %-4s                        ║\n",
                     ddata.backwash_status ? "ON" : "OFF",
                     ddata.filter_status   ? "ON" : "OFF");
      Serial.println("╠══════════════════════════════════════════════════════════╣");
      Serial.printf( "║  PLC PUMP COMMANDS (drives LEDs)                         ║\n");
      Serial.printf( "║  Cmd P1:   %-5s | Cmd P2:   %-5s | Cmd P3:   %-5s     ║\n",
                     ddata.pump1_command ? "START" : "STOP",
                     ddata.pump2_command ? "START" : "STOP",
                     ddata.pump3_command ? "START" : "STOP");
      Serial.println("╚══════════════════════════════════════════════════════════╝\n");
      xSemaphoreGive(xMutex);
    }
    vTaskDelayUntil(&xLastWake, pdMS_TO_TICKS(5000));
  }
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));
}
