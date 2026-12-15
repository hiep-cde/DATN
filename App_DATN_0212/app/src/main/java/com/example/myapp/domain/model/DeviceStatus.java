package com.example.myapp.domain.model;

/**
 * Domain model chứa trạng thái trạm thiết bị, bao gồm ID ThingsBoard, nhãn và tọa độ GPS.
 */
public class DeviceStatus {
    private final String deviceId;
    private final String name;
    private final String label;
    private final int battery;
    private final boolean isActive;
    private final double latitude;
    private final double longitude;

    public DeviceStatus(String deviceId, String name, String label, int battery,
                        boolean isActive, double latitude, double longitude) {
        this.deviceId = deviceId;
        this.name = name;
        this.label = label;
        this.battery = battery;
        this.isActive = isActive;
        this.latitude = latitude;
        this.longitude = longitude;
    }

    public DeviceStatus(String name, int battery, boolean isActive, double latitude, double longitude) {
        this("", name, "", battery, isActive, latitude, longitude);
    }

    public String getDeviceId() { return deviceId; }
    public String getName() { return name; }
    public String getLabel() { return label; }
    public int getBattery() { return battery; }
    public boolean isActive() { return isActive; }
    public double getLatitude() { return latitude; }
    public double getLongitude() { return longitude; }

    public String getDisplayName() {
        String cleanLabel = label != null ? label.trim() : "";
        String cleanName = name != null ? name.trim() : "";
        if (!cleanLabel.isEmpty() && !cleanLabel.equals(cleanName)) {
            return cleanName.isEmpty() ? cleanLabel : cleanLabel + " (" + cleanName + ")";
        }
        return !cleanName.isEmpty() ? cleanName : "Thiết bị không tên";
    }
}
