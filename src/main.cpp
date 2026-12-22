#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <NimBLEDevice.h>
#include <Preferences.h>

const int LED_PIN = 2;
const int SPEED1_PIN = 25;
const int SPEED2_PIN = 26;
const int SPEED3_PIN = 27;
const int MOTOR_PIN = 32;
const int BUTTON_PIN = 4;       // mode button: short press AUTO/MANUAL, hold 3 s to pair
const int UP_BUTTON_PIN = 18;   // "+" button: one speed faster
const int DOWN_BUTTON_PIN = 19; // "-" button: one speed slower
const int MAIN_RELAY_PIN = 33; // "main power" relay: on whenever the fan should run
int fanSpeed = 0;
const unsigned long HOLD_TIME = 5000;
unsigned long lastChangeTime = 0;

bool manualMode = false;            // false = AUTO (heart rate), true = MANUAL (+/- buttons)
bool lastButtonState = HIGH;        // HIGH = not pressed (because of the pull-up)
unsigned long lastButtonChange = 0; // when the button last changed (for debouncing)
unsigned long buttonPressStart = 0; // when the button was pressed down
bool longPressDone = false;         // did this press already trigger pairing?
const unsigned long LONG_PRESS = 3000; // hold this long (ms) to pair a new strap
unsigned long lastScreenUpdate = 0; // when we last updated display + Serial Monitor

// A simple button: everything we need to remember about one button, in one box
struct Button
{
  int pin;                  // which ESP32 pin it's on
  bool lastState;           // HIGH = not pressed (pull-up), LOW = pressed
  unsigned long lastChange; // when it last changed (for debouncing)
};

Button upButton = {UP_BUTTON_PIN, HIGH, 0};
Button downButton = {DOWN_BUTTON_PIN, HIGH, 0};

Preferences memory;     // flash memory that survives power-off
String savedStrap = ""; // Bluetooth address of our paired strap ("" = none yet)
Adafruit_SSD1306 display(128, 64, &Wire, -1);

// ----- Bluetooth heart-rate strap -----
// The official Bluetooth numbers for heart rate (the same for every brand)
NimBLEUUID HR_SERVICE("180D");     // the "folder": heart-rate service
NimBLEUUID HR_MEASUREMENT("2A37"); // the "file": current heart rate

// These can change at any moment from the Bluetooth side, hence "volatile"
const NimBLEAdvertisedDevice *volatile strapFound = nullptr; // strap found while scanning (nullptr = none yet)
volatile bool strapConnected = false;                         // are we connected right now?
volatile int strapBpm = 0;                                    // latest heart rate from the strap (0 = none)

// Pairing: listen for 5 seconds and pick the strap with the strongest signal
const uint32_t PAIRING_TIME = 5000;
volatile bool pairing = false;                               // are we pairing right now?
const NimBLEAdvertisedDevice *volatile bestStrap = nullptr; // strongest strap heard so far
volatile int bestSignal = -999;                              // its signal strength (RSSI)

NimBLEClient *strapClient = nullptr; // our side of the Bluetooth connection

// The library calls onResult() for every Bluetooth device it hears
class ScanCallbacks : public NimBLEScanCallbacks
{
  void onResult(const NimBLEAdvertisedDevice *device) override
  {
    if (!device->isAdvertisingService(HR_SERVICE))
    {
      return; // not a heart-rate strap: ignore it
    }

    String address = device->getAddress().toString().c_str();
    int signal = device->getRSSI(); // signal strength: closer to 0 = stronger

    if (pairing)
    {
      // Pairing: don't connect yet, just remember the strongest one
      Serial.print("Heard strap: ");
      Serial.print(device->getName().c_str());
      Serial.print("   signal: ");
      Serial.println(signal);
      if (signal > bestSignal)
      {
        bestSignal = signal;
        bestStrap = device;
      }
    }
    else if (address == savedStrap)
    {
      // Normal use: only our paired strap counts
      Serial.print("Found our strap: ");
      Serial.println(device->getName().c_str());
      NimBLEDevice::getScan()->stop();
      strapFound = device;
    }
  }
} scanCallbacks;

