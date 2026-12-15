package com.example.myapp.data.remote;

import com.example.myapp.data.local.entities.AlertEntity;
import com.example.myapp.data.local.entities.SensorDataEntity;
import com.google.gson.Gson;
import com.google.gson.JsonArray;
import com.google.gson.JsonElement;
import com.google.gson.JsonObject;

import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;

/**
 * Parser chuẩn hóa dữ liệu DeviceInfo, Attributes, Telemetry và Alarms từ ThingsBoard REST API.
 */
public final class ThingsBoardParser {

    private static final String[] TEMP_KEYS = {
            "temp", "temperature", "soil_temp", "soil_temperature", "nhiet_do", "nhietdo", "temp_c", "t"
    };
    private static final String[] TEMP_PREFIXES = {"soil_temp", "temp_", "temperature_"};

    private static final String[] HUMI_KEYS = {
            "humi", "humidity", "soil_humi", "soil_humidity", "soil_moisture", "moisture",
            "do_am", "doam", "hum", "rh"
    };
    private static final String[] HUMI_PREFIXES = {"soil_hum", "soil_moist", "humi", "moist"};

    private static final String[] PH_KEYS = {"ph", "soil_ph", "ph_value", "soil_ph_value"};
    private static final String[] PH_PREFIXES = {"soil_ph", "ph_"};

    private static final String[] N_KEYS = {"n", "nitrogen", "soil_n", "soil_nitrogen", "nito", "soil_nito"};
    private static final String[] N_PREFIXES = {"soil_n_", "soil_nitrogen", "nitrogen_"};

    private static final String[] P_KEYS = {"p", "phosphorus", "soil_p", "soil_phosphorus", "photpho", "soil_photpho"};
    private static final String[] P_PREFIXES = {"soil_p_", "soil_phosphorus", "phosphorus_"};

    private static final String[] K_KEYS = {"k", "potassium", "soil_k", "soil_potassium", "kali", "soil_kali"};
    private static final String[] K_PREFIXES = {"soil_k_", "soil_potassium", "potassium_"};

    private static final String[] WATER_KEYS = {
            "water", "water_level", "water_level_cm", "waterlevel", "muc_nuoc", "mucnuoc", "wl"
    };
    private static final String[] WATER_PREFIXES = {"water_level", "waterlevel", "muc_nuoc"};

    private static final String[] EC_KEYS = {"ec", "soil_ec", "conductivity", "do_man", "doman"};
    private static final String[] EC_PREFIXES = {"soil_ec", "ec_", "conductivity"};

    private static final String[] BATTERY_KEYS = {
            "battery", "battery_percent", "battery_level", "batterylevel", "bat", "batt", "pin"
    };
    private static final String[] BATTERY_PREFIXES = {"battery", "bat_"};

    private static final String[] LAT_KEYS = {"latitude", "lat"};
    private static final String[] LNG_KEYS = {"longitude", "lng", "lon", "long"};

    private ThingsBoardParser() {
    }

    public static SensorDataEntity parseSensorData(JsonObject telemetryJson) {
        if (telemetryJson == null || telemetryJson.size() == 0) {
            return null;
        }

        Double temp = extractTelemetryMetric(telemetryJson, TEMP_KEYS, TEMP_PREFIXES);
        Double humi = extractTelemetryMetric(telemetryJson, HUMI_KEYS, HUMI_PREFIXES);
        Double ph = extractTelemetryMetric(telemetryJson, PH_KEYS, PH_PREFIXES);
        Double n = extractTelemetryMetric(telemetryJson, N_KEYS, N_PREFIXES);
        Double p = extractTelemetryMetric(telemetryJson, P_KEYS, P_PREFIXES);
        Double k = extractTelemetryMetric(telemetryJson, K_KEYS, K_PREFIXES);
        Double water = extractTelemetryMetric(telemetryJson, WATER_KEYS, WATER_PREFIXES);
        Double ec = extractTelemetryMetric(telemetryJson, EC_KEYS, EC_PREFIXES);

        if (temp == null && humi == null && ph == null && n == null
                && p == null && k == null && water == null && ec == null) {
            return null;
        }

        long latestTs = extractLatestTimestamp(telemetryJson);
        if (latestTs <= 0) {
            latestTs = System.currentTimeMillis();
        }

        return new SensorDataEntity(latestTs, temp, humi, ph, n, p, k, water, ec);
    }

    public static long extractLatestTimestamp(JsonObject telemetryJson) {
        if (telemetryJson == null) return 0L;
        long maxTs = 0L;
        for (String key : telemetryJson.keySet()) {
            JsonElement elem = telemetryJson.get(key);
            if (elem != null && elem.isJsonArray()) {
                JsonArray arr = elem.getAsJsonArray();
                if (arr.size() > 0 && arr.get(0).isJsonObject()) {
                    JsonObject point = arr.get(0).getAsJsonObject();
                    if (point.has("ts") && !point.get("ts").isJsonNull()) {
                        try {
                            long ts = point.get("ts").getAsLong();
                            if (ts > maxTs) {
                                maxTs = ts;
                            }
                        } catch (Exception ignored) {
                        }
                    }
                }
            }
        }
        return maxTs;
    }

