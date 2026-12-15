package com.example.myapp.domain.model;

/**
 * Model chứa các thông số cảm biến nông nghiệp (null nếu thiết bị chưa gửi chỉ số đó).
 */
public class SensorData {
    private final long timestamp;
    private final Double temperature;  // Nhiệt độ (°C)
    private final Double humidity;     // Độ ẩm (%)
    private final Double phValue;      // Độ pH
    private final Double nitrogen;     // N (Nitơ) - mg/kg
    private final Double phosphorus;   // P (Photpho) - mg/kg
    private final Double potassium;    // K (Kali) - mg/kg
    private final Double waterLevel;   // Mực nước (cm)
    private final Double ecValue;      // Độ mặn/Dẫn điện EC (mS/cm)

    public SensorData(long timestamp, Double temperature, Double humidity, Double phValue,
                      Double nitrogen, Double phosphorus, Double potassium,
                      Double waterLevel, Double ecValue) {
        this.timestamp = timestamp;
        this.temperature = temperature;
        this.humidity = humidity;
        this.phValue = phValue;
        this.nitrogen = nitrogen;
        this.phosphorus = phosphorus;
        this.potassium = potassium;
        this.waterLevel = waterLevel;
        this.ecValue = ecValue;
    }

    public SensorData(double temperature, double humidity, double phValue,
                      double nitrogen, double phosphorus, double potassium,
                      double waterLevel, double ecValue) {
        this(0L, temperature, humidity, phValue, nitrogen, phosphorus, potassium, waterLevel, ecValue);
    }

    public long getTimestamp() { return timestamp; }
    public Double getTemperature() { return temperature; }
    public Double getHumidity() { return humidity; }
    public Double getPhValue() { return phValue; }
    public Double getNitrogen() { return nitrogen; }
    public Double getPhosphorus() { return phosphorus; }
    public Double getPotassium() { return potassium; }
    public Double getWaterLevel() { return waterLevel; }
    public Double getEcValue() { return ecValue; }
}