// The library calls onDisconnect() when the connection to the strap is lost
class ClientCallbacks : public NimBLEClientCallbacks
{
  void onDisconnect(NimBLEClient *client, int reason) override
  {
    Serial.println("Strap disconnected");
    strapConnected = false;
    strapBpm = 0;
  }
} clientCallbacks;

// The library calls this every time the strap sends a new heart-rate message
void onHeartRateMessage(NimBLERemoteCharacteristic *characteristic, uint8_t *data, size_t length, bool isNotify)
{
  if (length < 2)
  {
    return; // too short to contain a heart rate
  }
  bool twoBytes = data[0] & 0x01; // byte 0, bit 0: is the heart rate 1 or 2 bytes long?
  if (twoBytes && length >= 3)
  {
    strapBpm = data[1] | (data[2] << 8); // glue two bytes together
  }
  else
  {
    strapBpm = data[1]; // the normal case: byte 1 is the heart rate
  }
}

// Connect to the strap we found and ask it to send us its heart rate
bool connectToStrap()
{
  Serial.println("Connecting...");
  if (!strapClient->connect(strapFound))
  {
    Serial.println("Connection failed");
    return false;
  }

  NimBLERemoteService *service = strapClient->getService(HR_SERVICE);
  if (service == nullptr)
  {
    Serial.println("No heart-rate service found");
    strapClient->disconnect();
    return false;
  }

  NimBLERemoteCharacteristic *measurement = service->getCharacteristic(HR_MEASUREMENT);
  if (measurement == nullptr || !measurement->subscribe(true, onHeartRateMessage))
  {
    Serial.println("Could not subscribe to the heart rate");
    strapClient->disconnect();
    return false;
  }

  Serial.println("Connected! Receiving heart rate.");
  return true;
}

void setupBluetooth()
{
  NimBLEDevice::init("ZwiftFan");

  NimBLEScan *scan = NimBLEDevice::getScan();
  scan->setScanCallbacks(&scanCallbacks, false);
  scan->setActiveScan(true); // also ask devices for their name

  strapClient = NimBLEDevice::createClient();
  strapClient->setClientCallbacks(&clientCallbacks, false);
  strapClient->setConnectTimeout(5000); // give up connecting after 5 seconds
}

// Start pairing: drop the current strap and listen for 5 seconds
void startPairing()
{
  Serial.println("Pairing: listening for straps for 5 seconds...");
  NimBLEDevice::getScan()->stop();
  if (strapConnected)
  {
    strapClient->disconnect();
    strapConnected = false;
    strapBpm = 0;
  }
  bestStrap = nullptr;
  bestSignal = -999;
  pairing = true;
  NimBLEDevice::getScan()->start(PAIRING_TIME); // scan for 5 seconds, then stop by itself
}

// After the 5 seconds: remember the strongest strap and connect to it
void finishPairing()
{
  pairing = false;
  if (bestStrap == nullptr)
  {
    Serial.println("Pairing: no strap heard. Is it on (and wet)?");
    return; // handleBluetooth() starts a new pairing if nothing is saved yet
  }

  savedStrap = bestStrap->getAddress().toString().c_str();
  memory.putString("strap", savedStrap); // write it to flash: survives power-off
  Serial.print("Paired with: ");
  Serial.println(bestStrap->getName().c_str());

  strapFound = bestStrap; // handleBluetooth() connects to it right away
  bestStrap = nullptr;
}

// Called on every pass of loop(): pair, connect, or search again if needed
void handleBluetooth()
{
  if (strapConnected)
  {
    digitalWrite(LED_PIN, HIGH); // blue LED on = strap connected
  }
  else
  {
    digitalWrite(LED_PIN, LOW);
  }

  if (pairing)
  {
    if (NimBLEDevice::getScan()->isScanning())
    {
      return; // still listening: come back next time
    }
    finishPairing(); // the 5 seconds are over
  }

  if (strapFound != nullptr)
  {
    strapConnected = connectToStrap();
    strapFound = nullptr;
  }

  if (!strapConnected && !pairing && !NimBLEDevice::getScan()->isScanning())
  {
    if (savedStrap == "")
    {
      startPairing(); // no strap remembered yet: pair automatically
    }
    else
    {
      Serial.println("Searching for our strap...");
      NimBLEDevice::getScan()->start(0); // 0 = keep scanning until we find it
    }
  }
}

