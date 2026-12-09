package com.linux2phone;

import android.content.Context;
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioTrack;
import android.media.MediaCodec;
import android.media.MediaFormat;
import android.net.ConnectivityManager;
import android.net.LinkProperties;
import android.net.Network;
import android.util.Log;

import java.io.DataInputStream;
import java.io.EOFException;
import java.io.IOException;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.NetworkInterface;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.SocketException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Enumeration;
import java.util.List;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.function.Consumer;

final class AudioReceiver {
    private static final String TAG = "AudioReceiver";
    private static final int PORT = 50005;
    private static final int MAGIC = 0x4C325048;
    private static final int HEADER_SIZE = 28;
    private static final int MAX_OPUS_PAYLOAD = 1275;
    private static final int SAMPLE_RATE = 48000;
    private static final int CHANNELS = 2;
    private static final int FRAME_SIZE = SAMPLE_RATE / 50;
    private static final long FRAME_DURATION_US = 20000L;

    private final Context context;
    private final Consumer<String> statusCallback;
    private final AtomicBoolean running = new AtomicBoolean(false);
    private volatile DatagramSocket udpSocket;
    private volatile ServerSocket tcpServer;
    private volatile Socket tcpClient;
    private Thread udpWorker;
    private Thread tcpWorker;

    AudioReceiver(Context context, Consumer<String> statusCallback) {
        this.context = context;
        this.statusCallback = statusCallback;
    }

    boolean isRunning() {
        return running.get();
    }

    String getIpAddressSummary() {
        List<InterfaceAddress> addresses = new ArrayList<>();
        try {
            Enumeration<NetworkInterface> interfaces =
                    NetworkInterface.getNetworkInterfaces();
            while (interfaces != null && interfaces.hasMoreElements()) {
                NetworkInterface networkInterface = interfaces.nextElement();
                if (!networkInterface.isUp() || networkInterface.isLoopback()) {
                    continue;
                }

                Enumeration<InetAddress> interfaceAddresses =
                        networkInterface.getInetAddresses();
                while (interfaceAddresses.hasMoreElements()) {
                    InetAddress address = interfaceAddresses.nextElement();
                    if (address instanceof Inet4Address
                            && !address.isLoopbackAddress()
                            && !address.isLinkLocalAddress()) {
                        addresses.add(new InterfaceAddress(
                                networkInterface.getName(),
                                address.getHostAddress()));
                    }
                }
            }
        } catch (SocketException exception) {
            Log.e(TAG, "Failed to get device IP addresses", exception);
            return "IP do telefone indisponível (erro ao consultar a rede).";
        }

        if (addresses.isEmpty()) {
            return "IP do telefone indisponível. Ligue o Wi-Fi ou os dados móveis.";
        }

        InterfaceAddress selected = findHotspotAddress(addresses);
        if (selected == null) {
            String activeInterface = getActiveNetworkInterfaceName();
            selected = findAddressForInterface(addresses, activeInterface);
        }
        if (selected == null) {
            addresses.sort((left, right) ->
                    left.interfaceName.compareTo(right.interfaceName));
            selected = addresses.get(0);
        }
        return "IP para ligar: " + selected.address;
    }

    private InterfaceAddress findHotspotAddress(List<InterfaceAddress> addresses) {
        String[] hotspotNames = {"ap0", "softap0", "swlan0", "wlan1"};
        for (String hotspotName : hotspotNames) {
            InterfaceAddress address =
                    findAddressForInterface(addresses, hotspotName);
            if (address != null) {
                return address;
            }
        }
        return null;
    }

    private InterfaceAddress findAddressForInterface(
            List<InterfaceAddress> addresses, String interfaceName) {
        if (interfaceName == null) {
            return null;
        }
        for (InterfaceAddress address : addresses) {
            if (address.interfaceName.equalsIgnoreCase(interfaceName)) {
                return address;
            }
        }
        return null;
    }

    private String getActiveNetworkInterfaceName() {
        ConnectivityManager connectivityManager =
                context.getSystemService(ConnectivityManager.class);
        if (connectivityManager == null) {
            return null;
        }
        Network activeNetwork = connectivityManager.getActiveNetwork();
        if (activeNetwork == null) {
            return null;
        }
        LinkProperties properties =
                connectivityManager.getLinkProperties(activeNetwork);
        return properties == null ? null : properties.getInterfaceName();
    }

