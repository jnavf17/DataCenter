// ============================================================
// SISTEMA DE CONTROL DE ACCESO
// Arduino UNO + RC522 + LCD I2C + Keypad 4x4
// + Servo SG90 + LEDs + Buzzer + Bluetooth HC-05/HC-06
// ============================================================

// -------------------- LIBRERÍAS --------------------
#include <SPI.h>
#include <MFRC522.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <Keypad.h>
#include <Servo.h>
#include <SoftwareSerial.h>


// ============================================================
// RC522
// ============================================================

#define RC522_SS_PIN   10
#define RC522_RST_PIN   9

MFRC522 rfid(RC522_SS_PIN, RC522_RST_PIN);


// ============================================================
// LCD I2C
// ============================================================

#define LCD_ADDRESS 0x27

LiquidCrystal_I2C lcd(LCD_ADDRESS, 16, 2);


// ============================================================
// SERVO
// ============================================================

#define SERVO_PIN 8

Servo servo;


// ============================================================
// LEDS Y BUZZER
// ============================================================

#define LED_VERDE_PIN 6

// LED rojo y buzzer comparten D7
#define LED_ROJO_BUZZER_PIN 7


// ============================================================
// BLUETOOTH HC-05 / HC-06
// ============================================================

// HC-05 TXD -> Arduino A3
// HC-05 RXD -> Arduino D5

#define BLUETOOTH_RX A3
#define BLUETOOTH_TX 5

SoftwareSerial bluetooth(BLUETOOTH_RX, BLUETOOTH_TX);


// ============================================================
// TECLADO 4x4
// ============================================================

const byte FILAS = 4;
const byte COLUMNAS = 4;

char teclas[FILAS][COLUMNAS] = {

  {'1', '2', '3', 'A'},
  {'4', '5', '6', 'B'},
  {'7', '8', '9', 'C'},
  {'*', '0', '#', 'D'}

};


// Pines del teclado

byte pinesFilas[FILAS] = {
  0,
  1,
  2,
  3
};

byte pinesColumnas[COLUMNAS] = {
  4,
  A0,
  A1,
  A2
};

Keypad teclado = Keypad(
  makeKeymap(teclas),
  pinesFilas,
  pinesColumnas,
  FILAS,
  COLUMNAS
);


// ============================================================
// PIN DE ACCESO
// ============================================================

String PIN_CORRECTO = "1111";

String pinIngresado = "";


// ============================================================
// UID AUTORIZADO
// CAMBIA ESTOS VALORES POR EL UID REAL DE TU TARJETA
// ============================================================

byte UID_AUTORIZADO[] = {
  0x77,
  0x5E,
  0x43,
  0x3F
};

byte UID_TAMANO = 4;


// ============================================================
// NUEVO: ENLACE CON LA APP Y COLA DE EVENTOS SIN CONEXIÓN
// ============================================================

// La app manda 'P' cada 2 s mientras está conectada. Si dejan de llegar órdenes,
// el enlace se considera caído: los eventos se guardan y se envían al volver.

const unsigned long TIMEOUT_ENLACE = 5000;   // 5 s sin nada de la app = enlace caído
const unsigned long TIMEOUT_LATIDO = 6000;   // puerta abierta desde la app y sin latido 6 s = se cierra sola

unsigned long ultimoLatido = 0;
bool puertaAbierta = false;
bool abiertaPorApp = false;

const byte MAX_COLA = 5;
const byte LARGO_MSG = 28;

char cola[MAX_COLA][LARGO_MSG];
unsigned long colaT[MAX_COLA];
byte nCola = 0;

bool enlaceActivo() {

  return ultimoLatido != 0 && millis() - ultimoLatido < TIMEOUT_ENLACE;
}

// Si no hay enlace con la app, guarda el evento para enviarlo cuando vuelva
void guardarPendiente(const char *texto) {

  if (enlaceActivo()) {
    return;
  }

  // Cola llena: se descarta el evento más antiguo
  if (nCola == MAX_COLA) {

    for (byte i = 1; i < MAX_COLA; i++) {
      strcpy(cola[i - 1], cola[i]);
      colaT[i - 1] = colaT[i];
    }

    nCola--;
  }

  strncpy(cola[nCola], texto, LARGO_MSG - 1);
  cola[nCola][LARGO_MSG - 1] = '\0';
  colaT[nCola] = millis();
  nCola++;
}

