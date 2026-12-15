package com.example.myapp.data.repository;

import android.content.Context;
import android.util.Log;

import androidx.lifecycle.LiveData;
import androidx.lifecycle.MutableLiveData;
import androidx.lifecycle.Transformations;

import com.example.myapp.data.local.AppDatabase;
import com.example.myapp.data.local.SessionManager;
import com.example.myapp.data.local.dao.AgriDao;
import com.example.myapp.data.local.entities.AlertEntity;
import com.example.myapp.data.local.entities.DeviceEntity;
import com.example.myapp.data.local.entities.SensorDataEntity;
import com.example.myapp.data.remote.ApiClient;
import com.example.myapp.data.remote.ThingsBoardApi;
import com.example.myapp.data.remote.ThingsBoardParser;
import com.example.myapp.domain.model.AlertMessage;
import com.example.myapp.domain.model.DeviceStatus;
import com.example.myapp.domain.model.SensorData;
import com.example.myapp.domain.repository.AgriRepository;
import com.example.myapp.domain.repository.DataCallback;
import com.google.gson.JsonArray;
import com.google.gson.JsonObject;

import java.io.IOException;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

import retrofit2.Response;

/**
 * Triển khai Single Source of Truth: ThingsBoard API -> Room -> UI.
 */
public class AgriRepositoryImpl implements AgriRepository {

    private static final String TAG = "AgriRepositoryImpl";
    private static volatile AgriRepositoryImpl instance;

    private final Context context;
    private final ExecutorService executorService;
    private final AgriDao agriDao;
    private final SessionManager sessionManager;
    private final MutableLiveData<String> errorEvent = new MutableLiveData<>();
    private final MutableLiveData<String> activeDeviceNameLiveData = new MutableLiveData<>();
    private final MutableLiveData<Boolean> activeDeviceOnlineLiveData = new MutableLiveData<>();

    private static final String ENTITY_TYPE = "DEVICE";
    private static final int MAX_ENRICHED_DEVICES = 20;

    private AgriRepositoryImpl(Context context) {
        this.context = context.getApplicationContext();
        // Dùng SingleThreadExecutor để đồng bộ danh sách thiết bị và telemetry theo đúng thứ tự, tránh race condition
        this.executorService = Executors.newSingleThreadExecutor();
        this.agriDao = AppDatabase.getDatabase(context).agriDao();
        this.sessionManager = SessionManager.getInstance(context);
        this.activeDeviceNameLiveData.postValue(sessionManager.getActiveDeviceName());
        this.activeDeviceOnlineLiveData.postValue(sessionManager.isActiveDeviceActive());
    }

    public static AgriRepositoryImpl getInstance(Context context) {
        if (instance == null) {
            synchronized (AgriRepositoryImpl.class) {
                if (instance == null) {
                    instance = new AgriRepositoryImpl(context.getApplicationContext());
                }
            }
        }
        return instance;
    }

    private ThingsBoardApi getThingsBoardApi() {
        return ApiClient.getClient(context).create(ThingsBoardApi.class);
    }

    @Override
    public LiveData<String> getErrorEvent() {
        return errorEvent;
    }

    @Override
    public LiveData<String> getActiveDeviceNameLiveData() {
        return activeDeviceNameLiveData;
    }

    @Override
    public LiveData<Boolean> getActiveDeviceOnlineLiveData() {
        return activeDeviceOnlineLiveData;
    }

    @Override
    public void clearLocalDataSync() {
        agriDao.deleteAllSensorData();
        agriDao.deleteAllAlerts();
        agriDao.deleteAllDevices();
        activeDeviceNameLiveData.postValue(null);
        activeDeviceOnlineLiveData.postValue(false);
    }

    @Override
    public void syncTenantDevices(Runnable onComplete) {
        executorService.execute(() -> {
            syncTenantDevicesSync();
            if (onComplete != null) {
                onComplete.run();
            }
        });
    }

