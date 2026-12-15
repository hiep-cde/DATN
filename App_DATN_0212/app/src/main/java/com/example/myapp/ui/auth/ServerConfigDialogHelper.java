package com.example.myapp.ui.auth;

import android.content.Context;
import android.util.TypedValue;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import androidx.appcompat.app.AlertDialog;

import com.example.myapp.data.local.SessionManager;
import com.example.myapp.ui.viewmodel.AuthViewModel;

/**
 * Hiển thị hộp thoại cấu hình URL máy chủ ThingsBoard dùng chung cho Login và Register.
 */
final class ServerConfigDialogHelper {

    private ServerConfigDialogHelper() {
    }

    static void show(Context context, AuthViewModel viewModel) {
        int padH = dpToPx(context, 20);
        int padV = dpToPx(context, 12);

        EditText input = new EditText(context);
        input.setText(viewModel.getServerUrl());
        input.setSingleLine(true);
        input.setPadding(dpToPx(context, 14), dpToPx(context, 12), dpToPx(context, 14), dpToPx(context, 12));

        LinearLayout container = new LinearLayout(context);
        container.setOrientation(LinearLayout.VERTICAL);
        container.setPadding(padH, padV, padH, padV);

        TextView tvHint = new TextView(context);
        tvHint.setText("Chọn nhanh hoặc nhập URL máy chủ ThingsBoard:");
        tvHint.setPadding(0, 0, 0, dpToPx(context, 8));
        container.addView(tvHint);
        container.addView(input);

        addPresetButton(context, container, input,
                "Dùng Server Public (ngrok)",
                SessionManager.getDefaultServerUrl());
        addPresetButton(context, container, input,
                "Dùng Cáp USB (127.0.0.1:9090)",
                "http://127.0.0.1:9090/");
        addPresetButton(context, container, input,
                "Dùng Máy Thật Wi-Fi (10.251.50.94:9090)",
                "http://10.251.50.94:9090/");
        addPresetButton(context, container, input,
                "Dùng Máy Ảo Emulator (10.0.2.2:9090)",
                "http://10.0.2.2:9090/");

        ScrollView scrollView = new ScrollView(context);
        scrollView.addView(container);

        new AlertDialog.Builder(context)
                .setTitle("Cấu hình Máy Chủ ThingsBoard")
                .setView(scrollView)
                .setPositiveButton("Lưu", (dialog, which) -> {
                    String url = input.getText().toString().trim();
                    if (viewModel.setServerUrl(url)) {
                        Toast.makeText(context, "Đã lưu Server URL: " + viewModel.getServerUrl(), Toast.LENGTH_SHORT).show();
                    } else {
                        Toast.makeText(context, "URL máy chủ không hợp lệ!", Toast.LENGTH_SHORT).show();
                    }
                })
                .setNegativeButton("Hủy", null)
                .show();
    }

    private static int dpToPx(Context context, int dp) {
        return Math.round(TypedValue.applyDimension(
                TypedValue.COMPLEX_UNIT_DIP,
                dp,
                context.getResources().getDisplayMetrics()));
    }

    private static void addPresetButton(Context context, LinearLayout container, EditText input, String label, String url) {
        Button button = new Button(context, null, com.google.android.material.R.attr.materialButtonOutlinedStyle);
        button.setText(label);
        button.setOnClickListener(v -> input.setText(url));
        container.addView(button);
    }
}