    void start() {
        if (!running.compareAndSet(false, true)) {
            return;
        }

        udpWorker = new Thread(this::udpReceiveLoop, "Linux2Phone-UDP");
        tcpWorker = new Thread(this::tcpAcceptLoop, "Linux2Phone-ADB-TCP");
        udpWorker.start();
        tcpWorker.start();
    }

    void stop() {
        running.set(false);
        DatagramSocket currentUdpSocket = udpSocket;
        if (currentUdpSocket != null) {
            currentUdpSocket.close();
        }
        ServerSocket currentTcpServer = tcpServer;
        if (currentTcpServer != null) {
            try {
                currentTcpServer.close();
            } catch (IOException exception) {
                Log.w(TAG, "Failed to close USB audio server", exception);
            }
        }
        Socket currentTcpClient = tcpClient;
        if (currentTcpClient != null) {
            try {
                currentTcpClient.close();
            } catch (IOException exception) {
                Log.w(TAG, "Failed to close USB audio connection", exception);
            }
        }

        joinWorker(udpWorker);
        joinWorker(tcpWorker);
        udpWorker = null;
        tcpWorker = null;
    }

    private void udpReceiveLoop() {
        PlaybackSession playback = new PlaybackSession("Wi-Fi");
        try (DatagramSocket receiver = new DatagramSocket(null)) {
            udpSocket = receiver;
            receiver.setReuseAddress(true);
            receiver.bind(new InetSocketAddress(PORT));
            receiver.setSoTimeout(500);
            statusCallback.accept("A escutar Wi-Fi e USB via ADB na porta 50005.");

            byte[] packetBytes = new byte[HEADER_SIZE + MAX_OPUS_PAYLOAD];
            while (running.get()) {
                DatagramPacket datagram = new DatagramPacket(
                        packetBytes, packetBytes.length);
                try {
                    receiver.receive(datagram);
                } catch (java.net.SocketTimeoutException ignored) {
                    continue;
                }

                Packet packet = parsePacket(
                        datagram.getData(), datagram.getLength());
                if (packet == null) {
                    continue;
                }
                playback.decode(packet);
            }
        } catch (SocketException exception) {
            if (running.get()) {
                statusCallback.accept("Não foi possível abrir a porta UDP 50005: "
                        + exception.getMessage());
            }
        } catch (IOException | IllegalStateException exception) {
            if (running.get()) {
                Log.e(TAG, "Failed to receive or decode audio", exception);
                statusCallback.accept("Erro ao receber ou descodificar áudio: "
                        + exception);
            }
        } finally {
            udpSocket = null;
            playback.close();
        }
    }

    private void tcpAcceptLoop() {
        try (ServerSocket server = new ServerSocket()) {
            server.setReuseAddress(true);
            server.bind(new InetSocketAddress(PORT), 1);
            tcpServer = server;
            statusCallback.accept("A escutar Wi-Fi e USB via ADB na porta 50005.");

            while (running.get()) {
                Socket client;
                try {
                    client = server.accept();
                } catch (IOException exception) {
                    if (running.get()) {
                        Log.e(TAG, "Failed to accept USB audio connection", exception);
                        statusCallback.accept(
                                "Erro ao aceitar ligação USB via ADB: "
                                        + exception.getMessage());
                    }
                    break;
                }

                if (!running.get()) {
                    client.close();
                    break;
                }

                client.setTcpNoDelay(true);
                tcpClient = client;
                statusCallback.accept("Ligação USB via ADB estabelecida.");
                receiveTcpClient(client);
                tcpClient = null;
            }
        } catch (IOException | IllegalStateException exception) {
            if (running.get()) {
                Log.e(TAG, "Failed to open USB audio server", exception);
                statusCallback.accept("Erro no servidor USB/ADB: "
                        + exception.getMessage());
            }
        } finally {
            tcpServer = null;
            Socket currentClient = tcpClient;
            tcpClient = null;
            if (currentClient != null) {
                try {
                    currentClient.close();
                } catch (IOException exception) {
                    Log.w(TAG, "Failed to close USB audio connection", exception);
                }
            }
        }
    }

