package com.example.myapp.ui.fragments;

import android.content.res.ColorStateList;
import android.view.LayoutInflater;
import android.view.ViewGroup;

import androidx.annotation.NonNull;
import androidx.core.content.ContextCompat;
import androidx.recyclerview.widget.DiffUtil;
import androidx.recyclerview.widget.ListAdapter;

import com.example.myapp.R;
import com.example.myapp.databinding.ItemDeviceBinding;
import com.example.myapp.domain.model.DeviceStatus;

import java.util.Objects;

/**
 * Adapter hiển thị danh sách thiết bị thật từ ThingsBoard và cho phép chọn thiết bị đang theo dõi.
 */
public class DeviceAdapter extends ListAdapter<DeviceStatus, DeviceAdapter.DeviceViewHolder> {

    public interface OnDeviceClickListener {
        void onDeviceClick(DeviceStatus device);
    }

    private final OnDeviceClickListener clickListener;
    private String activeDeviceId;

    private static final DiffUtil.ItemCallback<DeviceStatus> DIFF_CALLBACK =
            new DiffUtil.ItemCallback<DeviceStatus>() {
                @Override
                public boolean areItemsTheSame(@NonNull DeviceStatus oldItem,
                                               @NonNull DeviceStatus newItem) {
                    if (oldItem.getDeviceId() != null && !oldItem.getDeviceId().isEmpty()
                            && newItem.getDeviceId() != null && !newItem.getDeviceId().isEmpty()) {
                        return oldItem.getDeviceId().equals(newItem.getDeviceId());
                    }
                    return Objects.equals(oldItem.getName(), newItem.getName());
                }

                @Override
                public boolean areContentsTheSame(@NonNull DeviceStatus oldItem,
                                                  @NonNull DeviceStatus newItem) {
                    return Objects.equals(oldItem.getName(), newItem.getName())
                            && Objects.equals(oldItem.getLabel(), newItem.getLabel())
                            && oldItem.getBattery() == newItem.getBattery()
                            && oldItem.isActive() == newItem.isActive()
                            && oldItem.getLatitude() == newItem.getLatitude()
                            && oldItem.getLongitude() == newItem.getLongitude();
                }
            };

    public DeviceAdapter(OnDeviceClickListener clickListener) {
        super(DIFF_CALLBACK);
        this.clickListener = clickListener;
    }

    public void setActiveDeviceId(String activeDeviceId) {
        if (!Objects.equals(this.activeDeviceId, activeDeviceId)) {
            this.activeDeviceId = activeDeviceId;
            notifyDataSetChanged();
        }
    }

    @NonNull
    @Override
    public DeviceViewHolder onCreateViewHolder(@NonNull ViewGroup parent, int viewType) {
        ItemDeviceBinding binding = ItemDeviceBinding.inflate(
                LayoutInflater.from(parent.getContext()), parent, false);
        return new DeviceViewHolder(binding);
    }

    @Override
    public void onBindViewHolder(@NonNull DeviceViewHolder holder, int position) {
        DeviceStatus item = getItem(position);
        boolean isSelected = activeDeviceId != null
                && !activeDeviceId.isEmpty()
                && activeDeviceId.equals(item.getDeviceId());
        holder.bind(item, isSelected, clickListener);
    }

    static class DeviceViewHolder extends androidx.recyclerview.widget.RecyclerView.ViewHolder {
        private final ItemDeviceBinding binding;

        public DeviceViewHolder(ItemDeviceBinding binding) {
            super(binding.getRoot());
            this.binding = binding;
        }

        public void bind(DeviceStatus device, boolean isSelected, OnDeviceClickListener clickListener) {
            binding.tvDeviceName.setText(device.getDisplayName());

            int batteryPct = device.getBattery();
            if (batteryPct < 0) {
                binding.tvBatteryPercent.setText("--%");
                int neutralColor = ContextCompat.getColor(itemView.getContext(), R.color.text_secondary);
                binding.ivBattery.setImageTintList(ColorStateList.valueOf(neutralColor));
                binding.tvBatteryPercent.setTextColor(neutralColor);
            } else {
                binding.tvBatteryPercent.setText(batteryPct + "%");
                int batteryIconColor;
                if (batteryPct >= 50) {
                    batteryIconColor = ContextCompat.getColor(itemView.getContext(), R.color.agri_primary_green);
                } else if (batteryPct >= 20) {
                    batteryIconColor = ContextCompat.getColor(itemView.getContext(), R.color.agri_tertiary_yellow);
                } else {
                    batteryIconColor = ContextCompat.getColor(itemView.getContext(), R.color.agri_error_red);
                }
                binding.ivBattery.setImageTintList(ColorStateList.valueOf(batteryIconColor));
                binding.tvBatteryPercent.setTextColor(batteryIconColor);
            }

            if (device.isActive()) {
                int activeGreen = ContextCompat.getColor(itemView.getContext(), R.color.agri_primary_green);
                int activeBg = ContextCompat.getColor(itemView.getContext(), R.color.accent_green_light);

                binding.tvStatusText.setText(isSelected ? "Đang hoạt động • Đang chọn" : "Đang hoạt động");
                binding.tvStatusText.setTextColor(activeGreen);
                binding.chipStatusWrapper.setBackgroundTintList(ColorStateList.valueOf(activeBg));
                binding.viewChipDot.setBackgroundTintList(ColorStateList.valueOf(activeGreen));
                binding.ivDeviceIcon.setImageTintList(ColorStateList.valueOf(activeGreen));
                binding.cardIconBg.setCardBackgroundColor(activeBg);
            } else {
                int errorRed = ContextCompat.getColor(itemView.getContext(), R.color.agri_error_red);
                int errorBg = ContextCompat.getColor(itemView.getContext(), R.color.accent_red_light);

                binding.tvStatusText.setText(isSelected ? "Ngoại tuyến • Đang chọn" : "Ngoại tuyến");
                binding.tvStatusText.setTextColor(errorRed);
                binding.chipStatusWrapper.setBackgroundTintList(ColorStateList.valueOf(errorBg));
                binding.viewChipDot.setBackgroundTintList(ColorStateList.valueOf(errorRed));
                binding.ivDeviceIcon.setImageTintList(ColorStateList.valueOf(errorRed));
                binding.cardIconBg.setCardBackgroundColor(errorBg);
            }

            if (isSelected) {
                int strokeWidthPx = (int) (2 * itemView.getResources().getDisplayMetrics().density);
                binding.getRoot().setStrokeWidth(strokeWidthPx);
                binding.getRoot().setStrokeColor(ContextCompat.getColor(itemView.getContext(), R.color.agri_primary_green));
            } else {
                binding.getRoot().setStrokeWidth(0);
            }

            binding.getRoot().setOnClickListener(v -> {
                if (clickListener != null) {
                    clickListener.onDeviceClick(device);
                }
            });
        }
    }
}
