package com.example.myapp.ui.viewmodel;

import android.app.Application;

import androidx.annotation.NonNull;
import androidx.lifecycle.AndroidViewModel;
import androidx.lifecycle.LiveData;
import androidx.lifecycle.MutableLiveData;

import com.example.myapp.data.local.SessionManager;
import com.example.myapp.data.remote.AgriApiService;
import com.example.myapp.data.remote.ApiClient;
import com.example.myapp.data.remote.ThingsBoardParser;
import com.google.gson.JsonObject;

import retrofit2.Call;
import retrofit2.Callback;
import retrofit2.Response;

public class AuthViewModel extends AndroidViewModel {

    private final AgriApiService apiService;
    private final SessionManager sessionManager;

    private final MutableLiveData<Boolean> isLoading = new MutableLiveData<>(false);
    private final MutableLiveData<String> loginResult = new MutableLiveData<>();
    private final MutableLiveData<String> registerResult = new MutableLiveData<>();
    private final MutableLiveData<String> forgotPasswordResult = new MutableLiveData<>();
    private final MutableLiveData<String> errorMessage = new MutableLiveData<>();

    public AuthViewModel(@NonNull Application application) {
        super(application);
        sessionManager = SessionManager.getInstance(application);
        apiService = ApiClient.getClient(application).create(AgriApiService.class);
    }

    // ───── Getters cho UI observe ─────
    public LiveData<Boolean> isLoading() { return isLoading; }
    public LiveData<String> getLoginResult() { return loginResult; }
    public LiveData<String> getRegisterResult() { return registerResult; }
    public LiveData<String> getForgotPasswordResult() { return forgotPasswordResult; }
    public LiveData<String> getErrorMessage() { return errorMessage; }

    public String getServerUrl() {
        return sessionManager.getServerUrl();
    }

    public boolean setServerUrl(String url) {
        boolean saved = sessionManager.setServerUrl(url);
        if (saved) {
            ApiClient.resetClient();
        }
        return saved;
    }

    private AgriApiService getApiService() {
        return ApiClient.getClient(getApplication()).create(AgriApiService.class);
    }

    // ───── ĐĂNG NHẬP ─────
    public void login(String email, String password) {
        ApiClient.resetAuthErrorEvent();

        // Backdoor cho Mock Admin nếu người dùng muốn kiểm thử offline
        if ("mockadmin".equals(email) && "admin".equals(password)) {
            sessionManager.saveUserEmail("mockadmin");
            sessionManager.saveToken("mock_admin_token");
            com.example.myapp.data.repository.AgriRepositoryImpl.getInstance(getApplication())
                    .injectMockAdminData();
            loginResult.postValue("OK");
            return;
        }

        isLoading.setValue(true);

        JsonObject body = new JsonObject();
        body.addProperty("username", email);
        body.addProperty("password", password);

        getApiService().login(body).enqueue(new Callback<JsonObject>() {
            @Override
            public void onResponse(Call<JsonObject> call, Response<JsonObject> response) {
                if (response.isSuccessful() && response.body() != null) {
                    JsonObject data = response.body();
                    // ThingsBoard trả về trường "token" chứa JWT
                    String token = data.has("token") ? data.get("token").getAsString() : null;
                    if (token != null) {
                        ApiClient.resetAuthErrorEvent();
                        sessionManager.clearActiveDevice();
                        sessionManager.saveUserEmail(email);
                        sessionManager.saveToken(token);

                        // Xóa sạch cache mock/tài khoản cũ rồi đồng bộ danh sách thiết bị & dữ liệu thật từ ThingsBoard
                        java.util.concurrent.Executors.newSingleThreadExecutor().execute(() -> {
                            com.example.myapp.data.repository.AgriRepositoryImpl repo =
                                    com.example.myapp.data.repository.AgriRepositoryImpl.getInstance(getApplication());
                            repo.clearLocalDataSync();
                            repo.syncTenantDevicesSync();
                            repo.syncDataSync();
                            isLoading.postValue(false);
                            loginResult.postValue("OK");
                        });
                    } else {
                        isLoading.postValue(false);
                        errorMessage.postValue("Phản hồi không hợp lệ từ server");
                    }
                } else {
                    isLoading.postValue(false);
                    errorMessage.postValue("Sai tài khoản hoặc mật khẩu (Mã lỗi " + response.code() + ")");
                }
            }

            @Override
            public void onFailure(Call<JsonObject> call, Throwable t) {
                isLoading.postValue(false);
                android.util.Log.e("API_ERROR", "Lỗi mạng chi tiết (Login): ", t);
                errorMessage.postValue("Lỗi kết nối tới Server: " + t.getMessage());
            }
        });
    }