    /**
     * Đồng bộ danh sách thiết bị thuộc Tenant từ ThingsBoard (kèm trạng thái active, GPS, pin thực).
     */
    @Override
    public boolean syncTenantDevicesSync() {
        String token = sessionManager.getToken();
        if (token == null || "mock_admin_token".equals(token)) {
            Log.d(TAG, "Bỏ qua đồng bộ ThingsBoard vì chưa có token thật.");
            return false;
        }

        try {
            ThingsBoardApi api = getThingsBoardApi();
            Response<JsonObject> response = api.getTenantDeviceInfos(50, 0, "createdTime", "DESC").execute();
            if (!response.isSuccessful() || response.body() == null) {
                // Fallback cho ThingsBoard phiên bản cũ không có deviceInfos
                response = api.getTenantDevices(50, 0).execute();
            }

            if (!response.isSuccessful() || response.body() == null) {
                Log.e(TAG, "Lỗi lấy danh sách thiết bị: HTTP " + response.code());
                return false;
            }

            JsonObject body = response.body();
            if (!body.has("data") || !body.get("data").isJsonArray()) {
                return false;
            }

            JsonArray dataArr = body.getAsJsonArray("data");
            List<DeviceEntity> entities = new ArrayList<>();
            List<Long> latestTelemetryTsList = new ArrayList<>();

            for (int i = 0; i < dataArr.size(); i++) {
                JsonObject devObj = dataArr.get(i).getAsJsonObject();
                if (!devObj.has("id") || !devObj.get("id").isJsonObject()) continue;

                String devId = ThingsBoardParser.getString(devObj.getAsJsonObject("id"), "id");
                if (devId == null || devId.isEmpty()) continue;

                String devName = ThingsBoardParser.getString(devObj, "name");
                if (devName == null || devName.isEmpty()) {
                    devName = "Thiết bị " + (i + 1);
                }
                String devLabel = ThingsBoardParser.getString(devObj, "label");
                boolean isActive = devObj.has("active") && !devObj.get("active").isJsonNull()
                        && devObj.get("active").getAsBoolean();

                JsonArray attrs = null;
                JsonObject telemetry = null;
                if (i < MAX_ENRICHED_DEVICES) {
                    attrs = fetchAttributesQuietly(api, devId);
                    telemetry = fetchLatestTelemetryQuietly(api, devId);
                    if (!devObj.has("active")) {
                        Boolean attrActive = ThingsBoardParser.extractAttributeBoolean(attrs, "active");
                        if (attrActive != null) {
                            isActive = attrActive;
                        }
                    }
                }

                int battery = ThingsBoardParser.extractBattery(telemetry, attrs);
                double lat = ThingsBoardParser.extractLatitude(telemetry, attrs);
                double lng = ThingsBoardParser.extractLongitude(telemetry, attrs);
                long latestTs = ThingsBoardParser.extractLatestTimestamp(telemetry);

                entities.add(new DeviceEntity(devId, devName, devLabel, battery, isActive, lat, lng));
                latestTelemetryTsList.add(latestTs);
            }

            agriDao.deleteAllDevices();
            for (DeviceEntity d : entities) {
                agriDao.insertDevice(d);
            }
            Log.d(TAG, "Đã đồng bộ " + entities.size() + " thiết bị thật từ ThingsBoard vào Room.");

            updateActiveDeviceSelection(entities, latestTelemetryTsList);
            syncAlarmsSync();
            return true;
        } catch (Exception e) {
            Log.e(TAG, "Lỗi đồng bộ danh sách thiết bị từ ThingsBoard", e);
            return false;
        }
    }

