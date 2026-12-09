# Linux2Phone

Linux2Phone transmite o áudio reproduzido num computador Linux para um dispositivo Android por Wi-Fi ou USB.

## Estado atual

Este repositorio contem a base do aplicativo desktop Linux:

- projeto CMake C++20;
- interface Qt 6/QML;
- configuracao de audio em 48 kHz, stereo e frames de 20 ms;
- captura da saída de áudio padrão através do PipeWire;
- codificação Opus em frames de 20 ms;
- envio UDP do protocolo Linux2Phone para um endereço configurável (porta 50005);
- camadas separadas para captura, rede e interface.

O receptor Android escuta UDP na porta `50005` para Wi-Fi e TCP na mesma porta para USB via ADB. Ambos os transportes usam o mesmo protocolo de pacotes Opus; no TCP, o cabeçalho de tamanho delimita cada pacote.

Para testar a transmissão, use um receptor compatível com o protocolo Linux2Phone no endereço IP do telefone, porta UDP `50005`. A transmissão UDP não confirma que o receptor está conectado.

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

Inicie a recepção no telefone, informe o IP do Android no Linux e inicie a transmissão. Os dois dispositivos devem estar na mesma rede.

### USB via ADB

1. Instale Android SDK Platform-Tools e confirme que `adb` está no `PATH` ou que `ANDROID_HOME`/`ANDROID_SDK_ROOT` aponta para o SDK.
2. Ative a depuração USB no telefone, ligue-o ao computador e autorize a depuração.
3. Inicie a recepção no app Android.
4. Selecione **USB** no Linux e inicie a transmissão. O app cria e remove automaticamente o encaminhamento ADB TCP `50006` (computador) para `50005` (telefone).

Se houver vários dispositivos ADB ligados, deixe apenas o telefone pretendido ligado durante a transmissão.

Se espelhar o telefone com `scrcpy` durante a transmissão, use `scrcpy --no-audio` para evitar que o áudio do Android seja desviado de volta para o computador.
