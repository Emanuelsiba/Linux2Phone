package com.linux2phone;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioPlaybackCaptureConfiguration;
import android.media.AudioRecord;
import android.media.MediaCodec;
import android.media.MediaFormat;
import android.media.projection.MediaProjection;
import android.media.projection.MediaProjectionManager;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;
import android.util.Log;

import java.io.IOException;
import java.io.OutputStream;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.security.SecureRandom;
import java.util.concurrent.atomic.AtomicBoolean;

public final class AudioCaptureService extends Service {
    static final String ACTION_START = "com.linux2phone.action.START_CAPTURE";
    static final String ACTION_STOP = "com.linux2phone.action.STOP_CAPTURE";
    static final String ACTION_STATUS = "com.linux2phone.action.CAPTURE_STATUS";
    static final String EXTRA_RESULT_CODE = "resultCode";
    static final String EXTRA_RESULT_DATA = "resultData";
    static final String EXTRA_TRANSPORT = "transport";
    static final String EXTRA_HOST = "host";
    static final String EXTRA_VOLUME = "volume";

    private static final String TAG = "AudioCaptureService";
    private static final String CHANNEL_ID = "audio_capture";
    private static final int NOTIFICATION_ID = 50005;
    private static final int PORT = 50005;
    private static final int SAMPLE_RATE = 48000;
    private static final int CHANNELS = 2;
    private static final int FRAME_SAMPLES = SAMPLE_RATE / 50 * CHANNELS;
    private static final int HEADER_SIZE = 28;
    private static final int MAX_OPUS_PAYLOAD = 1275;
    private static final int MAGIC = 0x4C325048;

    private volatile boolean running;
    private volatile AudioRecord audioRecord;
    private volatile DatagramSocket udpSocket;
    private volatile Socket tcpSocket;
    private volatile MediaProjection projection;
    private final AtomicBoolean stopping = new AtomicBoolean(false);
    private Thread captureThread;
    private PowerManager.WakeLock wakeLock;

    @Override
    public void onCreate() {
        super.onCreate();
        createNotificationChannel();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent == null || ACTION_STOP.equals(intent.getAction())) {
            stopCapture();
            return START_NOT_STICKY;
        }
        if (!ACTION_START.equals(intent.getAction()) || running) {
            return START_NOT_STICKY;
        }

        stopping.set(false);
        try {
            startForegroundCompat();
            MediaProjectionManager manager =
                    getSystemService(MediaProjectionManager.class);
            Intent resultData = intent.getParcelableExtra(
                    EXTRA_RESULT_DATA, Intent.class);
            projection = manager.getMediaProjection(
                    intent.getIntExtra(EXTRA_RESULT_CODE, 0), resultData);
            if (projection == null) {
                throw new IllegalStateException(
                        "A autorização de captura de áudio não foi concedida.");
            }
            projection.registerCallback(new MediaProjection.Callback() {
                @Override
                public void onStop() {
                    stopCapture();
                }
            }, new Handler(Looper.getMainLooper()));

            running = true;
            PowerManager powerManager = getSystemService(PowerManager.class);
            wakeLock = powerManager.newWakeLock(
                    PowerManager.PARTIAL_WAKE_LOCK, "Linux2Phone:AudioCapture");
            wakeLock.acquire();

            String transport = intent.getStringExtra(EXTRA_TRANSPORT);
            String host = intent.getStringExtra(EXTRA_HOST);
            int volume = intent.getIntExtra(EXTRA_VOLUME, 80);
            captureThread = new Thread(
                    () -> captureAndSend(transport, host, volume),
                    "Linux2Phone-AudioCapture");
            captureThread.start();
        } catch (RuntimeException exception) {
            Log.e(TAG, "Failed to start audio capture", exception);
            sendStatus("Não foi possível iniciar a captura: "
                    + exception.getMessage());
            stopCapture();
        }
        return START_NOT_STICKY;
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public void onDestroy() {
        stopCapture();
        super.onDestroy();
    }