    private void updateActiveDeviceSelection(List<DeviceEntity> entities, List<Long> latestTelemetryTsList) {
        if (entities.isEmpty()) {
            sessionManager.clearActiveDevice();
            agriDao.deleteAllSensorData();
            activeDeviceNameLiveData.postValue(null);
            activeDeviceOnlineLiveData.postValue(false);
            return;
        }

        String currentId = sessionManager.getActiveDeviceId();
        boolean userSelected = sessionManager.isActiveDeviceUserSelected();
        int selectedIndex = -1;

        if (userSelected && currentId != null && !currentId.isEmpty()) {
            for (int i = 0; i < entities.size(); i++) {
                if (currentId.equals(entities.get(i).deviceId)) {
                    selectedIndex = i;
                    break;
                }
            }
        }

        if (selectedIndex < 0) {
            // Chế độ tự động: ưu tiên thiết bị đang Active và có telemetry mới nhất
            selectedIndex = findPreferredDeviceIndex(entities, latestTelemetryTsList);
        }

        DeviceEntity chosen = entities.get(selectedIndex);
        boolean deviceChanged = currentId == null || !currentId.equals(chosen.deviceId);
        String displayName = formatDeviceDisplayName(chosen.name, chosen.label);
        sessionManager.setActiveDevice(chosen.deviceId, displayName, chosen.isActive, userSelected && selectedIndex >= 0);
        activeDeviceNameLiveData.postValue(displayName);
        activeDeviceOnlineLiveData.postValue(chosen.isActive);
        if (deviceChanged) {
            agriDao.deleteAllSensorData();
        }
        Log.d(TAG, "Thiết bị đang chọn: " + displayName + " (" + chosen.deviceId + "), active=" + chosen.isActive);
    }

    private int findPreferredDeviceIndex(List<DeviceEntity> entities, List<Long> latestTelemetryTsList) {
        int bestActiveIndex = -1;
        long bestActiveTs = -1L;
        int bestAnyIndex = -1;
        long bestAnyTs = 0L;

        for (int i = 0; i < entities.size(); i++) {
            long ts = i < latestTelemetryTsList.size() ? latestTelemetryTsList.get(i) : 0L;
            boolean active = entities.get(i).isActive;
            if (active && (bestActiveIndex < 0 || ts > bestActiveTs)) {
                bestActiveIndex = i;
                bestActiveTs = ts;
            }
            if (ts > bestAnyTs) {
                bestAnyIndex = i;
                bestAnyTs = ts;
            }
        }

        // Nếu có thiết bị đang Active và đã có telemetry, chọn thiết bị Active có telemetry mới nhất
        if (bestActiveIndex >= 0 && bestActiveTs > 0) {
            return bestActiveIndex;
        }
        // Ngược lại, chọn thiết bị có gói telemetry gần nhất trên server (ví dụ thiết bị IoT mới gửi)
        if (bestAnyIndex >= 0) {
            return bestAnyIndex;
        }
        // Nếu chưa thiết bị nào có telemetry, ưu tiên thiết bị đang Active
        if (bestActiveIndex >= 0) {
            return bestActiveIndex;
        }
        return 0;
    }

    private String formatDeviceDisplayName(String name, String label) {
        String cleanLabel = label != null ? label.trim() : "";
        String cleanName = name != null ? name.trim() : "";
        if (!cleanLabel.isEmpty() && !cleanLabel.equals(cleanName)) {
            return cleanName.isEmpty() ? cleanLabel : cleanLabel + " (" + cleanName + ")";
        }
        return cleanName;
    }

    @Override
    public void selectActiveDevice(DeviceStatus device) {
        if (device == null || device.getDeviceId() == null || device.getDeviceId().isEmpty()) {
            return;
        }
        String displayName = device.getDisplayName();
        sessionManager.setActiveDevice(device.getDeviceId(), displayName, device.isActive(), true);
        activeDeviceNameLiveData.postValue(displayName);
        activeDeviceOnlineLiveData.postValue(device.isActive());

        executorService.execute(() -> {
            // Xóa dữ liệu cảm biến của thiết bị cũ để tránh hiển thị nhầm
            agriDao.deleteAllSensorData();
            syncDataSyncInternal(true);
        });
    }

    /**
     * Đồng bộ dữ liệu (Blocking). Dùng cho WorkManager.
     */
    public boolean syncDataSync() {
        return syncDataSyncInternal(false);
    }

    @Override
    public void syncDataFromThingsBoard() {
        String token = sessionManager.getToken();
        if (token == null) {
            Log.d(TAG, "Chưa đăng nhập, bỏ qua đồng bộ ThingsBoard.");
            return;
        }
        if ("mock_admin_token".equals(token)) {
            Log.d(TAG, "Đang dùng tài khoản Mock Admin, tạo dữ liệu mock.");
            injectMockAdminData();
            return;
        }

        executorService.execute(() -> syncDataSyncInternal(true));
    }