// Guarda el UID de la tarjeta leída si no hay enlace con la app
void guardarUIDPendiente() {

  char texto[LARGO_MSG] = "UID: ";
  byte largo = 5;

  for (byte i = 0; i < rfid.uid.size && largo + 3 < LARGO_MSG; i++) {

    snprintf(texto + largo, LARGO_MSG - largo, "%02X ", rfid.uid.uidByte[i]);
    largo += 3;
  }

  guardarPendiente(texto);
}

// Envía a la app los eventos que quedaron pendientes
void vaciarCola() {

  for (byte i = 0; i < nCola; i++) {

    bluetooth.print("[hace ");
    bluetooth.print((millis() - colaT[i]) / 1000UL);
    bluetooth.print(" s] ");
    bluetooth.println(cola[i]);
  }

  nCola = 0;
}


// ============================================================
// FUNCIONES
// ============================================================


// ------------------------------------------------------------
// Mostrar mensaje en LCD
// ------------------------------------------------------------

void mostrarLCD(String linea1, String linea2) {

  lcd.clear();

  lcd.setCursor(0, 0);
  lcd.print(linea1);

  lcd.setCursor(0, 1);
  lcd.print(linea2);
}


// ------------------------------------------------------------
// Apagar indicadores
// ------------------------------------------------------------

void apagarIndicadores() {

  digitalWrite(LED_VERDE_PIN, LOW);
  digitalWrite(LED_ROJO_BUZZER_PIN, LOW);

  noTone(LED_ROJO_BUZZER_PIN);
}


// ------------------------------------------------------------
// Comparar UID
// ------------------------------------------------------------

bool tarjetaAutorizada() {

  if (rfid.uid.size != UID_TAMANO) {
    return false;
  }

  for (byte i = 0; i < UID_TAMANO; i++) {

    if (rfid.uid.uidByte[i] != UID_AUTORIZADO[i]) {
      return false;
    }

  }

  return true;
}


// ------------------------------------------------------------
// Mostrar UID en Bluetooth
// ------------------------------------------------------------

void enviarUIDBluetooth() {

  bluetooth.print("UID: ");

  for (byte i = 0; i < rfid.uid.size; i++) {

    if (rfid.uid.uidByte[i] < 0x10) {
      bluetooth.print("0");
    }

    bluetooth.print(rfid.uid.uidByte[i], HEX);

    if (i < rfid.uid.size - 1) {
      bluetooth.print(" ");
    }
  }

  bluetooth.println();
}


// ------------------------------------------------------------
// Obtener PIN
// ------------------------------------------------------------

bool solicitarPIN() {

  pinIngresado = "";

  mostrarLCD("Ingrese PIN:", "____");

  bluetooth.println("Ingrese PIN");
  bluetooth.println("Use # para confirmar");
  bluetooth.println("Use * para borrar");

  unsigned long inicioPIN = millis();    // NUEVO: tiempo límite del PIN

  while (true) {

    // NUEVO: sin actividad por 20 s se cancela, para no dejar el sistema bloqueado
    if (millis() - inicioPIN > 20000) {

      bluetooth.println("Tiempo agotado");
      return false;
    }

    char tecla = teclado.getKey();

    if (tecla) {

      // ------------------------------------------------------
      // NÚMEROS
      // ------------------------------------------------------

      if (tecla >= '0' && tecla <= '9') {

        if (pinIngresado.length() < 4) {

          pinIngresado += tecla;

          lcd.setCursor(pinIngresado.length() - 1, 1);
          lcd.print("*");

        }

      }


      // ------------------------------------------------------
      // BORRAR
      // ------------------------------------------------------

      else if (tecla == '*') {

        pinIngresado = "";

        lcd.setCursor(0, 1);
        lcd.print("                ");

        lcd.setCursor(0, 1);

        bluetooth.println("PIN borrado");

      }


      // ------------------------------------------------------
      // CONFIRMAR
      // ------------------------------------------------------

      else if (tecla == '#') {

        if (pinIngresado == PIN_CORRECTO) {

          return true;

        } else {

          return false;

        }

      }

    }
  }
}


