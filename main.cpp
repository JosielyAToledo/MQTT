#include <DHT.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>

// -------- WIFI --------
const char *ssid = "HABIANA";
const char *password = "toscana1";

// -------- MQTT --------
const char *mqtt_server = "192.168.0.7";

// ----- Cliente MQTT -----
WiFiClient espClient;
PubSubClient mqttClient(espClient);

void conectarMQTT()
{
  while (!mqttClient.connected())
  {
    Serial.print("Conectando MQTT...");

    if (mqttClient.connect("esp32-estufa-001"))
    {
      Serial.println("conectado!");

      mqttClient.subscribe("ecocomp/estufa-001/actuators");
    }
    else
    {
      Serial.print("falhou, rc=");
      Serial.print(mqttClient.state());
      delay(2000);
    }
  }
}

// -------- API --------
const char *deviceId = "estufa-001";
const char *serverName = "https://projeto-ecocomp-mqtt.onrender.com/api/data";
const char *servidorAtuadores = "https://projeto-ecocomp-mqtt.onrender.com/api/actuators";
const char *servidorConfig = "https://projeto-ecocomp-mqtt.onrender.com/api/config";

// -------- DHT --------
#define DHTTYPE DHT22
#define DHT_PIN_ESTUFA 4
#define DHT_PIN_EXTERNO 19

// -------- SOLO --------
#define SOLO_PIN_ESTUFA 32
#define SOLO_PIN_EXTERNO 33

// -------- RELES --------
// Nesta placa, o rele fica ativo em HIGH.
#define RELE_VENTOINHA 18
#define RELE_BOMBA 5
#define RELE_LAMPADA 17

const int RELE_LIGADO = HIGH;
const int RELE_DESLIGADO = LOW;

const int SOLO_ESTUFA_SECO = 4095;
const int SOLO_ESTUFA_MOLHADO = 1300;
const int SOLO_EXTERNO_SECO = 4095;
const int SOLO_EXTERNO_MOLHADO = 1300;
const int AMOSTRAS_SOLO = 10;

const unsigned long INTERVALO_ENVIO_MS = 5000;
const unsigned long INTERVALO_SYNC_API_MS = 10000;

struct Config
{
  int soloMin = 40;
  int tempMax = 32;
  int tempMin = 18;
};

struct Atuadores
{
  bool bomba = false;
  bool ventoinha = false;
  bool lampada = false;
};

DHT dhtEstufa(DHT_PIN_ESTUFA, DHTTYPE);
DHT dhtExterno(DHT_PIN_EXTERNO, DHTTYPE);

WiFiClientSecure client;
Config config;
Atuadores atuadores;

unsigned long ultimoEnvio = 0;
unsigned long ultimaSyncApi = 0;

void conectarWiFi()
{
  if (WiFi.status() == WL_CONNECTED)
  {
    return;
  }

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);

  Serial.print("Conectando WiFi");
  while (WiFi.status() != WL_CONNECTED)
  {
    delay(500);
    Serial.print(".");
  }

  Serial.println("\nWiFi conectado!");
}

int lerSoloRaw(int pino)
{
  long soma = 0;

  analogRead(pino);
  delay(5);

  for (int i = 0; i < AMOSTRAS_SOLO; i++)
  {
    soma += analogRead(pino);
    delay(3);
  }

  return soma / AMOSTRAS_SOLO;
}

int soloRawParaPorcentagem(int leitura, int seco, int molhado)
{
  int porcentagem = map(leitura, seco, molhado, 0, 100);
  return constrain(porcentagem, 0, 100);
}

void atualizarAtuadores()
{
  if (WiFi.status() != WL_CONNECTED)
  {
    return;
  }

  HTTPClient request;
  request.begin(client, servidorAtuadores);
  int code = request.GET();

  if (code == 200)
  {
    String payload = request.getString();
    atuadores.bomba = payload.indexOf("\"bomba\":true") >= 0;
    atuadores.ventoinha = payload.indexOf("\"ventoinha\":true") >= 0;
    atuadores.lampada = payload.indexOf("\"lampada\":true") >= 0;
  }
  else
  {
    Serial.print("Falha ao buscar atuadores. HTTP: ");
    Serial.println(code);
  }

  request.end();
}

void atualizarConfig()
{
  if (WiFi.status() != WL_CONNECTED)
  {
    return;
  }

  HTTPClient request;
  request.begin(client, servidorConfig);
  int code = request.GET();

  if (code == 200)
  {
    String payload = request.getString();
    int idx = payload.indexOf("soloMin");
    if (idx >= 0)
    {
      config.soloMin = payload.substring(idx + 9, payload.indexOf(",", idx)).toInt();
    }

    idx = payload.indexOf("tempMax");
    if (idx >= 0)
    {
      config.tempMax = payload.substring(idx + 9, payload.indexOf(",", idx)).toInt();
    }

    idx = payload.indexOf("tempMin");
    if (idx >= 0)
    {
      int fimCampo = payload.indexOf("}", idx);
      config.tempMin = payload.substring(idx + 9, fimCampo).toInt();
    }
  }
  else
  {
    Serial.print("Falha ao buscar config. HTTP: ");
    Serial.println(code);
  }

  request.end();
}

