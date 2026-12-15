package com.example.myapp.ui.fragments;

import android.Manifest;
import android.content.pm.PackageManager;
import android.os.Bundle;
import android.util.Log;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Toast;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.content.ContextCompat;
import androidx.fragment.app.Fragment;
import androidx.lifecycle.ViewModelProvider;
import androidx.recyclerview.widget.LinearLayoutManager;

import com.example.myapp.R;
import com.example.myapp.data.local.SessionManager;
import com.example.myapp.databinding.FragmentDeviceMapBinding;
import com.example.myapp.domain.model.DeviceStatus;
import com.example.myapp.ui.viewmodel.DeviceMapViewModel;
import com.google.android.gms.maps.CameraUpdateFactory;
import com.google.android.gms.maps.GoogleMap;
import com.google.android.gms.maps.OnMapReadyCallback;
import com.google.android.gms.maps.SupportMapFragment;
import com.google.android.gms.maps.model.BitmapDescriptorFactory;
import com.google.android.gms.maps.model.LatLng;
import com.google.android.gms.maps.model.Marker;
import com.google.android.gms.maps.model.MarkerOptions;

import java.util.HashMap;
import java.util.HashSet;
import java.util.Iterator;
import java.util.List;
import java.util.Map;
import java.util.Set;

public class DeviceMapFragment extends Fragment implements OnMapReadyCallback {

    private static final String TAG = "DeviceMapFragment";

    private FragmentDeviceMapBinding binding;
    private DeviceMapViewModel viewModel;
    private DeviceAdapter adapter;
    private GoogleMap mMap;

    private final Map<String, Marker> markerCache = new HashMap<>();

    private static final double BASE_LAT = 10.0451;
    private static final double BASE_LNG = 105.7468;

    @Nullable
    @Override
    public View onCreateView(@NonNull LayoutInflater inflater, @Nullable ViewGroup container,
                             @Nullable Bundle savedInstanceState) {
        binding = FragmentDeviceMapBinding.inflate(inflater, container, false);
        return binding.getRoot();
    }

    @Override
    public void onViewCreated(@NonNull View view, @Nullable Bundle savedInstanceState) {
        super.onViewCreated(view, savedInstanceState);

        adapter = new DeviceAdapter(device -> {
            viewModel.selectDevice(device);
            adapter.setActiveDeviceId(device.getDeviceId());
            if (mMap != null && (device.getLatitude() != 0.0 || device.getLongitude() != 0.0)) {
                mMap.animateCamera(CameraUpdateFactory.newLatLngZoom(
                        new LatLng(device.getLatitude(), device.getLongitude()), 16f));
            }
            Toast.makeText(requireContext(), "Đang theo dõi: " + device.getDisplayName(), Toast.LENGTH_SHORT).show();
        });
        adapter.setActiveDeviceId(SessionManager.getInstance(requireContext()).getActiveDeviceId());

        binding.rvDevices.setLayoutManager(new LinearLayoutManager(getContext()));
        binding.rvDevices.setAdapter(adapter);

        viewModel = new ViewModelProvider(this).get(DeviceMapViewModel.class);
        viewModel.refreshDevices();

        binding.chipDeviceCount.setOnClickListener(v -> {
            viewModel.refreshDevices();
            Toast.makeText(requireContext(), "Đang đồng bộ danh sách thiết bị từ ThingsBoard...", Toast.LENGTH_SHORT).show();
        });

        SupportMapFragment mapFragment = (SupportMapFragment) getChildFragmentManager()
                .findFragmentById(R.id.map_container);
        if (mapFragment != null) {
            mapFragment.getMapAsync(this);
        } else {
            Log.e(TAG, "Không tìm thấy SupportMapFragment với ID map_container");
        }

        // Observe danh sách thiết bị ngay cả khi map chưa tải xong
        observeDeviceListAndSelection();
    }