    private void receiveTcpClient(Socket client) {
        PlaybackSession playback = new PlaybackSession("USB via ADB");
        try (DataInputStream input = new DataInputStream(client.getInputStream())) {
            while (running.get()) {
                playback.decode(readTcpPacket(input));
            }
        } catch (EOFException exception) {
            if (running.get()) {
                statusCallback.accept(
                        "Ligação USB terminada; à espera de reconexão ADB.");
            }
        } catch (IOException | IllegalStateException exception) {
            if (running.get()) {
                Log.e(TAG, "Failed to receive USB audio", exception);
                statusCallback.accept("Erro ao receber áudio USB: "
                        + exception.getMessage());
            }
        } finally {
            playback.close();
            try {
                client.close();
            } catch (IOException exception) {
                Log.w(TAG, "Failed to close USB audio connection", exception);
            }
        }
    }

    private Packet readTcpPacket(DataInputStream input) throws IOException {
        byte[] headerBytes = new byte[HEADER_SIZE];
        input.readFully(headerBytes);
        ByteBuffer header = ByteBuffer.wrap(headerBytes)
                .order(ByteOrder.LITTLE_ENDIAN);
        int magic = header.getInt();
        int sessionId = header.getInt();
        int sequence = header.getInt();
        header.getLong();
        int payloadSize = header.getInt();
        int codec = header.getInt();
        if (magic != MAGIC
                || codec != 1
                || payloadSize <= 0
                || payloadSize > MAX_OPUS_PAYLOAD) {
            throw new IOException("Cabeçalho de áudio USB inválido.");
        }

        byte[] packetBytes = Arrays.copyOf(
                headerBytes, HEADER_SIZE + payloadSize);
        input.readFully(packetBytes, HEADER_SIZE, payloadSize);
        return new Packet(packetBytes, sessionId, sequence, payloadSize);
    }

    private Packet parsePacket(byte[] bytes, int length) {
        if (length < HEADER_SIZE || length > HEADER_SIZE + MAX_OPUS_PAYLOAD) {
            return null;
        }

        ByteBuffer header = ByteBuffer.wrap(bytes, 0, length)
                .order(ByteOrder.LITTLE_ENDIAN);
        int magic = header.getInt();
        int sessionId = header.getInt();
        int sequence = header.getInt();
        header.getLong();
        int payloadSize = header.getInt();
        int codec = header.getInt();

        if (magic != MAGIC
                || codec != 1
                || payloadSize <= 0
                || payloadSize > MAX_OPUS_PAYLOAD
                || payloadSize != length - HEADER_SIZE) {
            return null;
        }

        return new Packet(bytes, sessionId, sequence, payloadSize);
    }

    private MediaCodec createDecoder() throws IOException {
        MediaFormat format = MediaFormat.createAudioFormat(
                "audio/opus", SAMPLE_RATE, CHANNELS);
        format.setInteger(MediaFormat.KEY_MAX_INPUT_SIZE, MAX_OPUS_PAYLOAD);
        format.setByteBuffer("csd-0", ByteBuffer.wrap(createOpusHead()));
        format.setByteBuffer("csd-1", createLongBuffer(0));
        format.setByteBuffer("csd-2", createLongBuffer(80_000_000L));

        MediaCodec codec = MediaCodec.createDecoderByType("audio/opus");
        codec.configure(format, null, null, 0);
        codec.start();
        return codec;
    }

    private ByteBuffer createLongBuffer(long value) {
        ByteBuffer buffer = ByteBuffer.allocate(Long.BYTES)
                .order(ByteOrder.nativeOrder());
        buffer.putLong(value);
        buffer.flip();
        return buffer;
    }

    private byte[] createOpusHead() {
        return new byte[] {
                'O', 'p', 'u', 's', 'H', 'e', 'a', 'd',
                1, 2,
                0, 0,
                (byte) 0x80, (byte) 0xBB, 0, 0,
                0, 0,
                0
        };
    }