void enviarDadosSensores(
    float tEstufa,
    float hEstufa,
    int soloEstufa,
    float tExterno,
    float hExterno,
    int soloExterno)
{
  if (WiFi.status() != WL_CONNECTED)
  {
    return;
  }

  // HTTPClient request;
  // request.begin(client, serverName);
  // request.addHeader("Content-Type", "application/json");

  // String jsonPayload = "{";
  // jsonPayload += "\"deviceId\":\"" + String(deviceId) + "\",";
  // jsonPayload += "\"soil\":" + String(soloEstufa) + ",";
  // jsonPayload += "\"airHumidity\":" + String(hEstufa, 2) + ",";
  // jsonPayload += "\"airTemp\":" + String(tEstufa, 2) + ",";
  // jsonPayload += "\"soilExternal\":" + String(soloExterno) + ",";
  // jsonPayload += "\"airHumidityExternal\":" + String(hExterno, 2) + ",";
  // jsonPayload += "\"tempExternal\":" + String(tExterno, 2);
  // jsonPayload += "}";

  // int httpResponseCode = request.POST(jsonPayload);
  // Serial.print("Envio sensores HTTP: ");
  // Serial.println(httpResponseCode);

  // request.end();

  String payload = "{";
  payload += "\"deviceId\":\"" + String(deviceId) + "\",";
  payload += "\"soil\":" + String(soloEstufa) + ",";
  payload += "\"airHumidity\":" + String(hEstufa) + ",";
  payload += "\"airTemp\":" + String(tEstufa) + ",";
  payload += "\"soilExternal\":" + String(soloExterno) + ",";
  payload += "\"airHumidityExternal\":" + String(hExterno) + ",";
  payload += "\"tempExternal\":" + String(tExterno);
  payload += "}";

  mqttClient.publish(
      "ecocomp/estufa-001/telemetry",
      payload.c_str());
}

void aplicarSaidas(float tEstufa, int soloEstufa, int rawSoloEstufa)
{
  bool soloEstufaConfiavel = rawSoloEstufa > 20 && rawSoloEstufa < 4075;
  bool bombaAutomatica = soloEstufaConfiavel && soloEstufa <= config.soloMin;
  bool ventoinhaAutomatica = !isnan(tEstufa) && tEstufa >= config.tempMax;
  bool lampadaAutomatica = !isnan(tEstufa) && tEstufa <= config.tempMin;

  bool bombaFinal = atuadores.bomba || bombaAutomatica;
  bool ventoinhaFinal = atuadores.ventoinha || ventoinhaAutomatica;
  bool lampadaFinal = atuadores.lampada || lampadaAutomatica;

  digitalWrite(RELE_BOMBA, bombaFinal ? RELE_LIGADO : RELE_DESLIGADO);
  digitalWrite(RELE_LAMPADA, lampadaFinal ? RELE_LIGADO : RELE_DESLIGADO);
  digitalWrite(RELE_VENTOINHA, ventoinhaFinal ? RELE_LIGADO : RELE_DESLIGADO);

  Serial.print("Bomba manual: ");
  Serial.print(atuadores.bomba ? "ON" : "OFF");
  Serial.print(" | automatica: ");
  Serial.print(bombaAutomatica ? "ON" : "OFF");
  Serial.print(" | rele final: ");
  Serial.println(bombaFinal ? "ON" : "OFF");

  Serial.print("Ventoinha manual: ");
  Serial.print(atuadores.ventoinha ? "ON" : "OFF");
  Serial.print(" | automatica: ");
  Serial.print(ventoinhaAutomatica ? "ON" : "OFF");
  Serial.print(" | rele final: ");
  Serial.println(ventoinhaFinal ? "ON" : "OFF");

  Serial.print("Lampada manual: ");
  Serial.print(atuadores.lampada ? "ON" : "OFF");
  Serial.print(" | automatica: ");
  Serial.print(lampadaAutomatica ? "ON" : "OFF");
  Serial.print(" | rele final: ");
  Serial.println(lampadaFinal ? "ON" : "OFF");
}

void callback(char *topic, byte *payload, unsigned int length)
{
  String msg;

  for (int i = 0; i < length; i++)
  {
    msg += (char)payload[i];
  }

  Serial.print("MQTT recebido: ");
  Serial.println(msg);

  atuadores.bomba = msg.indexOf("\"bomba\":true") >= 0;
  atuadores.ventoinha = msg.indexOf("\"ventoinha\":true") >= 0;
  atuadores.lampada = msg.indexOf("\"lampada\":true") >= 0;
}