    @Override
    public void onMapReady(@NonNull GoogleMap googleMap) {
        mMap = googleMap;

        if (ContextCompat.checkSelfPermission(requireContext(), Manifest.permission.ACCESS_FINE_LOCATION)
                == PackageManager.PERMISSION_GRANTED) {
            try {
                mMap.setMyLocationEnabled(true);
            } catch (SecurityException e) {
                Log.e(TAG, "SecurityException khi bật My Location dù đã kiểm tra quyền", e);
            }
        }

        mMap.moveCamera(CameraUpdateFactory.newLatLngZoom(new LatLng(BASE_LAT, BASE_LNG), 15f));

        List<DeviceStatus> currentDevices = viewModel.getDevices().getValue();
        if (currentDevices != null) {
            updateMapMarkersIncremental(currentDevices);
        }
    }

    private void observeDeviceListAndSelection() {
        viewModel.isLoading().observe(getViewLifecycleOwner(), isLoading -> {
            if (binding == null) return;
            binding.progressBar.setVisibility(isLoading ? View.VISIBLE : View.GONE);
            binding.rvDevices.setVisibility(isLoading ? View.INVISIBLE : View.VISIBLE);
        });

        viewModel.getActiveDeviceName().observe(getViewLifecycleOwner(), name -> {
            if (getContext() != null && adapter != null) {
                adapter.setActiveDeviceId(SessionManager.getInstance(requireContext()).getActiveDeviceId());
            }
        });

        viewModel.getDevices().observe(getViewLifecycleOwner(), devices -> {
            if (binding == null) return;
            if (devices != null) {
                binding.chipDeviceCount.setText(devices.size() + " thiết bị");
                adapter.setActiveDeviceId(SessionManager.getInstance(requireContext()).getActiveDeviceId());
                adapter.submitList(devices);
                updateMapMarkersIncremental(devices);
            }
        });
    }

    private void updateMapMarkersIncremental(List<DeviceStatus> devices) {
        if (mMap == null) {
            return;
        }

        Set<String> activeKeys = new HashSet<>();
        boolean shouldAnimateCamera = markerCache.isEmpty();

        for (DeviceStatus device : devices) {
            if (device.getLatitude() == 0.0 && device.getLongitude() == 0.0) {
                Log.d(TAG, "Thiết bị chưa có tọa độ GPS trên server: " + device.getDisplayName());
                continue;
            }

            String markerKey = (device.getDeviceId() != null && !device.getDeviceId().isEmpty())
                    ? device.getDeviceId()
                    : device.getName();
            activeKeys.add(markerKey);

            LatLng position = new LatLng(device.getLatitude(), device.getLongitude());
            float markerColor = device.isActive()
                    ? BitmapDescriptorFactory.HUE_GREEN
                    : BitmapDescriptorFactory.HUE_RED;
            String batteryStr = device.getBattery() >= 0 ? device.getBattery() + "%" : "Chưa báo cáo";
            String snippet = "Pin: " + batteryStr + " — "
                    + (device.isActive() ? "Đang hoạt động" : "Ngoại tuyến");

            Marker existingMarker = markerCache.get(markerKey);
            if (existingMarker != null) {
                existingMarker.setPosition(position);
                existingMarker.setTitle(device.getDisplayName());
                existingMarker.setIcon(BitmapDescriptorFactory.defaultMarker(markerColor));
                existingMarker.setSnippet(snippet);
            } else {
                Marker newMarker = mMap.addMarker(new MarkerOptions()
                        .position(position)
                        .title(device.getDisplayName())
                        .snippet(snippet)
                        .icon(BitmapDescriptorFactory.defaultMarker(markerColor)));
                if (newMarker != null) {
                    markerCache.put(markerKey, newMarker);
                }
            }
        }

        Iterator<Map.Entry<String, Marker>> iterator = markerCache.entrySet().iterator();
        while (iterator.hasNext()) {
            Map.Entry<String, Marker> entry = iterator.next();
            if (!activeKeys.contains(entry.getKey())) {
                entry.getValue().remove();
                iterator.remove();
            }
        }

        if (shouldAnimateCamera && !devices.isEmpty()) {
            for (DeviceStatus device : devices) {
                if (device.getLatitude() != 0.0 || device.getLongitude() != 0.0) {
                    mMap.animateCamera(CameraUpdateFactory.newLatLngZoom(
                            new LatLng(device.getLatitude(), device.getLongitude()), 15f));
                    break;
                }
            }
        }
    }

    @Override
    public void onDestroyView() {
        super.onDestroyView();
        markerCache.clear();
        mMap = null;
        binding = null;
    }
}
