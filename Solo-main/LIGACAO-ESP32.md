# Ligação do ESP32 — portas usadas

Placa: **ESP32 Dev Module** (30 ou 38 pinos). Os números abaixo são **GPIO** (o nome impresso na placa, "D13", "G13" ou "13"). Fonte da verdade no código: `Codigo/Firmware/src/config.h`.

## Tabela de ligação (por GPIO)

| GPIO | Direção | Componente | Pino do componente | Observações |
|-----:|---------|------------|--------------------|-------------|
| **13** | entrada | DHT22 | DATA | Resistor de 4,7–10 kΩ entre DATA e 3V3 (módulo de 3 pinos já tem). |
| **18** | saída (PWM) | Servo SG90 | sinal (laranja/amarelo) | Alimentar o servo com **5 V externo**, nunca pelo 3V3. |
| **23** | saída | Relé 2 (bomba 2, reabastecimento) | IN | Ativo em nível baixo (padrão). |
| **25** | saída | HC-SR04 | TRIG | |
| **26** | saída | Relé 1 (bomba 1, irrigação) | IN | Ativo em nível baixo (padrão). |
| **27** | entrada | HC-SR04 | ECHO | **Só através do divisor** (ver abaixo): o ECHO sai com 5 V. |
| **32** | saída | Sensor de solo | VCC | O sensor só é alimentado durante a leitura (evita corrosão). |
| **33** | entrada (pull-up interno) | Boia da caixa da chuva | um fio | Outro fio no GND. Boia **fecha quando há água**. Fio solto = "sem água". |
| **34** | entrada (ADC) | Sensor de solo | AO (saída analógica) | Não usar a saída digital DO. |
| **36 (VP)** | entrada (ADC) | LDR esquerdo | ponto central do divisor | 3V3 — LDR — **GPIO36** — resistor 2,2 kΩ — GND. |
| **39 (VN)** | entrada (ADC) | LDR direito | ponto central do divisor | 3V3 — LDR — **GPIO39** — resistor 2,2 kΩ — GND. Mesmo modelo de LDR e mesmo resistor do esquerdo. |

Não usados (livres): 4, 5, 14, 15, 16, 17, 19, 21, 22 e outros. Evite 0, 2, 12 e 15 (pinos de boot) e 6–11 (memória flash).

## Alimentação e terra

| Origem | Vai para |
|--------|----------|
| **3V3** do ESP32 | DHT22 (VCC), resistor de pull-up do DHT22, LDR esquerdo e LDR direito |
| **VIN / 5V** do ESP32 | HC-SR04 (VCC), módulos de relé 1 e 2 (VCC) |
| **5 V externo** (fonte própria) | Servo (VCC vermelho) + capacitor 470–1000 µF entre 5 V e GND, junto ao servo |
| **GND** do ESP32 | GND de todos os sensores, dos relés, da boia, dos resistores dos LDR e do servo (**GND comum** com a fonte do servo) |
| **Fonte da bomba 1 e da bomba 2** (5 V ou 12 V, conforme a bomba) | Só passam pelo relé (abaixo). Nunca alimentar bomba pelo ESP32. |

## Divisor de tensão do ECHO (obrigatório)

```
ECHO ──[ 1 kΩ ]──┬──► GPIO27
                 │
              [ 2 kΩ ]
                 │
                GND
```

Ligar o ECHO direto no GPIO27 pode queimar o ESP32 (as entradas toleram no máximo 3,3 V).

## Bombas (cada uma com seu relé)

* **+ da fonte → COM do relé → NO do relé → + da bomba → − da bomba → − da fonte.**
* **Diodo 1N4007** em paralelo com cada bomba: **faixa (cátodo) no +**, outro lado no −.
* Bomba 1 = irrigação (relé no GPIO26). Bomba 2 = leva a água da caixa da chuva ao reservatório (relé no GPIO23); a entrada da bomba 2 deve ficar **abaixo da boia**.
* Se o relé ficar sempre ligado, use um módulo com optoacoplador/JD-VCC, ou compile com `-DRELAY_OPEN_DRAIN_MODE=1`.

## Cuidados

* Perto da água use **somente 5 V ou 12 V**. Nunca 230 V.
* O HC-SR04 fica na tampa do reservatório, apontando para a água, a pelo menos 2 cm acima do nível máximo.
* Reservatório e caixa da chuva devem ter **ladrão** (saída de excesso).
* Se o servo girar para o lado oposto ao sol, ative **Inverter sentido** em Ajustes no aplicativo (sem trocar fios).
* Se a luz dos LDR ficar sempre perto de 100 % com sol, diminua o resistor fixo (ex.: 1 kΩ) ou ponha um difusor sobre os LDR.
