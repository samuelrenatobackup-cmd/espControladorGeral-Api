#include <WiFi.h>
#include <HTTPClient.h>
#include <Arduino.h>
#include "internet.h"
#include <ArduinoJson.h>
#include <Wire.h>
#include <ezTime.h>
#include <PubSubClient.h>
#include <LiquidCrystal_I2C.h>

WiFiClient espClient;
PubSubClient client(espClient);
LiquidCrystal_I2C lcd(0x27, 16, 4);

const char* mqtt_server = "broker.hivemq.com";
const int mqtt_port = 1883;

const char* topic_temp   = "niwa/SensorTemp";
const char* topic_solo   = "niwa/SensorUmidadeSolo";
const char* topic_luz    = "niwa/SensorLuz";
const char* topic_telhado= "niwa/ControladorTelhado";
const char* topic_bomba  = "niwa/BombaAgua";

String apiKey = "9f34fc1fc8525c2a6b1cc0dbba560552";
String lat = "-23.6231";
String lon = "-46.5511";

float probChuva = 0;
float probChuvaAtual = 0;
bool vaiChoverHoje = false;
int horaProximaChuva = -1;

int umidadeSolo = -1;
int luz = -1;
float temp = -1;

Timezone myTZ;

unsigned long ultimoUpdate = 0;
const unsigned long intervaloUpdate = 10 * 60 * 1000;

String httpGET(String url) {
    HTTPClient http;
    http.begin(url);
    int httpCode = http.GET();
    if (httpCode == HTTP_CODE_OK) {
        String payload = http.getString();
        http.end();
        return payload;
    }
    http.end();
    return "";
}

void atualizarPrevisao(const String& json) {
    JsonDocument doc;
    if (deserializeJson(doc, json)) {
        Serial.println("Erro ao ler JSON da previsao");
        return;
    }

    JsonArray list = doc["list"];

    probChuvaAtual = list[0]["pop"].as<float>() * 100.0;

    waitForSync();
    myTZ.setLocation(F("America/Sao_Paulo"));

    String hoje = myTZ.dateTime("Y-m-d");
    int horaAtual = myTZ.hour();

    vaiChoverHoje = false;
    probChuva = 0;
    horaProximaChuva = -1;

    for (int i = 0; i < list.size(); i++) {
        String dt_txt = list[i]["dt_txt"].as<String>();
        float pop = list[i]["pop"].as<float>() * 100.0;

        String data = dt_txt.substring(0, 10);
        int hora = dt_txt.substring(11, 13).toInt();

        if (data == hoje && hora > horaAtual) {
            if (pop >= 50) vaiChoverHoje = true;
            if (horaProximaChuva == -1) {
                probChuva = pop;
                horaProximaChuva = hora;
            }
        }
    }

    Serial.println("=== DADOS FILTRADOS ===");
    Serial.print("Chuva agora: ");
    Serial.println(probChuvaAtual);
    Serial.print("Vai chover hoje: ");
    Serial.println(vaiChoverHoje ? "SIM" : "NAO");
    Serial.print("Prob. próxima chuva: ");
    Serial.println(probChuva);
    Serial.print("Hora próxima chuva: ");
    Serial.println(horaProximaChuva);
    Serial.println("=====================================");
}

void abrirTelhado() {
    Serial.println("TELHADO ABERTO");
    client.publish(topic_telhado, "ABRIR");
}

void fecharTelhado() {
    Serial.println("TELHADO FECHADO");
    client.publish(topic_telhado, "FECHAR");
}

void ativarBomba() {
    Serial.println("BOMBA ATIVADA");
    client.publish(topic_bomba ,"ATIVADO");
}

void desativarBomba() {
    Serial.println("BOMBA DESATIVADA");
    client.publish(topic_bomba, "DESATIVADO");
}

void logicaAutomacao() {
    Serial.println("======================================");
    Serial.print("Chuva agora: ");
    Serial.print(probChuvaAtual);
    Serial.println("%");

    Serial.print("Solo: ");
    Serial.print(umidadeSolo);
    Serial.print("% | Temp: ");
    Serial.print(temp);
    Serial.print("C | Luz: ");
    Serial.println(luz);

   /* if (umidadeSolo < 30) {
        if (probChuvaAtual < 50 && vaiChoverHoje == false) {
            Serial.println("Rega ATIVADA (solo seco e sem chuva hoje)");
            ativarBomba();
        } else {
            Serial.println("Rega DESATIVADA (chuva agora ou prevista)");
            desativarBomba();
        }
    } else {
        Serial.println("Rega DESATIVADA (solo molhado)");
        desativarBomba();
    }

    if (umidadeSolo < 30 && probChuvaAtual >= 50) {
        Serial.println("TELHADO ABERTO (chovendo e solo seco)");
        abrirTelhado();
    } else {
        Serial.println("TELHADO FECHADO");
        fecharTelhado();
    }
*/ 

    abrirTelhado();
    ativarBomba();

   // fecharTelhado();
   // desativarBomba();



    lcd.setCursor(0,0);
    lcd.print("Luz:");
    lcd.print(luz);
    lcd.print("%   ");

    lcd.setCursor(0,1);
    lcd.print("Temp:");
    lcd.print(temp);
    lcd.print("C   ");

    lcd.setCursor(0,2);
    lcd.print("Solo:");
    lcd.print(umidadeSolo);
    lcd.print("%   ");

    lcd.setCursor(0,3);
    lcd.print("Chuva:");
    lcd.print(probChuvaAtual);
    lcd.print("%   ");
}

void retornoMqtt(char *topic, byte *payload, unsigned int length) {
    String msg;
    for (int i = 0; i < length; i++) msg += (char)payload[i];

    JsonDocument doc;
    deserializeJson(doc, msg);

    if (String(topic) == topic_solo) umidadeSolo = doc["UmidadeSolo"];
    if (String(topic) == topic_temp) temp = doc["temperaturaC"];
    if (String(topic) == topic_luz)  luz = doc["Luz"];

    logicaAutomacao();
}

void conectaMQTT() {
    while (!client.connected()) {
        Serial.println("Conectando ao broker MQTT...");
        if (client.connect("client_niwa_esp32")) {
            Serial.println("MQTT conectado");
            client.subscribe(topic_solo);
            client.subscribe(topic_temp);
            client.subscribe(topic_luz);
        } else {
            Serial.print("Falha, rc=");
            Serial.println(client.state());
            delay(1000);
        }
    }
}

void setup() {
    Serial.begin(115200);
    conectaWiFi();

    lcd.init();
    lcd.backlight();

    client.setServer(mqtt_server, mqtt_port);
    client.setCallback(retornoMqtt);
    conectaMQTT();

    String url =
        "https://api.openweathermap.org/data/2.5/forecast?lat=" + lat +
        "&lon=" + lon + "&appid=" + apiKey +
        "&units=metric&lang=pt_br";

    String bruto = httpGET(url);
    Serial.println("=== JSON BRUTO DA API ===");
    Serial.println(bruto);

    atualizarPrevisao(bruto);
}

void loop() {
    checkWiFi();
    if (!client.connected()) conectaMQTT();
    client.loop();

    if (millis() - ultimoUpdate > intervaloUpdate) {
        ultimoUpdate = millis();

        String url =
            "https://api.openweathermap.org/data/2.5/forecast?lat=" + lat +
            "&lon=" + lon + "&appid=" + apiKey +
            "&units=metric&lang=pt_br";

        String bruto = httpGET(url);
        Serial.println("=== JSON BRUTO DA API ===");
        Serial.println(bruto);

        atualizarPrevisao(bruto);
        logicaAutomacao();
    }
}
