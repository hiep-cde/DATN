package com.example.myapp.data.local.entities;

import androidx.room.Entity;
import androidx.room.Ignore;
import androidx.room.PrimaryKey;

@Entity(tableName = "devices")
public class DeviceEntity {
    @PrimaryKey(autoGenerate = true)
    public int id;

    public String deviceId;
    public String name;
    public String label;
    public int battery;
    public boolean isActive;
    public double latitude;
    public double longitude;

    public DeviceEntity(String deviceId, String name, String label, int battery,
                        boolean isActive, double latitude, double longitude) {
        this.deviceId = deviceId;
        this.name = name;
        this.label = label;
        this.battery = battery;
        this.isActive = isActive;
        this.latitude = latitude;
        this.longitude = longitude;
    }

    @Ignore
    public DeviceEntity(String name, int battery, boolean isActive, double latitude, double longitude) {
        this("", name, "", battery, isActive, latitude, longitude);
    }
}
