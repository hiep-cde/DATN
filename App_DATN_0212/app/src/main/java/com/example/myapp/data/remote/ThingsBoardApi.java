package com.example.myapp.data.remote;

import com.google.gson.JsonArray;
import com.google.gson.JsonObject;

import retrofit2.Call;
import retrofit2.http.GET;
import retrofit2.http.Path;
import retrofit2.http.Query;

public interface ThingsBoardApi {

    // API lấy dữ liệu Telemetry (timeseries) mới nhất từ ThingsBoard (keys = null sẽ lấy tất cả key)
    @GET("api/plugins/telemetry/{entityType}/{entityId}/values/timeseries")
    Call<JsonObject> getLatestTelemetry(
            @Path("entityType") String entityType,
            @Path("entityId") String entityId,
            @Query("keys") String keys
    );

    // API lấy danh sách toàn bộ key Telemetry của thiết bị
    @GET("api/plugins/telemetry/{entityType}/{entityId}/keys/timeseries")
    Call<JsonArray> getTelemetryKeys(
            @Path("entityType") String entityType,
            @Path("entityId") String entityId
    );

    // API lấy toàn bộ Attributes (CLIENT/SHARED/SERVER scope) của thiết bị
    @GET("api/plugins/telemetry/{entityType}/{entityId}/values/attributes")
    Call<JsonArray> getAttributes(
            @Path("entityType") String entityType,
            @Path("entityId") String entityId
    );

    // API lấy danh sách DeviceInfo của Tenant (có kèm active state, label, profile)
    @GET("api/tenant/deviceInfos")
    Call<JsonObject> getTenantDeviceInfos(
            @Query("pageSize") int pageSize,
            @Query("page") int page,
            @Query("sortProperty") String sortProperty,
            @Query("sortOrder") String sortOrder
    );

    // API fallback lấy danh sách thiết bị của Tenant
    @GET("api/tenant/devices")
    Call<JsonObject> getTenantDevices(
            @Query("pageSize") int pageSize,
            @Query("page") int page
    );

    // API lấy danh sách Alarm của Tenant từ ThingsBoard
    @GET("api/alarms")
    Call<JsonObject> getTenantAlarms(
            @Query("pageSize") int pageSize,
            @Query("page") int page,
            @Query("sortProperty") String sortProperty,
            @Query("sortOrder") String sortOrder
    );

    // API lấy danh sách Alarm theo thiết bị cụ thể
    @GET("api/alarm/{entityType}/{entityId}")
    Call<JsonObject> getEntityAlarms(
            @Path("entityType") String entityType,
            @Path("entityId") String entityId,
            @Query("pageSize") int pageSize,
            @Query("page") int page,
            @Query("sortProperty") String sortProperty,
            @Query("sortOrder") String sortOrder
    );
}
