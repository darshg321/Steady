#include <Wire.h>
#include <VL53L0X.h>

// ── Pin assignments ──────────────────────────────────────────
#define MOTOR_PWM_PIN   2     // DRV8874 EN  — PWM
#define MOTOR_DIR_PIN   3     // DRV8874 PH  — direction
#define MOTOR_IOE_PIN   4     // DRV8874 IOE — enable (tied 3V3 if not used)
#define MOTOR_FLT_PIN   16    // DRV8874 FUT — fault (input, pullup)
#define MOTOR_CS_PIN    17    // DRV8874 CS  — current sense (ADC)

#define TOF1_XSHUT_PIN  14    // VL53L0X U2 XSHUT
#define TOF2_XSHUT_PIN  15    // VL53L0X U3 XSHUT

#define TOF1_ADDR       0x30  // reassigned address for U2
#define TOF2_ADDR       0x31  // reassigned address for U3

// ── Objects ──────────────────────────────────────────────────
VL53L0X tof1;
VL53L0X tof2;

// ── Control loop timer ───────────────────────────────────────
IntervalTimer controlTimer;
volatile bool runControl = false;

// ── State ────────────────────────────────────────────────────
uint16_t dist1 = 0;   // mm from tof1
uint16_t dist2 = 0;   // mm from tof2
bool faultActive = false;

// ─────────────────────────────────────────────────────────────
void initToFSensors() {
  // Disable both sensors
  pinMode(TOF1_XSHUT_PIN, OUTPUT);
  pinMode(TOF2_XSHUT_PIN, OUTPUT);
  digitalWrite(TOF1_XSHUT_PIN, LOW);
  digitalWrite(TOF2_XSHUT_PIN, LOW);
  delay(10);

  // Bring up U2, reassign address
  digitalWrite(TOF1_XSHUT_PIN, HIGH);
  delay(10);
  tof1.setAddress(TOF1_ADDR);
  if (!tof1.init()) {
    Serial.println("ERROR: tof1 init failed");
    while (1);
  }
  tof1.startContinuous();

  // Bring up U3, reassign address
  digitalWrite(TOF2_XSHUT_PIN, HIGH);
  delay(10);
  tof2.setAddress(TOF2_ADDR);
  if (!tof2.init()) {
    Serial.println("ERROR: tof2 init failed");
    while (1);
  }
  tof2.startContinuous();

  Serial.println("ToF sensors OK");
}

// ─────────────────────────────────────────────────────────────
void initMotorDriver() {
  pinMode(MOTOR_PWM_PIN, OUTPUT);
  pinMode(MOTOR_DIR_PIN, OUTPUT);
  pinMode(MOTOR_IOE_PIN, OUTPUT);
  pinMode(MOTOR_FLT_PIN, INPUT_PULLUP);
  pinMode(MOTOR_CS_PIN,  INPUT);

  // 20kHz PWM, 12-bit resolution
  analogWriteFrequency(MOTOR_PWM_PIN, 20000);
  analogWriteResolution(12);

  digitalWrite(MOTOR_IOE_PIN, HIGH);  // enable driver
  digitalWrite(MOTOR_DIR_PIN, LOW);   // forward
  analogWrite(MOTOR_PWM_PIN, 0);      // stopped

  // Fault interrupt — pin goes LOW on fault
  attachInterrupt(digitalPinToInterrupt(MOTOR_FLT_PIN), onMotorFault, FALLING);

  Serial.println("Motor driver OK");
}

// ─────────────────────────────────────────────────────────────
// Called by IntervalTimer every 500us (2kHz)
void controlLoopISR() {
  runControl = true;  // flag — do real work in loop()
}

// Fault ISR — kill motor immediately
void onMotorFault() {
  analogWrite(MOTOR_PWM_PIN, 0);
  digitalWrite(MOTOR_IOE_PIN, LOW);
  faultActive = true;
}

// ─────────────────────────────────────────────────────────────
// Set motor: speed -4095 to +4095
void setMotor(int speed) {
  if (faultActive) return;
  speed = constrain(speed, -4095, 4095);
  if (speed >= 0) {
    digitalWrite(MOTOR_DIR_PIN, LOW);
    analogWrite(MOTOR_PWM_PIN, speed);
  } else {
    digitalWrite(MOTOR_DIR_PIN, HIGH);
    analogWrite(MOTOR_PWM_PIN, -speed);
  }
}

// ─────────────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);
  delay(500);  // give Serial monitor time to connect
  Serial.println("Booting...");

  Wire.begin();
  Wire.setClock(400000);  // 400kHz I2C

  initToFSensors();
  initMotorDriver();

  // Start 2kHz control loop timer
  controlTimer.begin(controlLoopISR, 500);  // 500 microseconds

  Serial.println("Ready");
}

// ─────────────────────────────────────────────────────────────
void loop() {
  // Read ToF sensors (non-blocking, ~33ms update rate)
  // readRangeContinuousMillimeters() returns last measurement instantly
  dist1 = tof1.readRangeContinuousMillimeters();
  dist2 = tof2.readRangeContinuousMillimeters();

  if (tof1.timeoutOccurred()) Serial.println("WARN: tof1 timeout");
  if (tof2.timeoutOccurred()) Serial.println("WARN: tof2 timeout");

  // Control loop runs at 2kHz via IntervalTimer flag
  if (runControl) {
    runControl = false;

    if (faultActive) {
      Serial.println("FAULT — motor disabled. Check DRV8874.");
      delay(1000);
      return;
    }

    // ── Insert your control law here ──────────────────────
    // dist1 and dist2 are in mm from your ToF sensors
    // Call setMotor(value) with -4095 to +4095
    //
    // Example: simple open-loop test pulse
    // setMotor(1000);   // ~25% forward
    // ─────────────────────────────────────────────────────

    // Current sense (optional) — raw ADC 0–4095, convert to amps:
    // float voltage = analogRead(MOTOR_CS_PIN) * (3.3f / 4095.0f);
    // float current = voltage / (0.2f * gain);  // gain from DRV8874 datasheet
  }

  // Debug output at ~10Hz (don't spam Serial in the ISR)
  static uint32_t lastPrint = 0;
  if (millis() - lastPrint > 100) {
    lastPrint = millis();
    Serial.printf("tof1: %4u mm  tof2: %4u mm  fault: %d\n",
                  dist1, dist2, faultActive);
  }
}
