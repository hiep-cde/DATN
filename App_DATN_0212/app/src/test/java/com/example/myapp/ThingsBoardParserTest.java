package com.example.myapp;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import com.example.myapp.data.local.entities.AlertEntity;
import com.example.myapp.data.local.entities.SensorDataEntity;
import com.example.myapp.data.remote.ThingsBoardParser;
import com.example.myapp.domain.model.DeviceStatus;
import com.google.gson.Gson;
import com.google.gson.JsonArray;
import com.google.gson.JsonObject;

import org.junit.Test;

import java.util.List;

/**
 * Kiểm tra parser dữ liệu thật từ ThingsBoard API (Telemetry, Attributes, Alarms, DeviceStatus).
 */
public class ThingsBoardParserTest {

    private static final Gson GSON = new Gson();

    @Test
    public void parseSensorData_supportsAliasKeysAndPartialMetrics() {
        String raw = "{"
                + "\"temperature\":[{\"ts\":1764565083000,\"value\":\"31.4\"}],"
                + "\"moisture\":[{\"ts\":1764565080000,\"value\":\"68.5\"}],"
                + "\"pH\":[{\"ts\":1764565081000,\"value\":\"6.2\"}],"
                + "\"nitrogen\":[{\"ts\":1764565082000,\"value\":\"45\"}],"
                + "\"ec\":[{\"ts\":1764565082500,\"value\":\"1.45\"}]"
                + "}";
        JsonObject json = GSON.fromJson(raw, JsonObject.class);

        SensorDataEntity entity = ThingsBoardParser.parseSensorData(json);
        assertNotNull(entity);
        assertEquals(1764565083000L, entity.timestamp);
        assertEquals(31.4, entity.temperature, 0.001);
        assertEquals(68.5, entity.humidity, 0.001);
        assertEquals(6.2, entity.phValue, 0.001);
        assertEquals(45.0, entity.nitrogen, 0.001);
        assertEquals(1.45, entity.ecValue, 0.001);
        assertNull(entity.phosphorus);
        assertNull(entity.potassium);
        assertNull(entity.waterLevel);
    }

    @Test
    public void parseSensorData_returnsNullWhenEmptyOrNoAgriculturalTelemetry() {
        assertNull(ThingsBoardParser.parseSensorData(new JsonObject()));

        String nonSensor = "{\"battery\":[{\"ts\":1764565083000,\"value\":\"85\"}]}";
        JsonObject json = GSON.fromJson(nonSensor, JsonObject.class);
        assertNull(ThingsBoardParser.parseSensorData(json));
    }

    @Test
    public void extractAttributesAndBatteryLocation_readsRealValuesOrDefaults() {
        String attrRaw = "["
                + "{\"key\":\"active\",\"value\":false},"
                + "{\"key\":\"latitude\",\"value\":10.0451},"
                + "{\"key\":\"longitude\",\"value\":105.7468}"
                + "]";
        String telRaw = "{\"battery\":[{\"ts\":1764565083000,\"value\":\"82\"}]}";

        JsonArray attrs = GSON.fromJson(attrRaw, JsonArray.class);
        JsonObject tel = GSON.fromJson(telRaw, JsonObject.class);

        Boolean active = ThingsBoardParser.extractAttributeBoolean(attrs, "active");
        assertNotNull(active);
        assertFalse(active);
        assertEquals(82, ThingsBoardParser.extractBattery(tel, attrs));
        assertEquals(10.0451, ThingsBoardParser.extractLatitude(tel, attrs), 0.0001);
        assertEquals(105.7468, ThingsBoardParser.extractLongitude(tel, attrs), 0.0001);

        assertEquals(-1, ThingsBoardParser.extractBattery(new JsonObject(), new JsonArray()));
        assertEquals(0.0, ThingsBoardParser.extractLatitude(new JsonObject(), new JsonArray()), 0.0001);
        assertEquals(0.0, ThingsBoardParser.extractLongitude(new JsonObject(), new JsonArray()), 0.0001);
    }

    @Test
    public void parseAlarms_mapsThingsBoardSeverityAndFields() {
        String raw = "{\"data\":[{"
                + "\"type\":\"High Temperature\","
                + "\"severity\":\"CRITICAL\","
                + "\"status\":\"ACTIVE_UNACK\","
                + "\"originatorName\":\"863110085265174\","
                + "\"createdTime\":1764565083000"
                + "}]}";
        JsonObject json = GSON.fromJson(raw, JsonObject.class);

        List<AlertEntity> alerts = ThingsBoardParser.parseAlarms(json);
        assertEquals(1, alerts.size());
        assertEquals("High Temperature", alerts.get(0).title);
        assertEquals("DANGER", alerts.get(0).priority);
        assertTrue(alerts.get(0).content.contains("863110085265174"));
    }

