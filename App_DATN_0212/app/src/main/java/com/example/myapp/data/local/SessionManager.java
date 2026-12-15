package com.example.myapp.data.local;

import android.content.Context;
import android.content.SharedPreferences;
import android.util.Base64;
import android.util.Log;

import androidx.security.crypto.EncryptedSharedPreferences;
import androidx.security.crypto.MasterKey;

import com.example.myapp.BuildConfig;
import com.google.gson.Gson;
import com.google.gson.JsonObject;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.util.Locale;

import okhttp3.HttpUrl;

public class SessionManager {

    private static final String PREF_NAME = "agri_secure_prefs";
    private static final String KEY_TOKEN = "jwt_token";
    private static final String KEY_USER_EMAIL = "user_email";
    private static final String KEY_IS_LOGGED_IN = "is_logged_in";
    private static final String KEY_SERVER_URL = "server_url";
    private static final String KEY_DEFAULT_SERVER_URL = "default_server_url";
    private static final String KEY_ACTIVE_DEVICE_ID = "active_device_id";
    private static final String KEY_ACTIVE_DEVICE_NAME = "active_device_name";
    private static final String KEY_ACTIVE_DEVICE_ACTIVE = "active_device_active";
    private static final String KEY_ACTIVE_DEVICE_USER_SELECTED = "active_device_user_selected";
    private static final String KEY_REAL_SERVER_MIGRATED = "real_server_migrated_v2";
    private static final String FALLBACK_SERVER_URL = "https://emission-entertain-deprive.ngrok-free.dev/";
    public static final String DEFAULT_SERVER_URL = resolveDefaultServerUrl();
    
    private static volatile SessionManager instance;
    private final SharedPreferences sharedPreferences;

    private SessionManager(Context context) {
        SharedPreferences prefs;
        try {
            MasterKey masterKey = new MasterKey.Builder(context.getApplicationContext())
                    .setKeyScheme(MasterKey.KeyScheme.AES256_GCM)
                    .build();

            prefs = EncryptedSharedPreferences.create(
                    context.getApplicationContext(),
                    PREF_NAME,
                    masterKey,
                    EncryptedSharedPreferences.PrefKeyEncryptionScheme.AES256_SIV,
                    EncryptedSharedPreferences.PrefValueEncryptionScheme.AES256_GCM
            );
        } catch (GeneralSecurityException | IOException e) {
            // Log chi tiết lỗi ra Logcat thay vì printStackTrace() (không hiển thị trên Logcat API 37)
            Log.e("SessionManager", "Khởi tạo EncryptedSharedPreferences thất bại, dùng fallback.", e);
            // Fallback to normal SharedPreferences if encryption fails
            prefs = context.getApplicationContext().getSharedPreferences(PREF_NAME, Context.MODE_PRIVATE);
        }
        this.sharedPreferences = prefs;
        syncDefaultServerUrlIfChanged();
        migrateLegacyMockSession();
    }

    public static SessionManager getInstance(Context context) {
        if (instance == null) {
            synchronized (SessionManager.class) {
                if (instance == null) {
                    instance = new SessionManager(context);
                }
            }
        }
        return instance;
    }

    public void saveToken(String token) {
        sharedPreferences.edit()
                .putString(KEY_TOKEN, token)
                .putBoolean(KEY_IS_LOGGED_IN, true)
                .apply();
    }

    public void saveUserEmail(String email) {
        if (email == null) {
            return;
        }
        String normalized = email.trim().toLowerCase(Locale.ROOT);
        if (normalized.isEmpty()) {
            return;
        }
        sharedPreferences.edit()
                .putString(KEY_USER_EMAIL, normalized)
                .apply();
    }

    public String getUserEmail() {
        return sharedPreferences.getString(KEY_USER_EMAIL, null);
    }

    /**
     * Khóa định danh tài khoản hiện tại để tách biệt lịch sử chat AI theo từng user.
     */
    public String getCurrentAccountKey() {
        return resolveAccountKey(getUserEmail(), getToken());
    }

    public static String resolveAccountKey(String savedEmail, String jwtToken) {
        if (savedEmail != null && !savedEmail.trim().isEmpty()) {
            return savedEmail.trim().toLowerCase(Locale.ROOT);
        }
        if ("mock_admin_token".equals(jwtToken)) {
            return "mockadmin";
        }
        String subject = extractSubjectFromJwt(jwtToken);
        if (subject != null && !subject.isEmpty()) {
            return subject;
        }
        return "guest";
    }

