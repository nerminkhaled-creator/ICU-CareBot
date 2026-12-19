#include <Servo.h>

// Line Tracking Sensors
const int IR_LEFT = 2;
const int IR_CENTER = 3;
const int IR_RIGHT = 4;

// Motor Driver L298N
const int ENA = 5;
const int ENB = 6;
const int IN1 = 7;
const int IN2 = 8;
const int IN3 = 12;
const int IN4 = 13;

// Ultrasonic
const int TRIG_PIN = 9;
const int ECHO_PIN = 10;

// Servo
const int SERVO_PIN = 11;

// NEW: Start / Stop Button
const int BUTTON_PIN = A0;

const int MOTOR_SPEED = 140;
const int TURN_SPEED = 120;
const int OBSTACLE_DIST_CM = 20;
const int BLACK_LINE_STATE = 1;

const int SERVO_CLOSED_ANGLE = 0;
const int SERVO_OPEN_ANGLE = 90;

// ADDED: Servo scan angles (adjust if needed for your mounting)
const int SCAN_CENTER_ANGLE = 90;
const int SCAN_RIGHT_ANGLE = 30;
const int SCAN_LEFT_ANGLE = 150;
const int SCAN_MOVE_DELAY = 350;

// ADDED: Pivot turn speed and duration to clear obstacle
const int PIVOT_SPEED = 140;
const int PIVOT_TURN_DELAY = 550;
const int CLEAR_FORWARD_DELAY = 450;

Servo gateServo;

bool isGateOpen = false;
bool robotRunning = false;

// Button debounce variables
bool lastButtonReading = HIGH;
bool stableButtonState = HIGH;
unsigned long lastDebounceTime = 0;
const unsigned long debounceDelay = 50;

// Read distance
long getDistanceCM() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);

  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);

  digitalWrite(TRIG_PIN, LOW);

  long duration = pulseIn(ECHO_PIN, HIGH, 25000);

  if (duration == 0) return 999;

  return duration / 58;
}

// Motor speed
void setSpeed(int leftSpeed, int rightSpeed) {
  analogWrite(ENA, leftSpeed);
  analogWrite(ENB, rightSpeed);
}

// Stop motors
void stopMotors() {
  setSpeed(0, 0);

  digitalWrite(IN1, LOW);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, LOW);
}

// Forward direction
void applyForwardPins() {
  digitalWrite(IN1, HIGH);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, HIGH);
}

// Move forward
void moveForward() {
  applyForwardPins();
  setSpeed(MOTOR_SPEED, MOTOR_SPEED);
}

// Turn left
void steerLeft() {
  applyForwardPins();
  setSpeed(TURN_SPEED, MOTOR_SPEED);
}

// Turn right
void steerRight() {
  applyForwardPins();
  setSpeed(MOTOR_SPEED, TURN_SPEED);
}

// ADDED: Pivot left (left wheel backward, right wheel forward)
void pivotLeft() {
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, HIGH);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, HIGH);
  setSpeed(PIVOT_SPEED, PIVOT_SPEED);
}

// ADDED: Pivot right (left wheel forward, right wheel backward)
void pivotRight() {
  digitalWrite(IN1, HIGH);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, HIGH);
  digitalWrite(IN4, LOW);
  setSpeed(PIVOT_SPEED, PIVOT_SPEED);
}

// Open servo gate
void openServoGate() {
  if (!isGateOpen) {
    gateServo.write(SERVO_OPEN_ANGLE);
    isGateOpen = true;
    delay(300);
  }
}

// Close servo gate
void closeServoGate() {
  if (isGateOpen) {
    gateServo.write(SERVO_CLOSED_ANGLE);
    isGateOpen = false;
    delay(300);
  }
}

// ADDED: Look at a specific angle and return distance
long lookAtAngle(int angle) {
  gateServo.write(angle);
  delay(SCAN_MOVE_DELAY);
  return getDistanceCM();
}

// ADDED: Scan right, center, and left, then move immediately toward clearest side
void scanAndAvoidObstacle() {
  stopMotors();

  long rightDist = lookAtAngle(SCAN_RIGHT_ANGLE);
  long centerDist = lookAtAngle(SCAN_CENTER_ANGLE);
  long leftDist = lookAtAngle(SCAN_LEFT_ANGLE);

  // Return servo to center
  gateServo.write(SCAN_CENTER_ANGLE);
  delay(SCAN_MOVE_DELAY);

  if (rightDist >= leftDist && rightDist >= OBSTACLE_DIST_CM) {
    pivotRight();
    delay(PIVOT_TURN_DELAY);
    moveForward();
    delay(CLEAR_FORWARD_DELAY);
  }
  else if (leftDist > rightDist && leftDist >= OBSTACLE_DIST_CM) {
    pivotLeft();
    delay(PIVOT_TURN_DELAY);
    moveForward();
    delay(CLEAR_FORWARD_DELAY);
  }
  else if (centerDist >= OBSTACLE_DIST_CM) {
    moveForward();
    delay(CLEAR_FORWARD_DELAY);
  }
}

// NEW: Read button and toggle robot
void checkButton() {
  bool reading = digitalRead(BUTTON_PIN);

  if (reading != lastButtonReading) {
    lastDebounceTime = millis();
  }

  if (millis() - lastDebounceTime > debounceDelay) {

    if (reading != stableButtonState) {
      stableButtonState = reading;

      // Button pressed
      if (stableButtonState == LOW) {
        robotRunning = !robotRunning;

        if (!robotRunning) {
          stopMotors();
          closeServoGate();
        }
      }
    }
  }

  lastButtonReading = reading;
}

void setup() {

  pinMode(IR_LEFT, INPUT);
  pinMode(IR_CENTER, INPUT);
  pinMode(IR_RIGHT, INPUT);

  pinMode(ENA, OUTPUT);
  pinMode(ENB, OUTPUT);

  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT);
  pinMode(IN4, OUTPUT);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  // NEW: Button setup
  pinMode(BUTTON_PIN, INPUT_PULLUP);

  stopMotors();

  gateServo.attach(SERVO_PIN);
  gateServo.write(SCAN_CENTER_ANGLE);

  delay(400);
}

void loop() {

  // Check start/stop button
  checkButton();

  // Wait until button is pressed
  if (!robotRunning) {
    stopMotors();
    return;
  }

  // Check obstacle
  long dist = getDistanceCM();

  if (dist > 0 && dist < OBSTACLE_DIST_CM) {
    scanAndAvoidObstacle();
    return;
  }

  // Read line sensors
  bool leftOnLine =
    (digitalRead(IR_LEFT) == BLACK_LINE_STATE);

  bool centerOnLine =
    (digitalRead(IR_CENTER) == BLACK_LINE_STATE);

  bool rightOnLine =
    (digitalRead(IR_RIGHT) == BLACK_LINE_STATE);

  // Follow the black line
  if (centerOnLine) {
    moveForward();
  }
  else if (leftOnLine && !rightOnLine) {
    steerLeft();
  }
  else if (rightOnLine && !leftOnLine) {
    steerRight();
  }
  else if (leftOnLine && rightOnLine) {
    moveForward();
  }
  else {
    stopMotors();
  }

  delay(15);
}