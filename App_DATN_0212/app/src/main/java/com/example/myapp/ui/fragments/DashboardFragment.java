package com.example.myapp.ui.fragments;

import android.os.Bundle;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Toast;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.appcompat.app.AlertDialog;
import androidx.core.content.ContextCompat;
import androidx.fragment.app.Fragment;
import androidx.lifecycle.ViewModelProvider;

import com.example.myapp.R;
import com.example.myapp.data.local.SessionManager;
import com.example.myapp.databinding.FragmentDashboardBinding;
import com.example.myapp.databinding.ItemSensorCardBinding;
import com.example.myapp.domain.model.DeviceStatus;
import com.example.myapp.domain.model.SensorData;
import com.example.myapp.ui.viewmodel.DashboardViewModel;
import com.google.android.material.snackbar.Snackbar;

import java.text.DecimalFormat;
import java.text.DecimalFormatSymbols;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;

public class DashboardFragment extends Fragment {

    private FragmentDashboardBinding binding;
    private DashboardViewModel viewModel;
    private final List<DeviceStatus> cachedDevices = new ArrayList<>();
    private final DecimalFormat decimalFormat =
            new DecimalFormat("#.##", DecimalFormatSymbols.getInstance(Locale.US));

    @Nullable
    @Override
    public View onCreateView(@NonNull LayoutInflater inflater, @Nullable ViewGroup container, @Nullable Bundle savedInstanceState) {
        binding = FragmentDashboardBinding.inflate(inflater, container, false);
        return binding.getRoot();
    }

    @Override
    public void onViewCreated(@NonNull View view, @Nullable Bundle savedInstanceState) {
        super.onViewCreated(view, savedInstanceState);

        viewModel = new ViewModelProvider(this).get(DashboardViewModel.class);

        setupCardStyles();
        observeViewModel();

        viewModel.refreshDevices();
        viewModel.startAutoRefresh(5000);

        binding.tvSubtitleHeader.setOnClickListener(v -> showDevicePickerDialog());

        binding.chipStatus.setOnClickListener(v -> {
            viewModel.refreshDevices();
            viewModel.refreshData();
            Toast.makeText(requireContext(), "Đang đồng bộ dữ liệu mới nhất...", Toast.LENGTH_SHORT).show();
        });

        binding.btnLogout.setOnClickListener(v -> {
            if (getActivity() instanceof com.example.myapp.MainActivity) {
                ((com.example.myapp.MainActivity) getActivity()).performLogout();
            }
        });
    }

    @Override
    public void onResume() {
        super.onResume();
        if (viewModel != null) {
            viewModel.startAutoRefresh(5000);
        }
    }

    @Override
    public void onPause() {
        super.onPause();
        if (viewModel != null) {
            viewModel.stopAutoRefresh();
        }
    }

    private void setupCardStyles() {
        setupCard(binding.cardHumidity, "Độ ẩm đất", "%", R.drawable.ic_humidity, R.color.agri_secondary_blue, R.color.accent_blue_light);
        setupCard(binding.cardPh, "Độ pH", "pH", R.drawable.ic_ph, R.color.agri_tertiary_yellow, R.color.accent_yellow_light);
        setupCard(binding.cardWaterLevel, "Mực nước", "cm", R.drawable.ic_humidity, R.color.agri_secondary_blue, R.color.accent_blue_light);
        setupCard(binding.cardTemp, "Nhiệt độ", "°C", R.drawable.ic_temp, R.color.agri_error_red, R.color.accent_red_light);
        setupCard(binding.cardN, "Nitơ (N)", "mg/kg", R.drawable.ic_nutrient, R.color.agri_primary_green, R.color.accent_green_light);
        setupCard(binding.cardP, "Photpho (P)", "mg/kg", R.drawable.ic_nutrient, R.color.agri_primary_green, R.color.accent_green_light);
        setupCard(binding.cardK, "Kali (K)", "mg/kg", R.drawable.ic_nutrient, R.color.agri_primary_green, R.color.accent_green_light);
        setupCard(binding.cardEc, "Độ mặn EC", "mS/cm", R.drawable.ic_dot_indicator, R.color.agri_teal, R.color.accent_teal_light);
    }

    private void setupCard(ItemSensorCardBinding cardBinding, String label, String unit, int iconRes, int colorRes, int bgColorRes) {
        cardBinding.tvLabel.setText(label);
        cardBinding.tvUnit.setText(unit);
        cardBinding.ivSensorIcon.setImageResource(iconRes);

        cardBinding.viewIndicator.setBackgroundResource(R.drawable.bg_sensor_icon_circle);
        cardBinding.viewIndicator.setBackgroundTintList(ContextCompat.getColorStateList(requireContext(), bgColorRes));
        cardBinding.ivSensorIcon.setImageTintList(ContextCompat.getColorStateList(requireContext(), colorRes));
    }