// ------------------------------------------------------------
// ACCESO AUTORIZADO
// ------------------------------------------------------------

void accesoAutorizado() {

  apagarIndicadores();

  digitalWrite(LED_VERDE_PIN, HIGH);

  mostrarLCD("ACCESO", "AUTORIZADO");

  bluetooth.println("ACCESO AUTORIZADO");
  bluetooth.println("Puerta abierta");
  guardarPendiente("ACCESO AUTORIZADO");   // NUEVO: queda en cola si no hay enlace
  guardarPendiente("Puerta abierta");

  // Abrir puerta
  servo.write(90);
  puertaAbierta = true;                    // NUEVO

  // Pequeña espera
  delay(5000);

  // Cerrar puerta
  servo.write(0);
  puertaAbierta = false;                   // NUEVO

  digitalWrite(LED_VERDE_PIN, LOW);

  mostrarLCD("Puerta", "cerrada");

  bluetooth.println("Puerta cerrada");

  delay(2000);
  guardarPendiente("Puerta cerrada");       // NUEVO

  mostrarLCD("Acerque tarjeta", "RFID");

}


// ------------------------------------------------------------
// ACCESO DENEGADO
// ------------------------------------------------------------

void accesoDenegado() {

  apagarIndicadores();

  // LED rojo + buzzer comparten D7
  digitalWrite(LED_ROJO_BUZZER_PIN, HIGH);

  mostrarLCD("ACCESO", "DENEGADO");

  bluetooth.println("ACCESO DENEGADO");
  guardarPendiente("ACCESO DENEGADO");     // NUEVO: queda en cola si no hay enlace

  // Sonido de alerta
  tone(LED_ROJO_BUZZER_PIN, 1000);

  delay(500);

  noTone(LED_ROJO_BUZZER_PIN);

  // Volver a dejar el LED rojo encendido
  digitalWrite(LED_ROJO_BUZZER_PIN, HIGH);

  delay(2500);

  digitalWrite(LED_ROJO_BUZZER_PIN, LOW);

  mostrarLCD("Acerque tarjeta", "RFID");

  bluetooth.println("Sistema listo");

}


// ============================================================
// SETUP
// ============================================================

void setup() {

  // ----------------------------------------------------------

  // Bluetooth
  Serial.begin(9600);
  bluetooth.begin(9600);

  // LCD
  Wire.begin();

  lcd.init();
  lcd.backlight();

  // LEDs / buzzer
  pinMode(LED_VERDE_PIN, OUTPUT);
  pinMode(LED_ROJO_BUZZER_PIN, OUTPUT);

  // Servo
  servo.attach(SERVO_PIN);
  servo.write(0);

  // Apagar indicadores
  apagarIndicadores();

  // SPI
  SPI.begin();

  // RC522
  rfid.PCD_Init();

  // Pantalla inicial
  mostrarLCD("Sistema de", "acceso");

  bluetooth.println("================================");
  bluetooth.println(" SISTEMA DE CONTROL DE ACCESO");
  bluetooth.println(" Bluetooth conectado");
  bluetooth.println("================================");

  delay(2000);

  mostrarLCD("Acerque tarjeta", "RFID");
}


// ============================================================
// LOOP
// ============================================================