void setup()
{
  Serial.begin(115200);

  dhtEstufa.begin();
  dhtExterno.begin();

  pinMode(SOLO_PIN_ESTUFA, INPUT);
  pinMode(SOLO_PIN_EXTERNO, INPUT);

  pinMode(RELE_VENTOINHA, OUTPUT);
  pinMode(RELE_BOMBA, OUTPUT);
  pinMode(RELE_LAMPADA, OUTPUT);

  // Inicia tudo desligado.
  digitalWrite(RELE_VENTOINHA, RELE_DESLIGADO);
  digitalWrite(RELE_BOMBA, RELE_DESLIGADO);
  digitalWrite(RELE_LAMPADA, RELE_DESLIGADO);

  analogReadResolution(12);
  analogSetPinAttenuation(SOLO_PIN_ESTUFA, ADC_11db);
  analogSetPinAttenuation(SOLO_PIN_EXTERNO, ADC_11db);

  Serial.println("Iniciando...");
  Serial.println("Ventoinha, bomba e lampada habilitadas com controle manual e automatico.");

  client.setInsecure();
  conectarWiFi();
  atualizarConfig();
  atualizarAtuadores();

  mqttClient.setServer(mqtt_server, 1883);
  mqttClient.setCallback(callback);
}

void loop()
{
  if (WiFi.status() != WL_CONNECTED)
  {
    Serial.println("WiFi desconectado");
    conectarWiFi();
  }

  if (!mqttClient.connected())
  {
    conectarMQTT();
  }
  mqttClient.loop();

  float tEstufa = dhtEstufa.readTemperature();
  float hEstufa = dhtEstufa.readHumidity();
  float tExterno = dhtExterno.readTemperature();
  float hExterno = dhtExterno.readHumidity();

  int rawSoloEstufa = lerSoloRaw(SOLO_PIN_ESTUFA);
  int rawSoloExterno = lerSoloRaw(SOLO_PIN_EXTERNO);

  int soloEstufa = soloRawParaPorcentagem(
      rawSoloEstufa,
      SOLO_ESTUFA_SECO,
      SOLO_ESTUFA_MOLHADO);

  int soloExterno = soloRawParaPorcentagem(
      rawSoloExterno,
      SOLO_EXTERNO_SECO,
      SOLO_EXTERNO_MOLHADO);

  unsigned long agora = millis();
  if (agora - ultimaSyncApi >= INTERVALO_SYNC_API_MS)
  {
    atualizarAtuadores();
    atualizarConfig();
    ultimaSyncApi = agora;
  }

  aplicarSaidas(tEstufa, soloEstufa, rawSoloEstufa);

  Serial.println("\n------ STATUS ECOCOMP ------");
  Serial.println("\nESTUFA:");
  Serial.print("Temp: ");
  Serial.println(tEstufa);
  Serial.print("Umidade: ");
  Serial.println(hEstufa);
  Serial.print("RAW Solo: ");
  Serial.println(rawSoloEstufa);
  Serial.print("Solo %: ");
  Serial.println(soloEstufa);

  Serial.println("\nEXTERNO:");
  Serial.print("Temp: ");
  Serial.println(tExterno);
  Serial.print("Umidade: ");
  Serial.println(hExterno);
  Serial.print("RAW Solo: ");
  Serial.println(rawSoloExterno);
  Serial.print("Solo %: ");
  Serial.println(soloExterno);

  Serial.println("\nCONFIG:");
  Serial.print("soloMin: ");
  Serial.println(config.soloMin);
  Serial.print("tempMax: ");
  Serial.println(config.tempMax);
  Serial.print("tempMin: ");
  Serial.println(config.tempMin);

  Serial.println("\nATUADORES API:");
  Serial.print("bomba: ");
  Serial.println(atuadores.bomba ? "ON" : "OFF");
  Serial.print("ventoinha: ");
  Serial.println(atuadores.ventoinha ? "ON" : "OFF");
  Serial.print("lampada: ");
  Serial.println(atuadores.lampada ? "ON" : "OFF");
  Serial.println("---------------------------");

  if (!isnan(tEstufa) && !isnan(hEstufa) &&
      !isnan(tExterno) && !isnan(hExterno))
  {
    if (agora - ultimoEnvio >= INTERVALO_ENVIO_MS)
    {
      enviarDadosSensores(
          tEstufa,
          hEstufa,
          soloEstufa,
          tExterno,
          hExterno,
          soloExterno);

      ultimoEnvio = agora;
    }
  }
  else
  {
    Serial.println("Erro leitura DHT");
  }

  delay(1000);
}