    private static Double extractTelemetryMetric(JsonObject telemetryJson, String[] exactKeys, String[] prefixes) {
        Double exact = extractTelemetryDouble(telemetryJson, exactKeys);
        if (exact != null || telemetryJson == null || prefixes == null) {
            return exact;
        }
        for (String prefix : prefixes) {
            String pLower = prefix.toLowerCase(Locale.ROOT);
            for (String key : telemetryJson.keySet()) {
                if (key.toLowerCase(Locale.ROOT).startsWith(pLower)) {
                    Double val = extractTelemetryValueByKey(telemetryJson, key);
                    if (val != null) {
                        return val;
                    }
                }
            }
        }
        return null;
    }

    public static Double extractTelemetryDouble(JsonObject telemetryJson, String... candidateKeys) {
        if (telemetryJson == null || candidateKeys == null) return null;
        for (String candidate : candidateKeys) {
            String actualKey = findMatchingKey(telemetryJson, candidate);
            if (actualKey == null) continue;
            Double parsed = extractTelemetryValueByKey(telemetryJson, actualKey);
            if (parsed != null) {
                return parsed;
            }
        }
        return null;
    }

    private static Double extractTelemetryValueByKey(JsonObject telemetryJson, String actualKey) {
        JsonElement elem = telemetryJson.get(actualKey);
        if (elem != null && elem.isJsonArray()) {
            JsonArray arr = elem.getAsJsonArray();
            if (arr.size() > 0 && arr.get(0).isJsonObject()) {
                JsonObject obj = arr.get(0).getAsJsonObject();
                return parseJsonElementAsDouble(obj.get("value"));
            }
        }
        return null;
    }

    public static Boolean extractAttributeBoolean(JsonArray attributes, String... candidateKeys) {
        if (attributes == null || candidateKeys == null) return null;
        for (String candidate : candidateKeys) {
            for (int i = 0; i < attributes.size(); i++) {
                JsonElement elem = attributes.get(i);
                if (!elem.isJsonObject()) continue;
                JsonObject attr = elem.getAsJsonObject();
                String key = getString(attr, "key");
                if (key != null && key.equalsIgnoreCase(candidate) && attr.has("value") && !attr.get("value").isJsonNull()) {
                    try {
                        return attr.get("value").getAsBoolean();
                    } catch (Exception ignored) {
                    }
                }
            }
        }
        return null;
    }

    public static Double extractAttributeDouble(JsonArray attributes, String... candidateKeys) {
        if (attributes == null || candidateKeys == null) return null;
        for (String candidate : candidateKeys) {
            for (int i = 0; i < attributes.size(); i++) {
                JsonElement elem = attributes.get(i);
                if (!elem.isJsonObject()) continue;
                JsonObject attr = elem.getAsJsonObject();
                String key = getString(attr, "key");
                if (key != null && key.equalsIgnoreCase(candidate)) {
                    Double val = parseJsonElementAsDouble(attr.get("value"));
                    if (val != null) {
                        return val;
                    }
                }
            }
        }
        return null;
    }

    public static int extractBattery(JsonObject telemetryJson, JsonArray attributes) {
        Double val = extractTelemetryMetric(telemetryJson, BATTERY_KEYS, BATTERY_PREFIXES);
        if (val == null) {
            val = extractAttributeDouble(attributes, BATTERY_KEYS);
        }
        if (val == null) {
            return -1;
        }
        int rounded = (int) Math.round(val);
        return Math.max(0, Math.min(100, rounded));
    }

    public static double extractLatitude(JsonObject telemetryJson, JsonArray attributes) {
        Double val = extractTelemetryDouble(telemetryJson, LAT_KEYS);
        if (val == null) {
            val = extractAttributeDouble(attributes, LAT_KEYS);
        }
        return val != null ? val : 0.0;
    }

    public static double extractLongitude(JsonObject telemetryJson, JsonArray attributes) {
        Double val = extractTelemetryDouble(telemetryJson, LNG_KEYS);
        if (val == null) {
            val = extractAttributeDouble(attributes, LNG_KEYS);
        }
        return val != null ? val : 0.0;
    }