    private boolean syncDataSyncInternal(boolean postUiErrors) {
        String token = sessionManager.getToken();
        if (token == null || "mock_admin_token".equals(token)) {
            return false;
        }

        String deviceId = sessionManager.getActiveDeviceId();
        if (deviceId == null || deviceId.isEmpty()) {
            syncTenantDevicesSync();
            deviceId = sessionManager.getActiveDeviceId();
        }

        if (deviceId == null || deviceId.isEmpty()) {
            agriDao.deleteAllSensorData();
            activeDeviceOnlineLiveData.postValue(false);
            if (postUiErrors) {
                errorEvent.postValue("Tài khoản chưa có thiết bị nào trên ThingsBoard");
            }
            return false;
        }

        ThingsBoardApi api = getThingsBoardApi();

        // Cập nhật trạng thái active mới nhất của thiết bị
        JsonArray attrs = fetchAttributesQuietly(api, deviceId);
        Boolean attrActive = ThingsBoardParser.extractAttributeBoolean(attrs, "active");
        if (attrActive != null) {
            sessionManager.setActiveDeviceActive(attrActive);
            activeDeviceOnlineLiveData.postValue(attrActive);
        } else {
            activeDeviceOnlineLiveData.postValue(sessionManager.isActiveDeviceActive());
        }

        try {
            // Lấy toàn bộ danh sách key trước (nếu có) để đảm bảo ThingsBoard trả đầy đủ mọi key telemetry
            Response<JsonObject> response = fetchTelemetryResponse(api, deviceId);
            if (response.isSuccessful() && response.body() != null) {
                JsonObject json = response.body();
                Log.d(TAG, "Telemetry nhận từ ThingsBoard cho device " + deviceId + ": " + json.keySet());

                SensorDataEntity entity = ThingsBoardParser.parseSensorData(json);
                if (entity != null) {
                    agriDao.deleteAllSensorData();
                    agriDao.insertSensorData(entity);
                    syncAlarmsAndThresholdAlerts(api, entity);
                    return true;
                } else {
                    // Thiết bị trên server chưa có dữ liệu telemetry -> xóa cache cũ để không hiện dữ liệu giả/cũ
                    agriDao.deleteAllSensorData();
                    syncAlarmsSync();
                    return true;
                }
            } else if (response.code() == 404) {
                Log.w(TAG, "DeviceId " + deviceId + " không còn tồn tại (404), đồng bộ lại danh sách thiết bị.");
                sessionManager.clearActiveDevice();
                syncTenantDevicesSync();
            } else {
                Log.e(TAG, "Lỗi API ThingsBoard: HTTP " + response.code());
                activeDeviceOnlineLiveData.postValue(false);
                if (postUiErrors) {
                    errorEvent.postValue("Lỗi API (" + response.code() + "). Đang hiển thị dữ liệu lưu tạm");
                }
            }
        } catch (java.net.SocketTimeoutException e) {
            Log.w(TAG, "syncDataSync: Timeout khi kết nối ThingsBoard", e);
            activeDeviceOnlineLiveData.postValue(false);
            if (postUiErrors) {
                errorEvent.postValue("Kết nối máy chủ quá chậm (Timeout)");
            }
        } catch (IOException e) {
            Log.e(TAG, "syncDataSync: Lỗi kết nối mạng", e);
            activeDeviceOnlineLiveData.postValue(false);
            if (postUiErrors) {
                errorEvent.postValue("Mất kết nối mạng. Đang hiển thị dữ liệu lưu tạm");
            }
        }
        return false;
    }

    private JsonArray fetchAttributesQuietly(ThingsBoardApi api, String deviceId) {
        try {
            Response<JsonArray> attrRes = api.getAttributes(ENTITY_TYPE, deviceId).execute();
            if (attrRes.isSuccessful()) {
                return attrRes.body();
            }
        } catch (Exception e) {
            Log.w(TAG, "Không thể lấy attributes cho device " + deviceId + ": " + e.getMessage());
        }
        return null;
    }

