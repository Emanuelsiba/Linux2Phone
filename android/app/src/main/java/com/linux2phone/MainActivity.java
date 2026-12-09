package com.linux2phone;

import android.app.Activity;
import android.graphics.Color;
import android.os.Bundle;
import android.view.Gravity;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

public final class MainActivity extends Activity {
    private AudioReceiver receiver;
    private TextView statusView;
    private TextView ipView;
    private Button toggleButton;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        buildInterface();
        receiver = new AudioReceiver(this::showStatus);
    }

    @Override
    protected void onDestroy() {
        if (receiver != null) {
            receiver.stop();
        }
        super.onDestroy();
    }

    private void buildInterface() {
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setGravity(Gravity.CENTER);
        layout.setPadding(32, 32, 32, 32);
        layout.setBackgroundColor(Color.rgb(16, 19, 26));

        TextView title = new TextView(this);
        title.setText("Linux2Phone");
        title.setTextColor(Color.WHITE);
        title.setTextSize(28);
        title.setGravity(Gravity.CENTER);
        layout.addView(title, matchWrap());

        TextView subtitle = new TextView(this);
        subtitle.setText("Receptor de áudio");
        subtitle.setTextColor(Color.rgb(155, 165, 180));
        subtitle.setTextSize(16);
        subtitle.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams subtitleParams = matchWrap();
        subtitleParams.topMargin = 8;
        layout.addView(subtitle, subtitleParams);

        statusView = new TextView(this);
        statusView.setText("Pronto para receber na porta UDP 50005.");
        statusView.setTextColor(Color.rgb(220, 226, 235));
        statusView.setTextSize(16);
        statusView.setGravity(Gravity.CENTER);
        statusView.setPadding(12, 32, 12, 32);
        layout.addView(statusView, matchWrap());

        ipView = new TextView(this);
        ipView.setTextColor(Color.rgb(155, 165, 180));
        ipView.setTextSize(14);
        ipView.setGravity(Gravity.CENTER);
        ipView.setVisibility(ViewGroup.GONE);
        layout.addView(ipView, matchWrap());

        toggleButton = new Button(this);
        toggleButton.setText("Iniciar recepção");
        toggleButton.setOnClickListener(view -> toggleReceiver());
        LinearLayout.LayoutParams buttonParams = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
        buttonParams.topMargin = 24;
        layout.addView(toggleButton, buttonParams);

        TextView hint = new TextView(this);
        hint.setText("Recebe por Wi-Fi ou USB via ADB. Para USB, ligue o cabo e autorize a depuração USB neste computador.");
        hint.setTextColor(Color.rgb(155, 165, 180));
        hint.setTextSize(14);
        hint.setGravity(Gravity.CENTER);
        hint.setPadding(8, 24, 8, 0);
        layout.addView(hint, matchWrap());

        setContentView(layout);
    }

    private LinearLayout.LayoutParams matchWrap() {
        return new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    private void toggleReceiver() {
        if (receiver.isRunning()) {
            receiver.stop();
            toggleButton.setText("Iniciar recepção");
            statusView.setText("Recepção interrompida.");
            ipView.setVisibility(ViewGroup.GONE);
        } else {
            try {
                receiver.start();
                ipView.setText(receiver.getIpAddressSummary());
                ipView.setVisibility(ViewGroup.VISIBLE);
                toggleButton.setText("Parar recepção");
            } catch (IllegalStateException exception) {
                showStatus(exception.getMessage());
            }
        }
    }

    private void showStatus(String status) {
        runOnUiThread(() -> {
            statusView.setText(status);
            if (receiver != null && !receiver.isRunning()) {
                toggleButton.setText("Iniciar recepção");
            }
        });
    }
}
