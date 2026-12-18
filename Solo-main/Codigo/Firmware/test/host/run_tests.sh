#!/usr/bin/env bash
# Compila e executa os testes de host (PC) da lógica do firmware.
# Requer: g++ (C++17) e a biblioteca ArduinoJson v7 (somente cabeçalhos).
#   ARDUINOJSON_DIR=/caminho/ArduinoJson ./run_tests.sh
# Se ARDUINOJSON_DIR não for informado, a biblioteca é baixada do GitHub (tag v7.4.2).
set -euo pipefail
cd "$(dirname "$0")"

AJ="${ARDUINOJSON_DIR:-.deps/ArduinoJson}"
if [ ! -f "$AJ/src/ArduinoJson.h" ]; then
  echo ">> Baixando ArduinoJson 7.4.2 em $AJ ..."
  mkdir -p .deps
  git clone --quiet --depth 1 --branch v7.4.2 https://github.com/bblanchon/ArduinoJson.git "$AJ"
fi

mkdir -p build
# -Wno-maybe-uninitialized: falso positivo do GCC 13 DENTRO do ArduinoJson (código de terceiros).
SRC="../../src/logic.cpp ../../src/protocol.cpp ../../src/command_handler.cpp ../../src/refill.cpp ../../src/tracker.cpp"
FLAGS="-std=c++17 -Wall -Wextra -Werror -Wno-maybe-uninitialized -O1 -g -fsanitize=address,undefined -isystem $AJ/src -I ../../src"

# Os testes rodam nos DOIS perfis de sensor de solo (resistivo = padrão, capacitivo).
for PROFILE in 1 0; do
  echo ">> Perfil SOIL_SENSOR_RESISTIVE=$PROFILE"
  g++ $FLAGS -DSOIL_SENSOR_RESISTIVE=$PROFILE test_main.cpp $SRC -o build/host_tests_$PROFILE
  ./build/host_tests_$PROFILE
done

# Simulador usado pelo teste de integração do aplicativo (Aplicativo/__tests__/integration.test.ts)
g++ -std=c++17 -Wall -Wextra -Werror -Wno-maybe-uninitialized -O1 -isystem "$AJ/src" -I ../../src sim_main.cpp $SRC -o build/sim
echo ">> simulador compilado em test/host/build/sim"