void setup()
{
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  pinMode(SPEED1_PIN, OUTPUT);
  pinMode(SPEED2_PIN, OUTPUT);
  pinMode(SPEED3_PIN, OUTPUT);
  pinMode(MAIN_RELAY_PIN, OUTPUT);
  digitalWrite(MAIN_RELAY_PIN, LOW); // relay off at startup
  pinMode(BUTTON_PIN, INPUT_PULLUP); // button to GND; reads HIGH until pressed
  pinMode(UP_BUTTON_PIN, INPUT_PULLUP);
  pinMode(DOWN_BUTTON_PIN, INPUT_PULLUP);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C))
  {
    Serial.println("Display not found!");
  }
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  memory.begin("zwiftfan", false);          // open our storage area in flash
  savedStrap = memory.getString("strap", ""); // "" if nothing was saved yet
  Serial.print("Saved strap: ");
  if (savedStrap == "")
  {
    Serial.println("none yet");
  }
  else
  {
    Serial.println(savedStrap);
  }

  setupBluetooth();
}

int readHeartRate()
{
  return strapBpm; // 0 when no strap is connected
}

void setFanOutputs(int speed)
{
  digitalWrite(SPEED1_PIN, LOW);
  digitalWrite(SPEED2_PIN, LOW);
  digitalWrite(SPEED3_PIN, LOW);

  if (speed == 1)
  {
    digitalWrite(SPEED1_PIN, HIGH);
  }
  else if (speed == 2)
  {
    digitalWrite(SPEED2_PIN, HIGH);
  }
  else if (speed == 3)
  {
    digitalWrite(SPEED3_PIN, HIGH);
  }

  int motorPower = 0;
  if (speed == 1)
  {
    motorPower = 130;
  }
  else if (speed == 2)
  {
    motorPower = 190;
  }
  else if (speed == 3)
  {
    motorPower = 255;
  }
  analogWrite(MOTOR_PIN, motorPower);

  // Main power relay: on for speeds 1-3, off for speed 0
  if (speed > 0)
  {
    digitalWrite(MAIN_RELAY_PIN, HIGH);
  }
  else
  {
    digitalWrite(MAIN_RELAY_PIN, LOW);
  }
}

void updateFanSpeed(int bpm)
{
  int speedUp;
  if (bpm < 100)
  {
    speedUp = 0;
  }
  else if (bpm < 130)
  {
    speedUp = 1;
  }
  else if (bpm < 160)
  {
    speedUp = 2;
  }
  else
  {
    speedUp = 3;
  }
  int speedDown;
  if (bpm < 95)
  {
    speedDown = 0;
  }
  else if (bpm < 125)
  {
    speedDown = 1;
  }
  else if (bpm < 155)
  {
    speedDown = 2;
  }
  else
  {
    speedDown = 3;
  }
  int newSpeed = fanSpeed;
  if (speedUp > fanSpeed)
  {
    newSpeed = speedUp;
  }
  else if (speedDown < fanSpeed)
  {
    newSpeed = speedDown;
  }

  if (newSpeed != fanSpeed && millis() - lastChangeTime >= HOLD_TIME)
  {
    fanSpeed = newSpeed;
    lastChangeTime = millis();
  }
}