    private void startForegroundCompat() {
        Notification notification = buildNotification();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            startForeground(
                    NOTIFICATION_ID,
                    notification,
                    ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION);
        } else {
            startForeground(NOTIFICATION_ID, notification);
        }
    }

    private Notification buildNotification() {
        return new Notification.Builder(this, CHANNEL_ID)
                .setContentTitle("Linux2Phone")
                .setContentText("A transmitir áudio do telefone")
                .setSmallIcon(android.R.drawable.ic_media_play)
                .setOngoing(true)
                .build();
    }

    private void createNotificationChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            NotificationChannel channel = new NotificationChannel(
                    CHANNEL_ID,
                    "Captura de áudio",
                    NotificationManager.IMPORTANCE_LOW);
            getSystemService(NotificationManager.class)
                    .createNotificationChannel(channel);
        }
    }

    private void captureAndSend(String transport, String host, int volume) {
        MediaCodec encoder = null;
        AudioRecord recorder = null;
        try (AudioSink sink = createAudioSink(transport, host)) {
            AudioPlaybackCaptureConfiguration captureConfig =
                    new AudioPlaybackCaptureConfiguration.Builder(projection)
                            .addMatchingUsage(AudioAttributes.USAGE_MEDIA)
                            .addMatchingUsage(AudioAttributes.USAGE_GAME)
                            .build();
            AudioFormat audioFormat = new AudioFormat.Builder()
                    .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                    .setSampleRate(SAMPLE_RATE)
                    .setChannelMask(AudioFormat.CHANNEL_IN_STEREO)
                    .build();
            int minimumBufferSize = AudioRecord.getMinBufferSize(
                    SAMPLE_RATE,
                    AudioFormat.CHANNEL_IN_STEREO,
                    AudioFormat.ENCODING_PCM_16BIT);
            if (minimumBufferSize <= 0) {
                throw new IllegalStateException(
                        "O telefone não suporta captura PCM estéreo a 48 kHz.");
            }
            recorder = new AudioRecord.Builder()
                    .setAudioFormat(audioFormat)
                    .setBufferSizeInBytes(Math.max(
                            minimumBufferSize, FRAME_SAMPLES * 2 * 4))
                    .setAudioPlaybackCaptureConfig(captureConfig)
                    .build();
            if (recorder.getState() != AudioRecord.STATE_INITIALIZED) {
                throw new IllegalStateException(
                        "Não foi possível inicializar a captura de áudio.");
            }
            audioRecord = recorder;

            MediaFormat encoderFormat = MediaFormat.createAudioFormat(
                    "audio/opus", SAMPLE_RATE, CHANNELS);
            encoderFormat.setInteger(MediaFormat.KEY_BIT_RATE, 128000);
            encoderFormat.setInteger(MediaFormat.KEY_MAX_INPUT_SIZE, FRAME_SAMPLES * 2);
            encoder = MediaCodec.createEncoderByType("audio/opus");
            encoder.configure(
                    encoderFormat, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE);
            encoder.start();

            recorder.startRecording();
            sendStatus("A transmitir a reprodução do telefone para "
                    + sink.description() + ".");
            encodeLoop(recorder, encoder, sink, volume);
        } catch (IOException | RuntimeException exception) {
            if (running) {
                Log.e(TAG, "Audio capture or transmission failed", exception);
                sendStatus("Erro no Server: " + exception.getMessage());
            }
        } finally {
            running = false;
            audioRecord = null;
            if (recorder != null) {
                if (recorder.getRecordingState() == AudioRecord.RECORDSTATE_RECORDING) {
                    recorder.stop();
                }
                recorder.release();
            }
            if (encoder != null) {
                try {
                    encoder.stop();
                } catch (IllegalStateException exception) {
                    Log.w(TAG, "Opus encoder was already stopped", exception);
                }
                encoder.release();
            }
            stopSelf();
        }
    }

    private AudioSink createAudioSink(String transport, String host)
            throws IOException {
        if ("USB".equals(transport)) {
            Socket socket = new Socket();
            socket.connect(new InetSocketAddress("127.0.0.1", PORT), 5000);
            socket.setTcpNoDelay(true);
            tcpSocket = socket;
            return new AudioSink(socket, null, null, "USB via ADB");
        }

        if (host == null || host.trim().isEmpty()) {
            throw new IllegalArgumentException("Introduza o IP do Linux.");
        }
        InetAddress address = InetAddress.getByName(host.trim());
        DatagramSocket socket = new DatagramSocket();
        udpSocket = socket;
        return new AudioSink(null, socket, address, address.getHostAddress());
    }

    private void encodeLoop(
            AudioRecord recorder,
            MediaCodec encoder,
            AudioSink sink,
            int volume) throws IOException {
        short[] samples = new short[FRAME_SAMPLES];
        ByteBuffer inputPcm = ByteBuffer.allocateDirect(
                FRAME_SAMPLES * Short.BYTES).order(ByteOrder.LITTLE_ENDIAN);
        MediaCodec.BufferInfo outputInfo = new MediaCodec.BufferInfo();
        long presentationTimeUs = 0;
        int sessionId = new SecureRandom().nextInt();
        int sequenceNumber = 0;
        float volumeScale = Math.max(0, Math.min(100, volume)) / 100.0F;

        while (running) {
            int sampleCount = recorder.read(
                    samples, 0, samples.length, AudioRecord.READ_BLOCKING);
            if (sampleCount < 0) {
                throw new IOException("Falha na leitura do áudio do telefone: "
                        + sampleCount);
            }
            if (sampleCount == 0) {
                continue;
            }

            int inputIndex = encoder.dequeueInputBuffer(10_000);
            if (inputIndex >= 0) {
                ByteBuffer input = encoder.getInputBuffer(inputIndex);
                if (input == null || input.capacity() < sampleCount * Short.BYTES) {
                    encoder.queueInputBuffer(inputIndex, 0, 0, presentationTimeUs, 0);
                    throw new IOException("Buffer PCM do codificador Opus demasiado pequeno.");
                }
                input.clear();
                inputPcm.clear();
                for (int index = 0; index < sampleCount; index++) {
                    int adjusted = Math.round(samples[index] * volumeScale);
                    inputPcm.putShort((short) Math.max(
                            Short.MIN_VALUE, Math.min(Short.MAX_VALUE, adjusted)));
                }
                inputPcm.flip();
                input.put(inputPcm);
                encoder.queueInputBuffer(
                        inputIndex,
                        0,
                        sampleCount * Short.BYTES,
                        presentationTimeUs,
                        0);
                presentationTimeUs += sampleCount
                        * 1_000_000L / (SAMPLE_RATE * CHANNELS);
            }

            int outputIndex;
            while ((outputIndex = encoder.dequeueOutputBuffer(outputInfo, 0)) >= 0) {
                if (outputInfo.size > 0
                        && (outputInfo.flags & MediaCodec.BUFFER_FLAG_CODEC_CONFIG) == 0) {
                    ByteBuffer output = encoder.getOutputBuffer(outputIndex);
                    if (output != null) {
                        output.position(outputInfo.offset);
                        output.limit(outputInfo.offset + outputInfo.size);
                        byte[] payload = new byte[outputInfo.size];
                        output.get(payload);
                        if (payload.length > MAX_OPUS_PAYLOAD) {
                            throw new IOException("Pacote Opus excede o limite UDP.");
                        }
                        sink.send(createPacket(
                                sessionId, sequenceNumber++, payload));
                    }
                }
                encoder.releaseOutputBuffer(outputIndex, false);
            }
        }
    }

    private byte[] createPacket(int sessionId, int sequenceNumber, byte[] payload) {
        ByteBuffer packet = ByteBuffer.allocate(HEADER_SIZE + payload.length)
                .order(ByteOrder.LITTLE_ENDIAN);
        packet.putInt(MAGIC);
        packet.putInt(sessionId);
        packet.putInt(sequenceNumber);
        packet.putLong(System.nanoTime() / 1000L);
        packet.putInt(payload.length);
        packet.putInt(1);
        packet.put(payload);
        return packet.array();
    }

    private void sendStatus(String status) {
        Intent update = new Intent(ACTION_STATUS)
                .setPackage(getPackageName())
                .putExtra("status", status);
        sendBroadcast(update);
    }

    private void stopCapture() {
        if (!stopping.compareAndSet(false, true)) {
            return;
        }
        running = false;
        AudioRecord recorder = audioRecord;
        if (recorder != null
                && recorder.getRecordingState() == AudioRecord.RECORDSTATE_RECORDING) {
            recorder.stop();
        }
        DatagramSocket currentUdp = udpSocket;
        udpSocket = null;
        if (currentUdp != null) {
            currentUdp.close();
        }
        Socket currentTcp = tcpSocket;
        tcpSocket = null;
        if (currentTcp != null) {
            try {
                currentTcp.close();
            } catch (IOException exception) {
                Log.w(TAG, "Failed to close TCP audio connection", exception);
            }
        }
        MediaProjection currentProjection = projection;
        projection = null;
        if (currentProjection != null) {
            currentProjection.stop();
        }
        if (wakeLock != null && wakeLock.isHeld()) {
            wakeLock.release();
            wakeLock = null;
        }
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
    }

    private final class AudioSink implements AutoCloseable {
        private final Socket tcp;
        private final DatagramSocket udp;
        private final InetAddress address;
        private final String sinkDescription;
        private final OutputStream output;

        AudioSink(
                Socket tcp,
                DatagramSocket udp,
                InetAddress address,
                String sinkDescription) throws IOException {
            this.tcp = tcp;
            this.udp = udp;
            this.address = address;
            this.sinkDescription = sinkDescription;
            this.output = tcp != null ? tcp.getOutputStream() : null;
        }

        String description() {
            return sinkDescription;
        }

        void send(byte[] packet) throws IOException {
            if (tcp != null) {
                output.write(packet);
                output.flush();
            } else {
                udp.send(new DatagramPacket(packet, packet.length, address, PORT));
            }
        }

        @Override
        public void close() {
            if (udp != null) {
                udp.close();
                udpSocket = null;
            }
            if (tcp != null) {
                try {
                    tcp.close();
                } catch (IOException exception) {
                    Log.w(TAG, "Failed to close TCP audio connection", exception);
                }
                tcpSocket = null;
            }
        }
    }
}