    @Test
    public void deviceStatusDisplayName_combinesLabelAndName() {
        DeviceStatus withLabel = new DeviceStatus("id-1", "863110085265174", "cảm biến đất", -1, false, 0, 0);
        assertEquals("cảm biến đất (863110085265174)", withLabel.getDisplayName());

        DeviceStatus noLabel = new DeviceStatus("id-2", "863110085265174", "", 80, true, 0, 0);
        assertEquals("863110085265174", noLabel.getDisplayName());
    }

    @Test
    public void parseSensorData_supportsRealStm32KeysFromServer() {
        String raw = "{"
                + "\"battery_percent\":[{\"ts\":1764574948000,\"value\":\"58.5\"}],"
                + "\"latitude\":[{\"ts\":1764574948000,\"value\":\"0.0\"}],"
                + "\"longitude\":[{\"ts\":1764574948000,\"value\":\"0.0\"}],"
                + "\"soil_ec\":[{\"ts\":1764574948000,\"value\":\"97.0\"}],"
                + "\"soil_k\":[{\"ts\":1764574948000,\"value\":\"120\"}],"
                + "\"soil_moisture\":[{\"ts\":1764574948000,\"value\":\"64.2\"}],"
                + "\"soil_n\":[{\"ts\":1764574948000,\"value\":\"85\"}],"
                + "\"soil_p\":[{\"ts\":1764574948000,\"value\":\"42\"}],"
                + "\"soil_ph\":[{\"ts\":1764574948000,\"value\":\"6.3\"}],"
                + "\"soil_salinity\":[{\"ts\":1764574948000,\"value\":\"53\"}],"
                + "\"soil_tds\":[{\"ts\":1764574948000,\"value\":\"48\"}],"
                + "\"soil_temp\":[{\"ts\":1764574948000,\"value\":\"23.5\"}],"
                + "\"water_level_cm\":[{\"ts\":1764574948000,\"value\":\"11.6\"}]"
                + "}";
        JsonObject json = GSON.fromJson(raw, JsonObject.class);

        SensorDataEntity entity = ThingsBoardParser.parseSensorData(json);
        assertNotNull(entity);
        assertEquals(23.5, entity.temperature, 0.001);
        assertEquals(64.2, entity.humidity, 0.001);
        assertEquals(6.3, entity.phValue, 0.001);
        assertEquals(85.0, entity.nitrogen, 0.001);
        assertEquals(42.0, entity.phosphorus, 0.001);
        assertEquals(120.0, entity.potassium, 0.001);
        assertEquals(11.6, entity.waterLevel, 0.001);
        assertEquals(97.0, entity.ecValue, 0.001);
        assertEquals(59, ThingsBoardParser.extractBattery(json, null));
    }

    @Test
    public void extractActivationToken_parsesPlainAndQuotedLinks() {
        assertEquals(
                "abc123XYZ",
                ThingsBoardParser.extractActivationToken(
                        "https://emission-entertain-deprive.ngrok-free.dev/api/noauth/activate?activateToken=abc123XYZ"
                )
        );
        assertEquals(
                "tok_999",
                ThingsBoardParser.extractActivationToken(
                        "\"http://localhost:9090/api/noauth/activate?activateToken=tok_999&foo=bar\"\n"
                )
        );
        assertNull(ThingsBoardParser.extractActivationToken("http://localhost:9090/no-token"));
    }

    @Test
    public void extractThingsBoardErrorMessage_handlesNgrokOfflineAndJsonMessage() {
        String ngrokMsg = ThingsBoardParser.extractThingsBoardErrorMessage(
                404,
                "The endpoint emission-entertain-deprive.ngrok-free.dev is offline.\nERR_NGROK_3200"
        );
        assertTrue(ngrokMsg.contains("ngrok đang tắt"));

        String tbMsg = ThingsBoardParser.extractThingsBoardErrorMessage(
                400,
                "{\"status\":400,\"message\":\"User with email already exists!\"}"
        );
        assertEquals("User with email already exists!", tbMsg);
    }
}