    private Response<JsonObject> fetchTelemetryResponse(ThingsBoardApi api, String deviceId) throws IOException {
        try {
            Response<JsonArray> keysRes = api.getTelemetryKeys(ENTITY_TYPE, deviceId).execute();
            if (keysRes.isSuccessful() && keysRes.body() != null && keysRes.body().size() > 0) {
                StringBuilder joined = new StringBuilder();
                JsonArray arr = keysRes.body();
                for (int i = 0; i < arr.size(); i++) {
                    if (!arr.get(i).isJsonNull()) {
                        if (joined.length() > 0) joined.append(",");
                        joined.append(arr.get(i).getAsString());
                    }
                }
                if (joined.length() > 0) {
                    return api.getLatestTelemetry(ENTITY_TYPE, deviceId, joined.toString()).execute();
                }
            }
        } catch (IOException e) {
            throw e;
        } catch (Exception ignored) {
        }
        return api.getLatestTelemetry(ENTITY_TYPE, deviceId, null).execute();
    }

    private JsonObject fetchLatestTelemetryQuietly(ThingsBoardApi api, String deviceId) {
        try {
            Response<JsonObject> telRes = fetchTelemetryResponse(api, deviceId);
            if (telRes.isSuccessful()) {
                return telRes.body();
            }
        } catch (Exception e) {
            Log.w(TAG, "Không thể lấy telemetry cho device " + deviceId + ": " + e.getMessage());
        }
        return null;
    }

    private void syncAlarmsAndThresholdAlerts(ThingsBoardApi api, SensorDataEntity entity) {
        List<AlertEntity> serverAlarms = fetchServerAlarms(api);
        if (serverAlarms != null) {
            agriDao.deleteAllAlerts();
            for (AlertEntity alert : serverAlarms) {
                agriDao.insertAlert(alert);
            }
            if (serverAlarms.isEmpty()) {
                insertThresholdAlertsIfBreached(entity);
            }
        }
    }

    private void syncAlarmsSync() {
        List<AlertEntity> serverAlarms = fetchServerAlarms(getThingsBoardApi());
        if (serverAlarms != null) {
            agriDao.deleteAllAlerts();
            for (AlertEntity alert : serverAlarms) {
                agriDao.insertAlert(alert);
            }
        }
    }

    private List<AlertEntity> fetchServerAlarms(ThingsBoardApi api) {
        try {
            Response<JsonObject> res = api.getTenantAlarms(30, 0, "createdTime", "DESC").execute();
            if (res.isSuccessful() && res.body() != null) {
                return ThingsBoardParser.parseAlarms(res.body());
            }
        } catch (Exception e) {
            Log.w(TAG, "Không thể đồng bộ cảnh báo từ ThingsBoard: " + e.getMessage());
        }
        return null;
    }

    private void insertThresholdAlertsIfBreached(SensorDataEntity entity) {
        if (entity == null) return;
        String currentTimeStr = new SimpleDateFormat(
                "dd/MM/yyyy HH:mm:ss", Locale.getDefault()
        ).format(new Date(entity.timestamp > 0 ? entity.timestamp : System.currentTimeMillis()));

        if (entity.waterLevel != null && entity.waterLevel > 0 && entity.waterLevel < 10.0) {
            agriDao.insertAlert(new AlertEntity(
                    "Mực nước ruộng thấp nguy hiểm",
                    "CẢNH BÁO: Mực nước ruộng hiện tại là " + entity.waterLevel + " cm (dưới 10cm). Hãy bật máy bơm!",
                    "DANGER",
                    currentTimeStr
            ));
        }
        if (entity.temperature != null && entity.temperature > 35.0) {
            agriDao.insertAlert(new AlertEntity(
                    "Nhiệt độ môi trường quá cao",
                    "CẢNH BÁO: Nhiệt độ hiện tại lên tới " + entity.temperature + " °C. Chú ý tưới làm mát cây trồng.",
                    "WARNING",
                    currentTimeStr
            ));
        }
        if (entity.phValue != null && entity.phValue > 0 && (entity.phValue < 5.5 || entity.phValue > 8.0)) {
            agriDao.insertAlert(new AlertEntity(
                    "Độ pH đất bất thường",
                    "CẢNH BÁO: Độ pH đất đo được là " + entity.phValue + ". Cần cải tạo đất thích hợp.",
                    "WARNING",
                    currentTimeStr
            ));
        }
    }