    // ───── ĐĂNG KÝ TENANT MỚI TRÊN THINGSBOARD ─────
    public void register(String email, String password, String deviceName) {
        String cleanEmail = email != null ? email.trim() : "";
        String cleanPassword = password != null ? password : "";
        String cleanDeviceName = deviceName != null ? deviceName.trim() : "";

        isLoading.setValue(true);
        java.util.concurrent.Executors.newSingleThreadExecutor().execute(() -> {
            String sysToken = null;
            String createdTenantId = null;
            try {
                AgriApiService api = getApiService();

                // 1. Đăng nhập quyền SysAdmin ThingsBoard
                JsonObject sysLogin = new JsonObject();
                sysLogin.addProperty("username", "sysadmin@thingsboard.org");
                sysLogin.addProperty("password", "sysadmin");

                Response<JsonObject> sysRes = api.login(sysLogin).execute();
                if (!sysRes.isSuccessful() || sysRes.body() == null || !sysRes.body().has("token")) {
                    String detail = extractResponseError(sysRes);
                    if (sysRes.code() == 401) {
                        postError("Không thể xác thực quyền quản trị hệ thống trên server (401). " + detail);
                    } else {
                        postError("Đăng ký thất bại: " + detail);
                    }
                    return;
                }
                sysToken = "Bearer " + sysRes.body().get("token").getAsString();

                // 2. Tạo Tenant mới (kèm email để tránh trùng title khi nhiều tài khoản đặt cùng tên trạm)
                JsonObject tenantReq = new JsonObject();
                String farmTitle = !cleanDeviceName.isEmpty()
                        ? "Nông trại " + cleanDeviceName + " (" + cleanEmail + ")"
                        : "Nông trại " + cleanEmail;
                tenantReq.addProperty("title", farmTitle);
                tenantReq.addProperty("email", cleanEmail);

                Response<JsonObject> tenantRes = api.createTenant(sysToken, tenantReq).execute();
                if (!tenantRes.isSuccessful() || tenantRes.body() == null || !tenantRes.body().has("id")) {
                    postError("Tạo nông trại thất bại: " + extractResponseError(tenantRes));
                    return;
                }
                createdTenantId = tenantRes.body().getAsJsonObject("id").get("id").getAsString();

                // 3. Tạo tài khoản Tenant Admin cho nông trại vừa tạo
                JsonObject userReq = new JsonObject();
                JsonObject tIdObj = new JsonObject();
                tIdObj.addProperty("entityType", "TENANT");
                tIdObj.addProperty("id", createdTenantId);
                userReq.add("tenantId", tIdObj);
                userReq.addProperty("email", cleanEmail);
                userReq.addProperty("authority", "TENANT_ADMIN");
                userReq.addProperty("firstName", "Chủ");
                userReq.addProperty("lastName", "Trang trại");

                Response<JsonObject> userRes = api.createUser(sysToken, userReq).execute();
                if (!userRes.isSuccessful() || userRes.body() == null || !userRes.body().has("id")) {
                    rollbackTenantQuietly(api, sysToken, createdTenantId);
                    postError("Tạo tài khoản thất bại: " + extractResponseError(userRes));
                    return;
                }
                String userId = userRes.body().getAsJsonObject("id").get("id").getAsString();

                // 4. Lấy link kích hoạt và trích xuất token
                Response<okhttp3.ResponseBody> linkRes = api.getActivationLink(sysToken, userId).execute();
                if (!linkRes.isSuccessful() || linkRes.body() == null) {
                    rollbackTenantQuietly(api, sysToken, createdTenantId);
                    postError("Không thể lấy mã kích hoạt tài khoản: " + extractResponseError(linkRes));
                    return;
                }
                String link = linkRes.body().string();
                String activateToken = ThingsBoardParser.extractActivationToken(link);
                if (activateToken == null || activateToken.isEmpty()) {
                    rollbackTenantQuietly(api, sysToken, createdTenantId);
                    postError("Không tìm thấy mã kích hoạt tài khoản.");
                    return;
                }

                // 5. Kích hoạt tài khoản và đặt mật khẩu người dùng đã nhập
                JsonObject actReq = new JsonObject();
                actReq.addProperty("activateToken", activateToken);
                actReq.addProperty("password", cleanPassword);

                Response<JsonObject> actRes = api.activateUser(actReq).execute();
                if (!actRes.isSuccessful() || actRes.body() == null || !actRes.body().has("token")) {
                    rollbackTenantQuietly(api, sysToken, createdTenantId);
                    postError("Kích hoạt tài khoản thất bại: " + extractResponseError(actRes));
                    return;
                }
                String userToken = "Bearer " + actRes.body().get("token").getAsString();

                // 6. Tạo thiết bị đo mặc định cho Tenant
                if (!cleanDeviceName.isEmpty()) {
                    JsonObject devReq = new JsonObject();
                    devReq.addProperty("name", cleanDeviceName);
                    devReq.addProperty("type", "default");
                    devReq.addProperty("label", "Trạm quan trắc nông nghiệp");
                    try {
                        Response<JsonObject> devRes = api.createDevice(userToken, devReq).execute();
                        if (!devRes.isSuccessful()) {
                            android.util.Log.w("REGISTER_WARN", "Tạo thiết bị mặc định thất bại: HTTP " + devRes.code());
                        }
                    } catch (Exception e) {
                        android.util.Log.w("REGISTER_WARN", "Lỗi tạo thiết bị mặc định: " + e.getMessage());
                    }
                }

                // Hoàn tất thành công
                isLoading.postValue(false);
                registerResult.postValue("OK");

            } catch (Exception e) {
                if (sysToken != null && createdTenantId != null) {
                    rollbackTenantQuietly(getApiService(), sysToken, createdTenantId);
                }
                isLoading.postValue(false);
                android.util.Log.e("REGISTER_ERROR", "Lỗi tạo tài khoản: ", e);
                errorMessage.postValue("Lỗi kết nối khi đăng ký: " + e.getMessage());
            }
        });
    }