void loop() {


  // ==========================================================
  // COMUNICACIÓN BLUETOOTH
  // ==========================================================

  if (Serial.available()) {

    char comando = Serial.read();


    // ========================================================
    // NUEVO: COMANDO A = ABRIR SERVO
    // ========================================================

    if (comando == 'A' || comando == 'a') {

      servo.write(90);

      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("Bluetooth:");
      lcd.setCursor(0, 1);
      lcd.print("PUERTA ABIERTA");

      bluetooth.println("Puerta abierta");
    }


    // ========================================================
    // NUEVO: COMANDO C = CERRAR SERVO
    // ========================================================

    else if (comando == 'C' || comando == 'c') {

      servo.write(0);

      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("Bluetooth:");
      lcd.setCursor(0, 1);
      lcd.print("PUERTA CERRADA");

      bluetooth.println("Puerta cerrada");
    }


    // ========================================================
    // COMANDO 1
    // ========================================================

    else if (comando == '1') {

      bluetooth.println("Sistema funcionando");

    }


    // ========================================================
    // COMANDO 2
    // ========================================================

    else if (comando == '2') {

      bluetooth.println("Acerque una tarjeta RFID");

    }

  }


  // ==========================================================
  // NUEVO: ÓRDENES DESDE LA APP POR BLUETOOTH (HC-05)
  // ==========================================================

  // El bloque de arriba lee el puerto USB (Serial); este lee el módulo HC-05,
  // que es por donde escribe la app. Comandos: A abrir, C cerrar, 1 estado, 2 aviso, P latido.

  while (bluetooth.available()) {

    char orden = bluetooth.read();

    // Cualquier orden, incluido el latido 'P', indica que la app sigue conectada
    ultimoLatido = millis();

    if (orden == 'A' || orden == 'a') {

      servo.write(90);
      puertaAbierta = true;
      abiertaPorApp = true;

      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("Bluetooth:");
      lcd.setCursor(0, 1);
      lcd.print("PUERTA ABIERTA");

      bluetooth.println("Puerta abierta");
    }

    else if (orden == 'C' || orden == 'c') {

      servo.write(0);
      puertaAbierta = false;
      abiertaPorApp = false;

      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("Bluetooth:");
      lcd.setCursor(0, 1);
      lcd.print("PUERTA CERRADA");

      bluetooth.println("Puerta cerrada");
    }

    else if (orden == '1') {

      bluetooth.println("Sistema funcionando");
      bluetooth.println(puertaAbierta ? "Puerta abierta" : "Puerta cerrada");
    }

    else if (orden == '2') {

      bluetooth.println("Acerque una tarjeta RFID");
    }
  }

  // Volvió el enlace: se envían los eventos que quedaron guardados
  if (enlaceActivo() && nCola > 0) {
    vaciarCola();
  }

  // Puerta abierta desde la app y la app dejó de responder: se cierra sola
  if (abiertaPorApp && millis() - ultimoLatido > TIMEOUT_LATIDO) {

    servo.write(0);
    puertaAbierta = false;
    abiertaPorApp = false;

    mostrarLCD("Puerta cerrada", "sin enlace app");
    guardarPendiente("Cierre automatico: sin latido");

    delay(1500);
    mostrarLCD("Acerque tarjeta", "RFID");
  }


  // ==========================================================
  // COMPROBAR SI HAY TARJETA
  // ==========================================================

  if (!rfid.PICC_IsNewCardPresent()) {
    return;
  }

  if (!rfid.PICC_ReadCardSerial()) {
    return;
  }


  // ==========================================================
  // TARJETA DETECTADA
  // ==========================================================

  mostrarLCD("Tarjeta", "detectada");

  bluetooth.println();
  bluetooth.println("Tarjeta detectada");

  // Enviar UID al celular
  enviarUIDBluetooth();
  guardarUIDPendiente();                 // NUEVO: queda en cola si no hay enlace

  delay(1000);


  // ==========================================================
  // COMPROBAR TARJETA
  // ==========================================================

  if (!tarjetaAutorizada()) {

    accesoDenegado();

    rfid.PICC_HaltA();
    rfid.PCD_StopCrypto1();

    return;
  }


  // ==========================================================
  // TARJETA CORRECTA
  // ==========================================================

  mostrarLCD("Tarjeta", "correcta");

  bluetooth.println("Tarjeta autorizada");

  delay(1000);


  // ==========================================================
  // SOLICITAR PIN
  // ==========================================================

  bool pinCorrecto = solicitarPIN();


  // ==========================================================
  // COMPROBAR PIN
  // ==========================================================

  if (pinCorrecto) {

    accesoAutorizado();

  } else {

    accesoDenegado();

  }


  // ==========================================================
  // FINALIZAR LECTURA RFID
  // ==========================================================

  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();

}