    public static String extractSubjectFromJwt(String jwtToken) {
        if (jwtToken == null || jwtToken.trim().isEmpty()) {
            return null;
        }
        String[] parts = jwtToken.trim().split("\\.");
        if (parts.length < 2 || parts[1].isEmpty()) {
            return null;
        }
        try {
            byte[] decodedBytes = decodeBase64Url(parts[1]);
            String payloadJson = new String(decodedBytes, StandardCharsets.UTF_8);
            JsonObject payload = new Gson().fromJson(payloadJson, JsonObject.class);
            if (payload == null) {
                return null;
            }
            if (payload.has("sub") && !payload.get("sub").isJsonNull()) {
                String sub = payload.get("sub").getAsString().trim();
                if (!sub.isEmpty()) {
                    return sub.toLowerCase(Locale.ROOT);
                }
            }
            if (payload.has("userId") && !payload.get("userId").isJsonNull()) {
                String userId = payload.get("userId").getAsString().trim();
                if (!userId.isEmpty()) {
                    return userId.toLowerCase(Locale.ROOT);
                }
            }
        } catch (Exception ignored) {
        }
        return null;
    }

    private static byte[] decodeBase64Url(String input) {
        // Dùng java.util.Base64 nếu chạy trên JVM unit test (android.util.Base64 bị mock mặc định)
        try {
            return java.util.Base64.getUrlDecoder().decode(input);
        } catch (Throwable ignored) {
            return Base64.decode(input, Base64.URL_SAFE | Base64.NO_WRAP | Base64.NO_PADDING);
        }
    }

    public String getToken() {
        return sharedPreferences.getString(KEY_TOKEN, null);
    }

    public boolean isLoggedIn() {
        return sharedPreferences.getBoolean(KEY_IS_LOGGED_IN, false);
    }

    public static boolean isEmulator() {
        return android.os.Build.FINGERPRINT.startsWith("generic")
                || android.os.Build.FINGERPRINT.startsWith("unknown")
                || android.os.Build.MODEL.contains("google_sdk")
                || android.os.Build.MODEL.contains("Emulator")
                || android.os.Build.MODEL.contains("Android SDK built for x86")
                || android.os.Build.MANUFACTURER.contains("Genymotion")
                || android.os.Build.BRAND.startsWith("generic")
                || android.os.Build.DEVICE.startsWith("generic")
                || android.os.Build.PRODUCT.contains("sdk_google")
                || android.os.Build.HARDWARE.contains("goldfish")
                || android.os.Build.HARDWARE.contains("ranchu");
    }

    private static String resolveDefaultServerUrl() {
        String configured = normalizeServerUrl(BuildConfig.SERVER_URL);
        return configured != null ? configured : FALLBACK_SERVER_URL;
    }

    /**
     * Chuẩn hóa và kiểm tra tính hợp lệ của Server URL cho Retrofit.
     */
    public static String normalizeServerUrl(String serverUrl) {
        if (serverUrl == null) {
            return null;
        }
        String trimmed = serverUrl.trim();
        if (trimmed.isEmpty()) {
            return null;
        }
        String lower = trimmed.toLowerCase(Locale.ROOT);
        if (!lower.startsWith("http://") && !lower.startsWith("https://")) {
            if (lower.startsWith("127.0.0.1")
                    || lower.startsWith("10.")
                    || lower.startsWith("192.168.")
                    || lower.startsWith("172.")
                    || lower.startsWith("localhost")) {
                trimmed = "http://" + trimmed;
            } else {
                trimmed = "https://" + trimmed;
            }
        }
        if (!trimmed.endsWith("/")) {
            trimmed += "/";
        }
        HttpUrl parsed = HttpUrl.parse(trimmed);
        return parsed != null ? parsed.toString() : null;
    }

    private void syncDefaultServerUrlIfChanged() {
        String currentDefault = getDefaultServerUrl();
        String lastDefault = sharedPreferences.getString(KEY_DEFAULT_SERVER_URL, null);
        if (currentDefault.equals(lastDefault)) {
            return;
        }

        String savedUrl = sharedPreferences.getString(KEY_SERVER_URL, null);
        SharedPreferences.Editor editor = sharedPreferences.edit();
        editor.putString(KEY_DEFAULT_SERVER_URL, currentDefault);

        // Khi nâng cấp từ bản cũ (chưa lưu lastDefault) hoặc đang dùng URL mặc định trước đó,
        // tự động chuyển sang URL mặc định mới từ cấu hình build.
        if (savedUrl != null && (lastDefault == null || savedUrl.equals(lastDefault))) {
            editor.putString(KEY_SERVER_URL, currentDefault);
        }
        editor.apply();
    }

