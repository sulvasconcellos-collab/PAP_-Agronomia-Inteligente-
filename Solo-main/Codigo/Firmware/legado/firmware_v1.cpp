// Inclusão de bibliotecas
#include "BluetoothSerial.h"
#include <Adafruit_BMP085.h>
#include <Wire.h>
#include "DHT.h"

// Definição dos pinos de hardware
#define PINO_RELE 26
#define PINO_UMIDADE 34
#define PINO_DHT 13
#define PINO_CHUVA 4

// Parâmetros de calibração e limites de acionamento
#define LIMITE_UMID 2000
#define LIMITE_TEMP 28.0f
#define LIMITE_PRESS 1013

// Instanciação dos objetos de controle dos sensores e comunicação
DHT dht(PINO_DHT, DHT11);
Adafruit_BMP085 bmp;
BluetoothSerial SerialBT;

// Variáveis globais de estado do sistema
bool bomba_ligada = 0, solo_seco = 0, vai_chover = 0, ta_quente = 0, ta_chovendo = 0, chuvaouvaichover = 0;

void setup(){

  // Inicialização da interface serial padrão
  Serial.begin(115200);

  // Inicialização do módulo Bluetooth com o nome de exibição para pareamento
  SerialBT.begin("Monitoramento de Solo");

  // Mensagem de log de inicialização
  Serial.println("Pareie com o bluetooth.");

  // Configuração do modo de operação dos pinos de I/O
  pinMode(PINO_RELE, OUTPUT);
  pinMode(PINO_UMIDADE, INPUT);
  pinMode(PINO_DHT, INPUT_PULLUP);
  pinMode(PINO_CHUVA, INPUT);

  // Inicialização do relé em estado inativo (lógica invertida: nível lógico ALTO = desligado)
  digitalWrite(PINO_RELE, 1);

  // Inicialização do sensor de temperatura e umidade (DHT)
  dht.begin();

  // Verificação e inicialização do sensor de pressão atmosférica (BMP085)
  if(!bmp.begin())
    Serial.println("ERRO AO CONECTAR AO SENSOR BMP. VERIFIQUE A CONEXAO");
}

void ligar_bomba(){
  digitalWrite(PINO_RELE, 0);
}

void desligar_bomba(){
  digitalWrite(PINO_RELE, 1);
}

void loop(){

  // Aquisição de dados lógicos e analógicos e atualização das variáveis de estado
  int umidade = analogRead(PINO_UMIDADE);
  solo_seco = (umidade < LIMITE_UMID);

  bomba_ligada = !digitalRead(PINO_RELE);

  ta_chovendo = !digitalRead(PINO_CHUVA);

  int pressao = bmp.readPressure() / 100;
  vai_chover = (pressao < LIMITE_PRESS);

  float temperatura = dht.readTemperature();
  if (isnan(temperatura))
    temperatura = bmp.readTemperature();

  ta_quente = (temperatura > LIMITE_TEMP);

  chuvaouvaichover = (vai_chover || ta_chovendo);

  // Lógica de controle para acionamento do relé da bomba
  if((solo_seco || ta_quente) && !chuvaouvaichover)
    ligar_bomba();
  else
    desligar_bomba();

  // Transmissão de telemetria e status via monitor serial
  Serial.println("Solo : " + String(!solo_seco ? "UMIDO" : "SECO") + " (ADC=" + String(umidade) + ")");
  Serial.println("Temp : " + String(temperatura, 1) + "C (" + String(!ta_quente ? "amena" : "alta") + ")");
  Serial.println("Chuva: " + String(chuvaouvaichover ? "SIM" : "NAO"));
  Serial.println("Bomba: " + String(bomba_ligada ? "LIGADA" : "DESLIGADA"));
  Serial.println();

  // Transmissão de telemetria via conexão Bluetooth (condicionado a cliente ativo)
  if (SerialBT.hasClient()) {
    SerialBT.println("Solo : " + String(!solo_seco ? "UMIDO" : "SECO") + " (ADC=" + String(umidade) + ")");
    SerialBT.println("Temp : " + String(temperatura, 1) + "C (" + String(!ta_quente ? "amena" : "alta") + ")");
    SerialBT.println("Chuva: " + String(chuvaouvaichover ? "SIM" : "NAO"));
    SerialBT.println("Bomba: " + String(bomba_ligada ? "LIGADA" : "DESLIGADA"));
    SerialBT.println();
  }

  // Intervalo de amostragem para o próximo ciclo de leitura (5000 milissegundos)
  delay(5000);

}

```