    private AudioTrack createAudioTrack() {
        int channelMask = AudioFormat.CHANNEL_OUT_STEREO;
        int bufferSize = AudioTrack.getMinBufferSize(
                SAMPLE_RATE, channelMask, AudioFormat.ENCODING_PCM_16BIT);
        if (bufferSize <= 0) {
            throw new IllegalStateException("Formato PCM não suportado pelo dispositivo.");
        }

        AudioTrack track = new AudioTrack.Builder()
                .setAudioAttributes(new AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_MEDIA)
                        .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                        .build())
                .setAudioFormat(new AudioFormat.Builder()
                        .setSampleRate(SAMPLE_RATE)
                        .setChannelMask(channelMask)
                        .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                        .build())
                .setBufferSizeInBytes(Math.max(
                        bufferSize, FRAME_SIZE * CHANNELS * 2 * 2))
                .setPerformanceMode(AudioTrack.PERFORMANCE_MODE_LOW_LATENCY)
                .setTransferMode(AudioTrack.MODE_STREAM)
                .build();
        track.play();
        return track;
    }

    private void decodePacket(
            MediaCodec decoder,
            AudioTrack audioTrack,
            Packet packet,
            long presentationTimeUs) {
        int inputIndex = decoder.dequeueInputBuffer(10000);
        if (inputIndex < 0) {
            return;
        }

        ByteBuffer input = decoder.getInputBuffer(inputIndex);
        if (input == null || input.capacity() < packet.payloadSize) {
            decoder.queueInputBuffer(inputIndex, 0, 0, presentationTimeUs, 0);
            return;
        }
        input.clear();
        input.put(packet.bytes, HEADER_SIZE, packet.payloadSize);
        decoder.queueInputBuffer(
                inputIndex, 0, packet.payloadSize, presentationTimeUs, 0);

        MediaCodec.BufferInfo outputInfo = new MediaCodec.BufferInfo();
        int outputIndex;
        while ((outputIndex = decoder.dequeueOutputBuffer(outputInfo, 0)) >= 0) {
            ByteBuffer output = decoder.getOutputBuffer(outputIndex);
            if (output != null && outputInfo.size > 0) {
                output.position(outputInfo.offset);
                output.limit(outputInfo.offset + outputInfo.size);
                while (output.hasRemaining()) {
                    int written = audioTrack.write(
                            output, output.remaining(), AudioTrack.WRITE_BLOCKING);
                    if (written <= 0) {
                        decoder.releaseOutputBuffer(outputIndex, false);
                        throw new IllegalStateException(
                                "Falha ao reproduzir áudio PCM.");
                    }
                }
            }
            decoder.releaseOutputBuffer(outputIndex, false);
        }
    }

    private void joinWorker(Thread worker) {
        if (worker == null || worker == Thread.currentThread()) {
            return;
        }
        try {
            worker.join(1000);
        } catch (InterruptedException exception) {
            Thread.currentThread().interrupt();
        }
    }

    private void releasePlayback(MediaCodec decoder, AudioTrack audioTrack) {
        if (decoder != null) {
            decoder.release();
        }
        if (audioTrack != null) {
            audioTrack.release();
        }
    }

    private final class PlaybackSession {
        private final String transportName;
        private MediaCodec decoder;
        private AudioTrack audioTrack;
        private int activeSession;
        private int lastSequence;
        private boolean hasSession;
        private long presentationTimeUs;

        PlaybackSession(String transportName) {
            this.transportName = transportName;
        }

        void decode(Packet packet) throws IOException {
            if (!hasSession || packet.sessionId != activeSession) {
                releasePlayback(decoder, audioTrack);
                decoder = createDecoder();
                audioTrack = createAudioTrack();
                activeSession = packet.sessionId;
                lastSequence = packet.sequenceNumber;
                hasSession = true;
                presentationTimeUs = 0;
                statusCallback.accept("Recebendo áudio (" + transportName + ").");
            } else {
                int sequenceDelta = packet.sequenceNumber - lastSequence;
                if (sequenceDelta <= 0) {
                    return;
                }
                lastSequence = packet.sequenceNumber;
            }

            decodePacket(decoder, audioTrack, packet, presentationTimeUs);
            presentationTimeUs += FRAME_DURATION_US;
        }

        void close() {
            releasePlayback(decoder, audioTrack);
            decoder = null;
            audioTrack = null;
        }
    }

    private static final class Packet {
        final byte[] bytes;
        final int sessionId;
        final int sequenceNumber;
        final int payloadSize;

        Packet(byte[] bytes, int sessionId, int sequenceNumber, int payloadSize) {
            this.bytes = bytes;
            this.sessionId = sessionId;
            this.sequenceNumber = sequenceNumber;
            this.payloadSize = payloadSize;
        }
    }

    private static final class InterfaceAddress {
        final String interfaceName;
        final String address;

        InterfaceAddress(String interfaceName, String address) {
            this.interfaceName = interfaceName;
            this.address = address;
        }
    }
}
