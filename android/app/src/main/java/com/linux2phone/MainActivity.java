package com.linux2phone;

import android.Manifest;
import android.app.Activity;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.media.projection.MediaProjectionManager;
import android.os.Build;
import android.os.Bundle;
import android.text.InputType;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;

public final class MainActivity extends Activity {
    private static final int REQUEST_MEDIA_PROJECTION = 1001;
    private static final int REQUEST_RECORD_AUDIO = 1002;

    private AudioReceiver receiver;
    private TextView statusView;
    private TextView subtitleView;
    private TextView ipView;
    private TextView volumeView;
    private TextView transportHint;
    private LinearLayout playerPanel;
    private LinearLayout serverPanel;
    private Button playerModeButton;
    private Button serverModeButton;
    private Button playerToggleButton;
    private Button serverToggleButton;
    private Button wifiButton;
    private Button usbButton;
    private EditText targetAddress;
    private SeekBar volumeSeekBar;
    private MediaProjectionManager projectionManager;
    private String appMode = "Player";
    private String connectionMode = "Wi-Fi";
    private boolean serverRunning;
    private boolean statusReceiverRegistered;

    private final BroadcastReceiver captureStatusReceiver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            String status = intent.getStringExtra("status");
            if (status != null) {
                showStatus(status);
                if (status.startsWith("Erro")
                        || status.startsWith("Não foi possível")) {
                    serverRunning = false;
                    updateModeButtons();
                    updateServerButton();
                }
            }
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        receiver = new AudioReceiver(this, this::showStatus);
        projectionManager = getSystemService(MediaProjectionManager.class);
        buildInterface();
        updateModeButtons();
        updateConnectionMode();
    }

    @Override
    protected void onStart() {
        super.onStart();
        IntentFilter filter = new IntentFilter(AudioCaptureService.ACTION_STATUS);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            registerReceiver(captureStatusReceiver, filter, RECEIVER_NOT_EXPORTED);
        } else {
            registerReceiver(captureStatusReceiver, filter);
        }
        statusReceiverRegistered = true;
    }

    @Override
    protected void onStop() {
        if (statusReceiverRegistered) {
            unregisterReceiver(captureStatusReceiver);
            statusReceiverRegistered = false;
        }
        super.onStop();
    }

    @Override
    protected void onDestroy() {
        if (receiver != null) {
            receiver.stop();
        }
        if (serverRunning) {
            stopService(new Intent(this, AudioCaptureService.class));
        }
        super.onDestroy();
    }

    @Override
    public void onRequestPermissionsResult(
            int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode == REQUEST_RECORD_AUDIO) {
            if (grantResults.length > 0
                    && grantResults[0] == PackageManager.PERMISSION_GRANTED) {
                requestMediaProjection();
            } else {
                showStatus("A permissão de áudio é necessária para o modo Server.");
            }
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_MEDIA_PROJECTION) {
            return;
        }
        if (resultCode != RESULT_OK || data == null) {
            showStatus("A captura de áudio foi cancelada.");
            return;
        }

        String host = connectionMode.equals("Wi-Fi")
                ? targetAddress.getText().toString().trim() : "127.0.0.1";
        Intent serviceIntent = new Intent(this, AudioCaptureService.class)
                .setAction(AudioCaptureService.ACTION_START)
                .putExtra(AudioCaptureService.EXTRA_RESULT_CODE, resultCode)
                .putExtra(AudioCaptureService.EXTRA_RESULT_DATA, data)
                .putExtra(AudioCaptureService.EXTRA_TRANSPORT, connectionMode)
                .putExtra(AudioCaptureService.EXTRA_HOST, host)
                .putExtra(AudioCaptureService.EXTRA_VOLUME, volumeSeekBar.getProgress());
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                startForegroundService(serviceIntent);
            } else {
                startService(serviceIntent);
            }
            serverRunning = true;
            updateModeButtons();
            updateServerButton();
            showStatus("A iniciar o Server e a captura de áudio...");
        } catch (RuntimeException exception) {
            showStatus("Não foi possível iniciar o Server: "
                    + exception.getMessage());
        }
    }

    private void buildInterface() {
        ScrollView scrollView = new ScrollView(this);
        scrollView.setFillViewport(true);

        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setGravity(Gravity.CENTER_HORIZONTAL);
        layout.setPadding(32, 32, 32, 32);
        layout.setBackgroundColor(Color.rgb(16, 19, 26));
        scrollView.addView(layout);

        TextView title = new TextView(this);
        title.setText("Linux2Phone");
        title.setTextColor(Color.WHITE);
        title.setTextSize(28);
        title.setGravity(Gravity.CENTER);
        layout.addView(title, matchWrap());

        TextView subtitle = new TextView(this);
        subtitleView = subtitle;
        subtitle.setText("Receber áudio");
        subtitle.setTextColor(Color.rgb(155, 165, 180));
        subtitle.setTextSize(16);
        subtitle.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams subtitleParams = matchWrap();
        subtitleParams.topMargin = 8;
        layout.addView(subtitle, subtitleParams);

        LinearLayout modeRow = new LinearLayout(this);
        modeRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams modeParams = matchWrap();
        modeParams.topMargin = 24;
        layout.addView(modeRow, modeParams);
        playerModeButton = new Button(this);
        playerModeButton.setText("Player");
        playerModeButton.setOnClickListener(view -> selectMode("Player"));
        modeRow.addView(playerModeButton, equalWeight());
        serverModeButton = new Button(this);
        serverModeButton.setText("Server");
        serverModeButton.setOnClickListener(view -> selectMode("Server"));
        modeRow.addView(serverModeButton, equalWeight());

        statusView = new TextView(this);
        statusView.setText("Inativo");
        statusView.setTextColor(Color.rgb(220, 226, 235));
        statusView.setTextSize(16);
        statusView.setGravity(Gravity.CENTER);
        statusView.setPadding(12, 24, 12, 24);
        layout.addView(statusView, matchWrap());

        buildPlayerPanel(layout);
        buildServerPanel(layout);
        setContentView(scrollView);
        showModePanel();
    }

    private void buildPlayerPanel(LinearLayout parent) {
        playerPanel = new LinearLayout(this);
        playerPanel.setOrientation(LinearLayout.VERTICAL);
        parent.addView(playerPanel, matchWrap());

        ipView = new TextView(this);
        ipView.setTextColor(Color.rgb(220, 226, 235));
        ipView.setTextSize(15);
        ipView.setGravity(Gravity.CENTER);
        ipView.setPadding(8, 8, 8, 16);
        ipView.setVisibility(View.GONE);
        playerPanel.addView(ipView, matchWrap());

        playerToggleButton = new Button(this);
        playerToggleButton.setOnClickListener(view -> togglePlayer());
        LinearLayout.LayoutParams buttonParams = matchWrap();
        buttonParams.topMargin = 16;
        playerPanel.addView(playerToggleButton, buttonParams);
        updatePlayerButton();
    }

    private void buildServerPanel(LinearLayout parent) {
        serverPanel = new LinearLayout(this);
        serverPanel.setOrientation(LinearLayout.VERTICAL);
        parent.addView(serverPanel, matchWrap());

        LinearLayout transportRow = new LinearLayout(this);
        transportRow.setOrientation(LinearLayout.HORIZONTAL);
        serverPanel.addView(transportRow, matchWrap());
        wifiButton = new Button(this);
        wifiButton.setText("Wi-Fi");
        wifiButton.setOnClickListener(view -> setConnectionMode("Wi-Fi"));
        transportRow.addView(wifiButton, equalWeight());
        usbButton = new Button(this);
        usbButton.setText("USB");
        usbButton.setOnClickListener(view -> setConnectionMode("USB"));
        transportRow.addView(usbButton, equalWeight());

        targetAddress = new EditText(this);
        targetAddress.setSingleLine(true);
        targetAddress.setHint("IP do Linux (ex.: 192.168.1.25)");
        targetAddress.setInputType(
                InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        LinearLayout.LayoutParams addressParams = matchWrap();
        addressParams.topMargin = 8;
        serverPanel.addView(targetAddress, addressParams);

        transportHint = new TextView(this);
        transportHint.setTextColor(Color.rgb(155, 165, 180));
        transportHint.setTextSize(13);
        transportHint.setGravity(Gravity.CENTER);
        transportHint.setPadding(8, 12, 8, 12);
        serverPanel.addView(transportHint, matchWrap());

        LinearLayout volumeRow = new LinearLayout(this);
        volumeRow.setGravity(Gravity.CENTER_VERTICAL);
        serverPanel.addView(volumeRow, matchWrap());
        TextView volumeLabel = new TextView(this);
        volumeLabel.setText("Volume");
        volumeLabel.setTextColor(Color.WHITE);
        volumeRow.addView(volumeLabel, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        volumeView = new TextView(this);
        volumeView.setTextColor(Color.rgb(155, 165, 180));
        volumeRow.addView(volumeView, wrapWrap());
        volumeSeekBar = new SeekBar(this);
        volumeSeekBar.setMax(100);
        volumeSeekBar.setProgress(80);
        volumeSeekBar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar seekBar, int progress, boolean fromUser) {
                volumeView.setText(progress + "%");
            }

            @Override
            public void onStartTrackingTouch(SeekBar seekBar) {
            }

            @Override
            public void onStopTrackingTouch(SeekBar seekBar) {
            }
        });
        serverPanel.addView(volumeSeekBar, matchWrap());

        TextView captureHint = new TextView(this);
        captureHint.setText("O Android pedirá autorização do sistema para capturar áudio reproduzido por apps compatíveis.");
        captureHint.setTextColor(Color.rgb(155, 165, 180));
        captureHint.setTextSize(13);
        captureHint.setGravity(Gravity.CENTER);
        captureHint.setPadding(8, 12, 8, 12);
        serverPanel.addView(captureHint, matchWrap());

        serverToggleButton = new Button(this);
        serverToggleButton.setOnClickListener(view -> toggleServer());
        LinearLayout.LayoutParams buttonParams = matchWrap();
        buttonParams.topMargin = 16;
        serverPanel.addView(serverToggleButton, buttonParams);
        updateServerButton();
        updateConnectionMode();
    }

    private void selectMode(String mode) {
        if (serverRunning || appMode.equals(mode)) {
            return;
        }
        if (receiver.isRunning()) {
            receiver.stop();
            showStatus("Recepção interrompida.");
        }
        appMode = mode;
        subtitleView.setText(mode.equals("Player")
                ? "Receber áudio" : "Transmitir áudio do telefone");
        statusView.setText("Inativo");
        ipView.setVisibility(View.GONE);
        showModePanel();
        updateModeButtons();
    }

    private void showModePanel() {
        playerPanel.setVisibility(appMode.equals("Player") ? View.VISIBLE : View.GONE);
        serverPanel.setVisibility(appMode.equals("Server") ? View.VISIBLE : View.GONE);
    }

    private void updateModeButtons() {
        boolean canSwitch = !serverRunning;
        playerModeButton.setEnabled(canSwitch);
        serverModeButton.setEnabled(canSwitch);
        playerModeButton.setSelected(appMode.equals("Player"));
        serverModeButton.setSelected(appMode.equals("Server"));
        setButtonColor(playerModeButton, appMode.equals("Player"));
        setButtonColor(serverModeButton, appMode.equals("Server"));
    }

    private void togglePlayer() {
        if (receiver.isRunning()) {
            receiver.stop();
            ipView.setVisibility(View.GONE);
            showStatus("Recepção interrompida.");
        } else {
            receiver.start();
            showStatus("A iniciar o Player...");
        }
        updatePlayerButton();
    }

    private void updatePlayerButton() {
        if (playerToggleButton != null) {
            playerToggleButton.setText(
                    receiver != null && receiver.isRunning()
                            ? "Parar Player" : "Iniciar Player");
        }
    }

    private void setConnectionMode(String mode) {
        if (serverRunning) {
            return;
        }
        connectionMode = mode;
        updateConnectionMode();
    }

    private void updateConnectionMode() {
        if (wifiButton == null) {
            return;
        }
        boolean wifi = connectionMode.equals("Wi-Fi");
        wifiButton.setSelected(wifi);
        usbButton.setSelected(!wifi);
        setButtonColor(wifiButton, wifi);
        setButtonColor(usbButton, !wifi);
        wifiButton.setEnabled(!serverRunning);
        usbButton.setEnabled(!serverRunning);
        targetAddress.setEnabled(!serverRunning);
        targetAddress.setVisibility(wifi ? View.VISIBLE : View.GONE);
        transportHint.setText(wifi
                ? "O telefone e o Linux devem estar na mesma rede Wi-Fi."
                : "Ligue o USB. No Linux, inicie Player em modo USB antes do Server.");
    }

    private void toggleServer() {
        if (serverRunning) {
            stopService(new Intent(this, AudioCaptureService.class));
            serverRunning = false;
            updateModeButtons();
            updateServerButton();
            showStatus("Server interrompido.");
            return;
        }

        if (connectionMode.equals("Wi-Fi")
                && targetAddress.getText().toString().trim().isEmpty()) {
            targetAddress.setError("Introduza o IP do Linux.");
            return;
        }
        if (checkSelfPermission(Manifest.permission.RECORD_AUDIO)
                != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(
                    new String[]{Manifest.permission.RECORD_AUDIO},
                    REQUEST_RECORD_AUDIO);
            return;
        }
        requestMediaProjection();
    }

    private void requestMediaProjection() {
        try {
            startActivityForResult(
                    projectionManager.createScreenCaptureIntent(),
                    REQUEST_MEDIA_PROJECTION);
        } catch (RuntimeException exception) {
            showStatus("Não foi possível pedir autorização de captura: "
                    + exception.getMessage());
        }
    }

    private void updateServerButton() {
        if (serverToggleButton != null) {
            serverToggleButton.setText(
                    serverRunning ? "Parar Server" : "Iniciar Server");
            if (volumeSeekBar != null) {
                volumeSeekBar.setEnabled(!serverRunning);
            }
            updateConnectionMode();
        }
    }

    private void setButtonColor(Button button, boolean selected) {
        button.setBackgroundTintList(ColorStateList.valueOf(selected
                ? Color.rgb(59, 130, 246) : Color.rgb(48, 56, 72)));
        button.setTextColor(Color.WHITE);
    }

    private void showStatus(String status) {
        runOnUiThread(() -> {
            statusView.setText(status);
            if (appMode.equals("Player")) {
                if (status.startsWith("A escutar Wi-Fi")
                        && receiver.isRunning()) {
                    ipView.setText(receiver.getIpAddressSummary()
                            + "\nPorta UDP/TCP 50005");
                    ipView.setVisibility(View.VISIBLE);
                } else if (status.startsWith("Não foi possível abrir a porta")) {
                    ipView.setVisibility(View.GONE);
                }
            }
            updatePlayerButton();
        });
    }

    private LinearLayout.LayoutParams matchWrap() {
        return new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    private LinearLayout.LayoutParams wrapWrap() {
        return new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    private LinearLayout.LayoutParams equalWeight() {
        return new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
    }
}