    private void rollbackTenantQuietly(AgriApiService api, String sysToken, String tenantId) {
        if (sysToken == null || tenantId == null || tenantId.isEmpty()) {
            return;
        }
        try {
            api.deleteTenant(sysToken, tenantId).execute();
        } catch (Exception e) {
            android.util.Log.w("REGISTER_ROLLBACK", "Không thể rollback Tenant " + tenantId + ": " + e.getMessage());
        }
    }

    private String extractResponseError(Response<?> response) {
        if (response == null) {
            return "Không nhận được phản hồi từ server";
        }
        String rawBody = null;
        try {
            if (response.errorBody() != null) {
                rawBody = response.errorBody().string();
            }
        } catch (Exception ignored) {
        }
        return ThingsBoardParser.extractThingsBoardErrorMessage(response.code(), rawBody);
    }

    private void postError(String message) {
        isLoading.postValue(false);
        errorMessage.postValue(message);
    }

    // ───── QUÊN MẬT KHẨU (THINGSBOARD REST API) ─────
    public void forgotPassword(String email) {
        isLoading.setValue(true);

        JsonObject body = new JsonObject();
        body.addProperty("email", email);

        getApiService().resetPasswordByEmail(body).enqueue(new Callback<Void>() {
            @Override
            public void onResponse(Call<Void> call, Response<Void> response) {
                isLoading.postValue(false);
                if (response.isSuccessful()) {
                    forgotPasswordResult.postValue("OK");
                } else if (response.code() == 404) {
                    errorMessage.postValue("Không tìm thấy tài khoản với email này trên hệ thống!");
                } else {
                    errorMessage.postValue("Lỗi gửi email (" + response.code() + "). Hãy kiểm tra cấu hình Mail Server trên ThingsBoard.");
                }
            }

            @Override
            public void onFailure(Call<Void> call, Throwable t) {
                isLoading.postValue(false);
                android.util.Log.e("API_ERROR", "Lỗi mạng chi tiết (Forgot Password): ", t);
                errorMessage.postValue("Lỗi kết nối tới Server: " + t.getMessage());
            }
        });
    }
}