    @Override
    public void getDashboardData(DataCallback<SensorData> callback) {
        // Dùng LiveData quan sát từ Room (Single Source of Truth)
    }

    @Override
    public LiveData<SensorData> getLatestSensorData() {
        return Transformations.map(agriDao.getLatestSensorData(), entity -> {
            if (entity == null) return null;
            return new SensorData(
                    entity.timestamp,
                    entity.temperature, entity.humidity, entity.phValue,
                    entity.nitrogen, entity.phosphorus, entity.potassium,
                    entity.waterLevel, entity.ecValue
            );
        });
    }

    @Override
    public void getAlerts(DataCallback<List<AlertMessage>> callback) {
        // Dùng LiveData quan sát từ Room
    }

    @Override
    public LiveData<List<AlertMessage>> getAllAlerts() {
        return Transformations.map(agriDao.getAllAlerts(), entities -> {
            List<AlertMessage> messages = new ArrayList<>();
            for (AlertEntity entity : entities) {
                messages.add(new AlertMessage(
                        entity.title, entity.content,
                        AlertMessage.Priority.valueOf(entity.priority),
                        entity.timestamp
                ));
            }
            return messages;
        });
    }

    @Override
    public LiveData<List<DeviceStatus>> getAllDevices() {
        return Transformations.map(agriDao.getAllDevices(), entities -> {
            List<DeviceStatus> devices = new ArrayList<>();
            for (DeviceEntity entity : entities) {
                devices.add(new DeviceStatus(
                        entity.deviceId,
                        entity.name,
                        entity.label,
                        entity.battery,
                        entity.isActive,
                        entity.latitude,
                        entity.longitude
                ));
            }
            return devices;
        });
    }

    @Override
    public void getDevices(DataCallback<List<DeviceStatus>> callback) {
        // Không còn sử dụng — UI observe getAllDevices() LiveData
    }

    @Override
    public void injectMockAdminData() {
        executorService.execute(() -> {
            agriDao.deleteAllSensorData();
            agriDao.deleteAllAlerts();
            agriDao.deleteAllDevices();

            String currentTimeStr = new SimpleDateFormat(
                    "dd/MM/yyyy HH:mm:ss", Locale.getDefault()
            ).format(new Date(System.currentTimeMillis()));

            SensorDataEntity sensorData = new SensorDataEntity(
                    System.currentTimeMillis(),
                    35.2, 50.0, 5.5, 80.0, 40.0, 50.0, 8.0, 1.8
            );
            agriDao.insertSensorData(sensorData);

            agriDao.insertDevice(new DeviceEntity("mock-1", "Trạm Lúa A - Trung Tâm", "Mock", 95, true, 10.0451, 105.7468));
            agriDao.insertDevice(new DeviceEntity("mock-2", "Trạm Lúa B - Bờ Bao", "Mock", 42, true, 10.0465, 105.7480));
            agriDao.insertDevice(new DeviceEntity("mock-3", "Trạm Bơm Tự Động 1", "Mock", 10, false, 10.0440, 105.7450));
            agriDao.insertDevice(new DeviceEntity("mock-4", "Trạm Đo Đất NPK", "Mock", 78, true, 10.0470, 105.7445));

            agriDao.insertAlert(new AlertEntity(
                    "Mực nước ruộng A nguy hiểm",
                    "CẢNH BÁO: Mực nước ruộng A xuống dưới 10cm. Yêu cầu bật trạm bơm ngay!",
                    "DANGER",
                    currentTimeStr
            ));
            agriDao.insertAlert(new AlertEntity(
                    "Pin trạm bơm sắp hết",
                    "Trạm Bơm Tự Động 1 sắp hết pin (10%) và đã mất kết nối.",
                    "WARNING",
                    currentTimeStr
            ));
            agriDao.insertAlert(new AlertEntity(
                    "Bón phân định kỳ thành công",
                    "Đã bón phân NPK định kỳ thành công lúc 08:00 sáng nay.",
                    "INFO",
                    currentTimeStr
            ));
            activeDeviceNameLiveData.postValue("Trạm Lúa A - Trung Tâm (Mock)");
            activeDeviceOnlineLiveData.postValue(true);
        });
    }
}