    public static String getDefaultServerUrl() {
        return DEFAULT_SERVER_URL;
    }

    public boolean setServerUrl(String serverUrl) {
        String normalized = normalizeServerUrl(serverUrl);
        if (normalized == null) {
            return false;
        }
        sharedPreferences.edit()
                .putString(KEY_SERVER_URL, normalized)
                .apply();
        return true;
    }

    public String getServerUrl() {
        String saved = sharedPreferences.getString(KEY_SERVER_URL, null);
        String normalized = normalizeServerUrl(saved);
        return normalized != null ? normalized : getDefaultServerUrl();
    }

    private void migrateLegacyMockSession() {
        if (sharedPreferences.getBoolean(KEY_REAL_SERVER_MIGRATED, false)) {
            return;
        }
        if ("mock_admin_token".equals(getToken())) {
            clearSession();
        } else {
            // Reset lựa chọn thiết bị cũ một lần để app tự chọn thiết bị có telemetry mới nhất
            clearActiveDevice();
        }
        sharedPreferences.edit()
                .putBoolean(KEY_REAL_SERVER_MIGRATED, true)
                .apply();
    }

    public void setActiveDeviceId(String deviceId) {
        sharedPreferences.edit()
                .putString(KEY_ACTIVE_DEVICE_ID, deviceId)
                .apply();
    }

    public String getActiveDeviceId() {
        return sharedPreferences.getString(KEY_ACTIVE_DEVICE_ID, null);
    }

    public void setActiveDeviceName(String deviceName) {
        sharedPreferences.edit()
                .putString(KEY_ACTIVE_DEVICE_NAME, deviceName)
                .apply();
    }

    public String getActiveDeviceName() {
        return sharedPreferences.getString(KEY_ACTIVE_DEVICE_NAME, null);
    }

    public void setActiveDeviceActive(boolean isActive) {
        sharedPreferences.edit()
                .putBoolean(KEY_ACTIVE_DEVICE_ACTIVE, isActive)
                .apply();
    }

    public boolean isActiveDeviceActive() {
        return sharedPreferences.getBoolean(KEY_ACTIVE_DEVICE_ACTIVE, false);
    }

    public boolean isActiveDeviceUserSelected() {
        return sharedPreferences.getBoolean(KEY_ACTIVE_DEVICE_USER_SELECTED, false);
    }

    public void setActiveDevice(String deviceId, String deviceName, boolean isActive) {
        setActiveDevice(deviceId, deviceName, isActive, isActiveDeviceUserSelected());
    }

    public void setActiveDevice(String deviceId, String deviceName, boolean isActive, boolean userSelected) {
        sharedPreferences.edit()
                .putString(KEY_ACTIVE_DEVICE_ID, deviceId)
                .putString(KEY_ACTIVE_DEVICE_NAME, deviceName)
                .putBoolean(KEY_ACTIVE_DEVICE_ACTIVE, isActive)
                .putBoolean(KEY_ACTIVE_DEVICE_USER_SELECTED, userSelected)
                .apply();
    }

    public void clearActiveDevice() {
        sharedPreferences.edit()
                .remove(KEY_ACTIVE_DEVICE_ID)
                .remove(KEY_ACTIVE_DEVICE_NAME)
                .remove(KEY_ACTIVE_DEVICE_ACTIVE)
                .remove(KEY_ACTIVE_DEVICE_USER_SELECTED)
                .apply();
    }

    public void clearSession() {
        String savedServerUrl = sharedPreferences.getString(KEY_SERVER_URL, null);
        String savedDefaultUrl = sharedPreferences.getString(KEY_DEFAULT_SERVER_URL, null);
        boolean migrated = sharedPreferences.getBoolean(KEY_REAL_SERVER_MIGRATED, false);
        sharedPreferences.edit().clear().apply();
        // Giữ lại server URL và cấu hình mặc định đã lưu
        SharedPreferences.Editor editor = sharedPreferences.edit();
        if (savedDefaultUrl != null) {
            editor.putString(KEY_DEFAULT_SERVER_URL, savedDefaultUrl);
        }
        if (savedServerUrl != null) {
            editor.putString(KEY_SERVER_URL, savedServerUrl);
        }
        if (migrated) {
            editor.putBoolean(KEY_REAL_SERVER_MIGRATED, true);
        }
        editor.apply();
    }
}