void showStatus(int bpm, int speed)
{
  display.clearDisplay();

  // Top left: the mode
  display.setTextSize(1);
  display.setCursor(0, 0);
  if (manualMode)
  {
    display.print("MANUAL");
  }
  else
  {
    display.print("AUTO");
  }

  // Top right: strap status, ending at the right edge (6 pixels per letter)
  if (pairing)
  {
    display.setCursor(86, 0); // "PAIRING" = 7 letters = 42 pixels
    display.print("PAIRING");
  }
  else if (strapConnected)
  {
    display.setCursor(74, 0); // "CONNECTED" = 9 letters = 54 pixels
    display.print("CONNECTED");
  }
  else
  {
    display.setCursor(74, 0); // "SEARCHING" = 9 letters = 54 pixels
    display.print("SEARCHING");
  }

  // Middle row: label on the left (two lines), big number + "bpm" on the right
  display.setCursor(0, 20);
  display.print("HEART");
  display.setCursor(0, 30);
  display.print("RATE");

  display.setTextSize(3);
  int numberX = 56; // 3 digits end just before "bpm"
  if (bpm < 100)
  {
    numberX = 74; // 2 digits: move right so they also end there
  }
  display.setCursor(numberX, 16);
  if (bpm == 0)
  {
    display.print("--"); // no heart rate yet
  }
  else
  {
    display.print(bpm);
  }

  display.setTextSize(1);
  display.setCursor(110, 30); // small "bpm", lined up with the bottom of the digits
  display.print("bpm");

  // Bottom row: 3 boxes, filled up to the current speed
  display.setTextSize(1);
  display.setCursor(0, 52);
  display.print("FAN");

  for (int box = 1; box <= 3; box++)
  {
    int boxX = 68 + (box - 1) * 21;
    if (box <= speed)
    {
      display.fillRect(boxX, 50, 18, 12, SSD1306_WHITE);
    }
    else
    {
      display.drawRect(boxX, 50, 18, 12, SSD1306_WHITE);
    }
  }

  display.display();
}

// Short press: switch between AUTO and MANUAL. Hold 3 seconds: pair a new strap.
void checkModeButton()
{
  bool buttonState = digitalRead(BUTTON_PIN);

  // Only accept a change if the last one was more than 50 ms ago (ignores contact bounce)
  if (buttonState != lastButtonState && millis() - lastButtonChange > 50)
  {
    lastButtonChange = millis();
    lastButtonState = buttonState;

    if (buttonState == LOW) // LOW = just pressed down: start the stopwatch
    {
      buttonPressStart = millis();
      longPressDone = false;
    }
    else if (!longPressDone) // HIGH = just let go, and it was a short press
    {
      manualMode = !manualMode; // flip: AUTO -> MANUAL -> AUTO ...
      if (manualMode)
      {
        Serial.println("Mode: MANUAL");
      }
      else
      {
        Serial.println("Mode: AUTO");
      }
    }
  }

  // Still held down for 3 seconds? Then it's a long press: pair a new strap
  if (lastButtonState == LOW && !longPressDone && millis() - buttonPressStart >= LONG_PRESS)
  {
    longPressDone = true; // so letting go doesn't also switch the mode
    startPairing();
  }
}

// Returns true exactly once: at the moment the button is pressed down
bool justPressed(Button &button)
{
  bool state = digitalRead(button.pin);

  // Only accept a change if the last one was more than 50 ms ago (ignores contact bounce)
  if (state != button.lastState && millis() - button.lastChange > 50)
  {
    button.lastChange = millis();
    button.lastState = state;
    if (state == LOW) // LOW = just pressed
    {
      return true;
    }
  }
  return false;
}

// "+" and "-" buttons: change the speed by one step. Pressing either one switches to MANUAL.
void checkSpeedButtons()
{
  if (justPressed(upButton))
  {
    manualMode = true; // manual input takes over from AUTO
    if (fanSpeed < 3)
    {
      fanSpeed++; // one step faster
    }
    lastChangeTime = millis(); // so AUTO also waits the hold time after a manual change
    Serial.print("Button +  -> MANUAL, speed ");
    Serial.println(fanSpeed);
  }

  if (justPressed(downButton))
  {
    manualMode = true;
    if (fanSpeed > 0)
    {
      fanSpeed--; // one step slower
    }
    lastChangeTime = millis();
    Serial.print("Button -  -> MANUAL, speed ");
    Serial.println(fanSpeed);
  }
}

void loop()
{
  handleBluetooth();
  checkModeButton();
  checkSpeedButtons();
  int bpm = readHeartRate();

  if (!manualMode)
  {
    updateFanSpeed(bpm); // AUTO: the heart rate decides
  }
  // (in MANUAL, the speed only changes when you press + or -)
  setFanOutputs(fanSpeed);

  // Display + Serial Monitor only 5 times per second, the rest runs much faster
  if (millis() - lastScreenUpdate >= 200)
  {
    lastScreenUpdate = millis();
    showStatus(bpm, fanSpeed);
    Serial.print("bpm: ");
    Serial.print(bpm);
    Serial.print("   speed: ");
    Serial.println(fanSpeed);
  }

  delay(10); // a short breather, so the loop doesn't run flat out
}