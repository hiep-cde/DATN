package com.example.myapp.domain.repository;

import androidx.lifecycle.LiveData;
import com.example.myapp.domain.model.AlertMessage;
import com.example.myapp.domain.model.DeviceStatus;
import com.example.myapp.domain.model.SensorData;
import java.util.List;

/**
 * Interface định nghĩa các phương thức giao tiếp với dữ liệu.
 * Đã cập nhật hỗ trợ LiveData cho Single Source of Truth và chọn nhiều thiết bị.
 */
public interface AgriRepository {
    // Luồng dữ liệu tức thời từ Database
    LiveData<SensorData> getLatestSensorData();
    LiveData<List<AlertMessage>> getAllAlerts();
    LiveData<List<DeviceStatus>> getAllDevices();
    LiveData<String> getErrorEvent();
    LiveData<String> getActiveDeviceNameLiveData();
    LiveData<Boolean> getActiveDeviceOnlineLiveData();

    // Các thao tác khác dùng callback
    void getDashboardData(DataCallback<SensorData> callback);
    void getAlerts(DataCallback<List<AlertMessage>> callback);
    void getDevices(DataCallback<List<DeviceStatus>> callback);
    void injectMockAdminData();
    void clearLocalDataSync();

    // Đồng bộ trực tiếp từ ThingsBoard Server
    void syncDataFromThingsBoard();
    void syncTenantDevices(Runnable onComplete);
    boolean syncTenantDevicesSync();
    void selectActiveDevice(DeviceStatus device);
}
