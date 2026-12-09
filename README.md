# Linux2Phone

Linux2Phone transmite áudio entre Linux e Android por Wi-Fi ou USB. Os dois apps têm os modos **Player** (receber e reproduzir) e **Server** (capturar e transmitir).

## Estado atual

O aplicativo Linux oferece:

- projeto CMake C++20;
- interface Qt 6/QML;
- configuracao de audio em 48 kHz, stereo e frames de 20 ms;
- modo Server: captura da saída padrão através do PipeWire, codifica em Opus e envia por UDP ou TCP via ADB;
- modo Player: recebe UDP/TCP, descodifica Opus e reproduz através do PipeWire;
- camadas separadas para captura, rede e interface.

No Android, o modo Player escuta UDP e TCP na porta `50005`. O modo Server captura áudio reproduzido por apps compatíveis, codifica-o em Opus e envia por Wi-Fi ou USB/ADB. A captura Android requer a permissão de gravação de áudio e a confirmação de captura de ecrã/áudio do sistema; alguns apps impedem a captura.

Ambos os transportes usam o mesmo protocolo de pacotes Opus. No TCP, o cabeçalho de cada pacote delimita o payload.

O cabeçalho UDP é serializado em little-endian e contém magic, sessão, sequência, timestamp monotônico em microssegundos, tamanho do payload e identificador do codec (`1` = Opus).

## Testes

```bash
cmake --build build
ctest --test-dir build --output-on-failure
```

## Compilar

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
./build/linux2phone
```

## Compilar o Android

O projeto Android está em `android/` e requer Android SDK, JDK 17 e Gradle 8.9.

```bash
cd android
./gradlew assembleDebug
```

O APK é gerado em `android/app/build/outputs/apk/debug/app-debug.apk`.

### Wi-Fi

1. Ligue os dois dispositivos à mesma rede Wi-Fi.
2. No dispositivo que vai reproduzir, abra **Player** e inicie a recepção. Anote o IP e use a porta `50005`.
3. No dispositivo que vai enviar, abra **Server**, introduza o IP do Player e inicie a transmissão.

O Server no Linux envia o áudio do computador; o Server no Android envia a reprodução capturável do telefone.

### USB via ADB

1. Instale Android SDK Platform-Tools e confirme que `adb` está no `PATH` ou que `ANDROID_HOME`/`ANDROID_SDK_ROOT` aponta para o SDK.
2. Ative a depuração USB no telefone, ligue-o ao computador e autorize a depuração.
3. Para **Linux Server → Android Player**, inicie o Player no telefone, selecione USB no Server Linux e inicie a transmissão. O Linux cria o encaminhamento ADB `50006` → `50005`.
4. Para **Android Server → Linux Player**, inicie o Player USB no Linux primeiro; depois selecione USB no Server Android e inicie a captura. O Linux cria o encaminhamento inverso ADB para a porta `50005`.

Se houver vários dispositivos ADB ligados, deixe apenas o telefone pretendido ligado durante a transmissão.

Se espelhar o telefone com `scrcpy` durante a transmissão, use `scrcpy --no-audio` para evitar que o áudio do Android seja desviado de volta para o computador.