    private void observeViewModel() {
        viewModel.isLoading().observe(getViewLifecycleOwner(), isLoading -> {
            if (isLoading && binding.scrollView.getVisibility() != View.VISIBLE) {
                binding.progressBar.setVisibility(View.VISIBLE);
                binding.scrollView.setVisibility(View.GONE);
            } else {
                binding.progressBar.setVisibility(View.GONE);
                binding.scrollView.setVisibility(View.VISIBLE);
            }
        });

        viewModel.getDevices().observe(getViewLifecycleOwner(), devices -> {
            cachedDevices.clear();
            if (devices != null) {
                cachedDevices.addAll(devices);
            }
        });

        viewModel.getActiveDeviceName().observe(getViewLifecycleOwner(), deviceName -> {
            if (binding == null) return;
            if (deviceName != null && !deviceName.trim().isEmpty()) {
                binding.tvSubtitleHeader.setText("Thiết bị: " + deviceName + " ▾");
            } else {
                binding.tvSubtitleHeader.setText("Chạm để chọn thiết bị ▾");
            }
        });

        viewModel.getActiveDeviceOnlineState().observe(getViewLifecycleOwner(), isOnline -> {
            updateStatusChip(Boolean.TRUE.equals(isOnline));
        });

        viewModel.getSensorData().observe(getViewLifecycleOwner(), this::updateUI);

        viewModel.getErrorMessage().observe(getViewLifecycleOwner(), error -> {
            if (error != null && !error.isEmpty()) {
                updateStatusChip(false);
                Snackbar.make(binding.getRoot(), error, Snackbar.LENGTH_LONG)
                        .setBackgroundTint(ContextCompat.getColor(requireContext(), R.color.agri_tertiary_yellow))
                        .setTextColor(ContextCompat.getColor(requireContext(), R.color.text_primary))
                        .show();
            }
        });
    }

    private void showDevicePickerDialog() {
        if (getContext() == null) return;
        if (cachedDevices.isEmpty()) {
            viewModel.refreshDevices();
            Toast.makeText(requireContext(), "Đang tải danh sách thiết bị từ server...", Toast.LENGTH_SHORT).show();
            return;
        }

        String currentDeviceId = SessionManager.getInstance(requireContext()).getActiveDeviceId();
        String[] labels = new String[cachedDevices.size()];
        int checkedIndex = -1;
        for (int i = 0; i < cachedDevices.size(); i++) {
            DeviceStatus device = cachedDevices.get(i);
            String stateLabel = device.isActive() ? "Đang hoạt động" : "Ngoại tuyến";
            labels[i] = device.getDisplayName() + "\n[" + stateLabel + "]";
            if (currentDeviceId != null && currentDeviceId.equals(device.getDeviceId())) {
                checkedIndex = i;
            }
        }

        new AlertDialog.Builder(requireContext())
                .setTitle("Chọn thiết bị ThingsBoard")
                .setSingleChoiceItems(labels, checkedIndex, (dialog, which) -> {
                    DeviceStatus selected = cachedDevices.get(which);
                    viewModel.selectDevice(selected);
                    Toast.makeText(requireContext(), "Đang theo dõi: " + selected.getDisplayName(), Toast.LENGTH_SHORT).show();
                    dialog.dismiss();
                })
                .setNeutralButton("Làm mới danh sách", (dialog, which) -> {
                    viewModel.refreshDevices();
                    Toast.makeText(requireContext(), "Đang đồng bộ danh sách thiết bị...", Toast.LENGTH_SHORT).show();
                })
                .setNegativeButton("Đóng", null)
                .show();
    }

    private void updateStatusChip(boolean isOnline) {
        if (binding == null || getContext() == null) return;
        if (isOnline) {
            binding.chipStatus.setText("● Trực tuyến");
            binding.chipStatus.setChipBackgroundColorResource(R.color.accent_green_light);
            binding.chipStatus.setTextColor(ContextCompat.getColor(requireContext(), R.color.agri_primary_green));
        } else {
            binding.chipStatus.setText("● Ngoại tuyến");
            binding.chipStatus.setChipBackgroundColorResource(R.color.agri_error_red);
            binding.chipStatus.setTextColor(ContextCompat.getColor(requireContext(), R.color.white));
        }
    }

    private void updateUI(SensorData data) {
        if (binding == null) return;

        if (data == null) {
            binding.cardHumidity.tvValue.setText("--");
            binding.cardPh.tvValue.setText("--");
            binding.cardWaterLevel.tvValue.setText("--");
            binding.cardTemp.tvValue.setText("--");
            binding.cardN.tvValue.setText("--");
            binding.cardP.tvValue.setText("--");
            binding.cardK.tvValue.setText("--");
            binding.cardEc.tvValue.setText("--");
            binding.tvLastUpdate.setText("Chưa có dữ liệu từ thiết bị");
        } else {
            binding.cardHumidity.tvValue.setText(formatValue(data.getHumidity()));
            binding.cardPh.tvValue.setText(formatValue(data.getPhValue()));
            binding.cardWaterLevel.tvValue.setText(formatValue(data.getWaterLevel()));
            binding.cardTemp.tvValue.setText(formatValue(data.getTemperature()));
            binding.cardN.tvValue.setText(formatValue(data.getNitrogen()));
            binding.cardP.tvValue.setText(formatValue(data.getPhosphorus()));
            binding.cardK.tvValue.setText(formatValue(data.getPotassium()));
            binding.cardEc.tvValue.setText(formatValue(data.getEcValue()));

            long ts = data.getTimestamp() > 0 ? data.getTimestamp() : System.currentTimeMillis();
            String timeStr = new SimpleDateFormat("dd/MM HH:mm:ss", Locale.getDefault())
                    .format(new Date(ts));
            binding.tvLastUpdate.setText("Cập nhật: " + timeStr);
        }
    }

    private String formatValue(Double value) {
        return value != null ? decimalFormat.format(value) : "--";
    }

    @Override
    public void onDestroyView() {
        super.onDestroyView();
        if (viewModel != null) {
            viewModel.stopAutoRefresh();
        }
        binding = null;
    }
}
