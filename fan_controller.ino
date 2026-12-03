// ============================================================================
//  Регулятор скорости вентилятора по температуре носителя
//  Arduino Nano + датчик DS18B20 + LCD 8x2 + частотник (PWM -> 0..10 В)
//
//  Как это работает (коротко):
//   1. Датчик измеряет температуру.
//   2. Частотник даёт помехи на цифровой датчик, поэтому температуру берём
//      только в 8-секундной паузе, когда частотник отключён.
//   3. По кривой «температура -> скорость» получаем значение PWM (0..255).
//   4. PWM через нормирующий преобразователь (0..10 В) уходит на частотник.
// ============================================================================
#include <LiquidCrystal.h>
#include <OneWire.h>

// ------------------------------- Подключение --------------------------------
const uint8_t PIN_SENSOR = 8;    // датчик DS18B20 (шина 1-Wire)
const uint8_t PIN_PWM    = 10;   // скорость: PWM -> преобразователь -> частотник
const uint8_t PIN_RUN    = 12;   // команда «пуск» частотнику (реле)

LiquidCrystal lcd(2, 3, 7, 4, 6, 5);   // RS, E, D4, D5, D6, D7
OneWire       ow(PIN_SENSOR);

// Адрес датчика (у каждого DS18B20 свой)
const byte SENSOR_ADDR[8] = {0x28, 0xAA, 0xBB, 0x37, 0x4D, 0x14, 0x01, 0xD4};

// -------------------------------- Настройки ---------------------------------
const unsigned long WORK_MS  = 300000UL;  // 5 минут частотник включён
const unsigned long PAUSE_MS = 8000UL;    // 8 секунд пауза: замер температуры
const unsigned long READ_MS  = 1000UL;    // опрос датчика раз в секунду

const float TEMP_MIN = -10.0;   // допустимый диапазон температуры, °C
const float TEMP_MAX = 110.0;
const float SCALE    = 1.6;     // растяжение шкалы температуры (крутизна кривой)

// Кривая «температура x SCALE -> PWM»: точки, между ними линейная интерполяция
const int   TABLE_SIZE = 10;
const int   TABLE_X[TABLE_SIZE] = {0, 10, 20, 40,  60,  70,  80, 100, 120, 130};
const int   TABLE_Y[TABLE_SIZE] = {50, 60, 70, 90, 130, 150, 200, 250, 254, 254};

// ----------------------------- Состояние системы -----------------------------
bool          working    = true;   // true = частотник работает, false = пауза
unsigned long cycleStart = 0;      // когда началась текущая фаза
unsigned long lastRead   = 0;      // когда последний раз опрашивали датчик
float         tempNow    = 0.0;    // последняя корректная температура с датчика
float         tempHeld   = 30.0;   // «запомненная» температура для расчёта скорости


// ============================================================================
//                          ВСПОМОГАТЕЛЬНЫЕ ФУНКЦИИ
// ============================================================================

// Прошло ли `period` мс с момента `start` (безопасно при переполнении millis)
bool isElapsed(unsigned long start, unsigned long period) {
  return millis() - start >= period;
}

// Читает температуру с DS18B20. Возвращает false, если пакет повреждён (CRC).
bool readSensor(float &temperature) {
  byte data[9];

  // 1) забираем результат предыдущего измерения
  ow.reset();
  ow.select(SENSOR_ADDR);
  ow.write(0xBE);                       // команда «прочитать память датчика»
  for (byte i = 0; i < 9; i++) data[i] = ow.read();

  // 2) сразу запускаем следующее измерение
  ow.reset();
  ow.select(SENSOR_ADDR);
  ow.write(0x44);                       // команда «начать измерение»

  // 3) проверяем целостность пакета (помехи от частотника портят данные)
  if (OneWire::crc8(data, 8) != data[8]) return false;

  // 4) собираем число: младший и старший байты, шаг 1/16 градуса
  int16_t raw = (data[1] << 8) | data[0];
  byte resolution = data[4] & 0x60;     // отбрасываем неточные младшие биты
  if      (resolution == 0x00) raw &= ~7;
  else if (resolution == 0x20) raw &= ~3;
  else if (resolution == 0x40) raw &= ~1;

  temperature = raw / 16.0;
  return true;
}

// Переключает фазу «работа / пауза» по таймеру
void updateCycle() {
  unsigned long phaseLength = working ? WORK_MS : PAUSE_MS;
  if (isElapsed(cycleStart, phaseLength)) {
    working    = !working;
    cycleStart = millis();
  }
}

// Какую температуру брать для расчёта скорости:
//  - в паузе: реальную, и запоминаем её;
//  - в работе: запомненную (датчик под помехами, ему верить нельзя).
// Если температура вне допустимого диапазона, берём текущую как есть.
float chooseControlTemp() {
  bool inRange = (tempNow >= TEMP_MIN) && (tempNow <= TEMP_MAX);
  if (working && inRange) {
    return tempHeld;
  }
  tempHeld = tempNow;
  return tempNow;
}

// Температура -> PWM (0..255) по кривой из таблицы с линейной интерполяцией
int speedFromTemp(float temperature) {
  float x = temperature * SCALE;

  if (x <= TABLE_X[0]) return TABLE_Y[0];                    // ниже таблицы
  for (int i = 1; i < TABLE_SIZE; i++) {
    if (x <= TABLE_X[i]) {                                   // нашли отрезок
      float share = (x - TABLE_X[i - 1]) / (TABLE_X[i] - TABLE_X[i - 1]);
      float pwm   = TABLE_Y[i - 1] + share * (TABLE_Y[i] - TABLE_Y[i - 1]);
      return constrain((int)pwm, 0, 255);
    }
  }
  return TABLE_Y[TABLE_SIZE - 1];                            // выше таблицы
}

// Показывает на дисплее статус и температуру, с которой считается скорость
void showDisplay(float temperature) {
  lcd.setCursor(0, 0);
  lcd.print(working ? "WORK    " : "        ");
  lcd.setCursor(0, 1);
  lcd.print("Tmp ");
  lcd.print(temperature, 1);
  lcd.print("  ");                    // затираем хвост от прошлого значения
}


// ============================================================================
//                              ОСНОВНОЙ КОНВЕЙЕР
// ============================================================================

void setup() {
  pinMode(PIN_RUN, OUTPUT);
  digitalWrite(PIN_RUN, LOW);
  Serial.begin(9600);
  lcd.begin(8, 2);
  cycleStart = lastRead = millis();
}

void loop() {
  // 1. Работа или пауза?
  updateCycle();

  // 2. Раз в секунду читаем датчик (битые пакеты пропускаем)
  if (isElapsed(lastRead, READ_MS)) {
    lastRead = millis();
    float t;
    if (readSensor(t)) tempNow = t;
    Serial.println(tempNow);
  }

  // 3. Выбираем температуру для расчёта
  float tempControl = chooseControlTemp();

  // 4. Считаем скорость и отправляем на частотник
  analogWrite(PIN_PWM, speedFromTemp(tempControl));
  digitalWrite(PIN_RUN, working);

  // 5. Показываем на дисплее
  showDisplay(tempControl);
}
