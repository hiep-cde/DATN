package com.example.myapp.ui.viewmodel;

import android.app.Application;
import android.os.Handler;
import android.os.Looper;

import androidx.annotation.NonNull;
import androidx.lifecycle.AndroidViewModel;
import androidx.lifecycle.LiveData;
import androidx.lifecycle.MutableLiveData;

import com.example.myapp.data.repository.AgriRepositoryImpl;
import com.example.myapp.domain.model.DeviceStatus;
import com.example.myapp.domain.model.SensorData;
import com.example.myapp.domain.repository.AgriRepository;

import java.util.List;

public class DashboardViewModel extends AndroidViewModel {

    private final AgriRepository repository;
    private final LiveData<SensorData> sensorData;
    private final LiveData<List<DeviceStatus>> devices;
    private final LiveData<String> activeDeviceName;
    private final LiveData<Boolean> activeDeviceOnlineState;
    private final MutableLiveData<Boolean> isLoading = new MutableLiveData<>(false);
    private final Handler refreshHandler = new Handler(Looper.getMainLooper());
    private Runnable refreshRunnable;
    private boolean isAutoRefreshing = false;

    public DashboardViewModel(@NonNull Application application) {
        super(application);
        this.repository = AgriRepositoryImpl.getInstance(application);
        this.sensorData = repository.getLatestSensorData();
        this.devices = repository.getAllDevices();
        this.activeDeviceName = repository.getActiveDeviceNameLiveData();
        this.activeDeviceOnlineState = repository.getActiveDeviceOnlineLiveData();
    }

    public LiveData<SensorData> getSensorData() {
        return sensorData;
    }

    public LiveData<List<DeviceStatus>> getDevices() {
        return devices;
    }

    public LiveData<String> getActiveDeviceName() {
        return activeDeviceName;
    }

    public LiveData<Boolean> getActiveDeviceOnlineState() {
        return activeDeviceOnlineState;
    }

    public LiveData<Boolean> isLoading() {
        return isLoading;
    }

    public LiveData<String> getErrorMessage() {
        return repository.getErrorEvent();
    }

    public void refreshData() {
        isLoading.postValue(true);
        repository.syncDataFromThingsBoard();
        refreshHandler.postDelayed(() -> isLoading.postValue(false), 1000);
    }

    public void refreshDevices() {
        repository.syncTenantDevices(null);
    }

    public void selectDevice(DeviceStatus device) {
        repository.selectActiveDevice(device);
    }

    public void startAutoRefresh(long intervalMillis) {
        if (isAutoRefreshing) return;
        isAutoRefreshing = true;

        refreshRunnable = new Runnable() {
            @Override
            public void run() {
                if (isAutoRefreshing) {
                    repository.syncDataFromThingsBoard();
                    refreshHandler.postDelayed(this, intervalMillis);
                }
            }
        };

        refreshRunnable.run();
    }

    public void stopAutoRefresh() {
        isAutoRefreshing = false;
        if (refreshRunnable != null) {
            refreshHandler.removeCallbacks(refreshRunnable);
        }
    }

    @Override
    protected void onCleared() {
        super.onCleared();
        stopAutoRefresh();
    }
}