    public static List<AlertEntity> parseAlarms(JsonObject alarmsResponse) {
        List<AlertEntity> alerts = new ArrayList<>();
        if (alarmsResponse == null || !alarmsResponse.has("data") || !alarmsResponse.get("data").isJsonArray()) {
            return alerts;
        }
        SimpleDateFormat sdf = new SimpleDateFormat("dd/MM/yyyy HH:mm:ss", Locale.getDefault());
        JsonArray dataArr = alarmsResponse.getAsJsonArray("data");
        for (int i = 0; i < dataArr.size(); i++) {
            JsonElement elem = dataArr.get(i);
            if (!elem.isJsonObject()) continue;
            JsonObject alarmObj = elem.getAsJsonObject();

            String type = getString(alarmObj, "type");
            String title = (type != null && !type.isEmpty()) ? type : "Cảnh báo từ ThingsBoard";

            String originatorName = getString(alarmObj, "originatorName");
            String status = getString(alarmObj, "status");
            String severity = getString(alarmObj, "severity");
            String priority = mapSeverityToPriority(severity);

            long createdTime = 0L;
            if (alarmObj.has("createdTime") && !alarmObj.get("createdTime").isJsonNull()) {
                try {
                    createdTime = alarmObj.get("createdTime").getAsLong();
                } catch (Exception ignored) {
                }
            }
            String timeStr = createdTime > 0 ? sdf.format(new Date(createdTime)) : "--";

            StringBuilder content = new StringBuilder();
            if (originatorName != null && !originatorName.isEmpty()) {
                content.append("Thiết bị: ").append(originatorName);
            }
            if (status != null && !status.isEmpty()) {
                if (content.length() > 0) content.append(" • ");
                content.append("Trạng thái: ").append(formatAlarmStatus(status));
            }
            if (alarmObj.has("details") && alarmObj.get("details").isJsonObject()) {
                JsonObject details = alarmObj.getAsJsonObject("details");
                String detailMsg = getString(details, "message");
                if (detailMsg == null || detailMsg.isEmpty()) {
                    detailMsg = getString(details, "data");
                }
                if (detailMsg != null && !detailMsg.isEmpty()) {
                    if (content.length() > 0) content.append("\n");
                    content.append(detailMsg);
                }
            }
            if (content.length() == 0) {
                content.append("Cảnh báo được ghi nhận trên ThingsBoard.");
            }

            alerts.add(new AlertEntity(title, content.toString(), priority, timeStr));
        }
        return alerts;
    }

    public static String mapSeverityToPriority(String severity) {
        if (severity == null) return "INFO";
        switch (severity.toUpperCase(Locale.ROOT)) {
            case "CRITICAL":
            case "MAJOR":
                return "DANGER";
            case "MINOR":
            case "WARNING":
                return "WARNING";
            default:
                return "INFO";
        }
    }

    private static String formatAlarmStatus(String status) {
        if (status == null) return "";
        switch (status.toUpperCase(Locale.ROOT)) {
            case "ACTIVE_UNACK":
                return "Đang kích hoạt (chưa xác nhận)";
            case "ACTIVE_ACK":
                return "Đang kích hoạt (đã xác nhận)";
            case "CLEARED_UNACK":
                return "Đã xử lý (chưa xác nhận)";
            case "CLEARED_ACK":
                return "Đã xử lý";
            default:
                return status;
        }
    }

    private static String findMatchingKey(JsonObject json, String candidate) {
        if (json.has(candidate)) {
            return candidate;
        }
        for (String key : json.keySet()) {
            if (key.equalsIgnoreCase(candidate)) {
                return key;
            }
        }
        return null;
    }

    private static Double parseJsonElementAsDouble(JsonElement element) {
        if (element == null || element.isJsonNull()) {
            return null;
        }
        try {
            String raw = element.getAsString().trim();
            if (raw.isEmpty()) {
                return null;
            }
            double value = Double.parseDouble(raw);
            return Double.isFinite(value) ? value : null;
        } catch (Exception e) {
            return null;
        }
    }

    public static String getString(JsonObject obj, String key) {
        if (obj == null || !obj.has(key) || obj.get(key).isJsonNull()) {
            return null;
        }
        try {
            return obj.get(key).getAsString();
        } catch (Exception e) {
            return null;
        }
    }

    /**
     * Trích xuất activateToken từ activationLink do ThingsBoard trả về.
     */
    public static String extractActivationToken(String link) {
        if (link == null) {
            return null;
        }
        String marker = "activateToken=";
        int idx = link.indexOf(marker);
        if (idx < 0) {
            return null;
        }
        String rest = link.substring(idx + marker.length()).trim();
        StringBuilder token = new StringBuilder();
        for (int i = 0; i < rest.length(); i++) {
            char c = rest.charAt(i);
            if (c == '&' || c == '"' || c == '\'' || Character.isWhitespace(c)) {
                break;
            }
            token.append(c);
        }
        return token.length() > 0 ? token.toString() : null;
    }

    /**
     * Trích xuất thông báo lỗi dễ hiểu từ response lỗi của ThingsBoard hoặc ngrok.
     */
    public static String extractThingsBoardErrorMessage(int httpCode, String rawBody) {
        if (rawBody != null) {
            String trimmed = rawBody.trim();
            if (trimmed.contains("ERR_NGROK_3200") || trimmed.toLowerCase(Locale.ROOT).contains("endpoint") && trimmed.toLowerCase(Locale.ROOT).contains("is offline")) {
                return "Server hoặc ngrok đang tắt (HTTP " + httpCode + "). Hãy bật lại server/ngrok trước khi đăng ký.";
            }
            if (trimmed.startsWith("{")) {
                try {
                    JsonObject obj = new Gson().fromJson(trimmed, JsonObject.class);
                    String msg = getString(obj, "message");
                    if (msg != null && !msg.trim().isEmpty()) {
                        return msg.trim();
                    }
                } catch (Exception ignored) {
                }
            }
        }
        return "Mã lỗi HTTP " + httpCode;
    }
}
