package com.example.myapp.ui.viewmodel;

import android.app.Application;
import android.os.Looper;
import android.util.Log;

import androidx.annotation.NonNull;
import androidx.lifecycle.AndroidViewModel;
import androidx.lifecycle.LiveData;
import androidx.lifecycle.MutableLiveData;
import androidx.lifecycle.Observer;

import com.example.myapp.BuildConfig;
import com.example.myapp.data.local.AppDatabase;
import com.example.myapp.data.local.SessionManager;
import com.example.myapp.data.local.dao.AgriDao;
import com.example.myapp.data.local.entities.ChatMessageEntity;
import com.example.myapp.data.local.entities.SensorDataEntity;
import com.example.myapp.data.remote.SingleLiveEvent;
import com.example.myapp.domain.model.ChatMessage;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;

import okhttp3.MediaType;
import okhttp3.OkHttpClient;
import okhttp3.Request;
import okhttp3.RequestBody;
import okhttp3.Response;
import okhttp3.ResponseBody;

/**
 * ChatViewModel — Kết nối trực tiếp Google Gemini REST API qua OkHttp,
 * trả lời súc tích theo từng loại cây trồng và lưu lịch sử hội thoại theo từng tài khoản trong Room.
 */
public class ChatViewModel extends AndroidViewModel {

    private static final String TAG = "ChatViewModel";
    private static final String GEMINI_ERROR_TAG = "GEMINI_ERROR";
    private static final String THINKING_MARKER = "__THINKING__";
    private static final int MAX_MULTI_TURN_MESSAGES = 20;

    public static final String WELCOME_MESSAGE =
            "Xin chào! Tôi là trợ lý AI tư vấn kỹ thuật nông nghiệp.\n\n" +
            "Hiện bạn đang muốn tư vấn cho loại cây trồng nào?\n" +
            "• Chọn gợi ý bên dưới hoặc nhắn: [tên cây] + [giai đoạn/vấn đề]";

    public static final String SYSTEM_INSTRUCTION =
            "Bạn là trợ lý AI chuyên tư vấn kỹ thuật nông nghiệp. Luôn trả lời NGẮN GỌN, SÚC TÍCH, ĐI THẲNG VÀO TRỌNG TÂM.\n\n" +
            "Quy tắc độ dài & trình bày:\n" +
            "- Giới hạn 3–5 gạch đầu dòng ngắn gọn (khoảng 60–110 từ), câu đơn rõ ý.\n" +
            "- KHÔNG mở bài/kết bài rườm rà, KHÔNG lặp lại câu hỏi của người dùng.\n" +
            "- Khi cần hỏi thêm, chỉ hỏi tối đa 1–2 câu ngắn nhất.\n\n" +
            "Nguyên tắc chuyên môn bắt buộc:\n" +
            "1. Xác định cây trồng: Nếu chưa rõ loại cây, KHÔNG đoán mò phác đồ. Hỏi ngắn: \"Bạn đang trồng cây gì (và giai đoạn nào)?\" kèm 3 gợi ý siêu ngắn để chọn.\n" +
            "2. Đã biết cây trồng: Bám sát giai đoạn sinh trưởng (cây con/ra hoa/nuôi trái/thu hoạch), triệu chứng và hình thức trồng (đất/nhà màng); thiếu ý nào hỏi ngắn ý đó.\n" +
            "3. Khách quan: Dựa vào dữ liệu cảm biến đính kèm (nếu có), chỉ nêu chỉ số liên quan/bất thường; thiếu số đo thực địa phải nêu ngắn gọn mức tham khảo.\n" +
            "4. Không bịa đặt thông tin kỹ thuật: Chỉ đưa liều phân bón/thuốc BVTV khi đủ thông tin cây và điều kiện; luôn nhắc đối chiếu nhãn thuốc hoặc khuyến cáo địa phương.";

    private static final MediaType JSON_MEDIA_TYPE = MediaType.parse("application/json; charset=utf-8");

    private final Object historyLock = new Object();
    private final List<ChatMessage> messageStore = new ArrayList<>();
    private final MutableLiveData<List<ChatMessage>> messages =
            new MutableLiveData<>(new ArrayList<>());
    private final SingleLiveEvent<String> speakReplyEvent = new SingleLiveEvent<>();

    private final ExecutorService executor = Executors.newSingleThreadExecutor();
    private final OkHttpClient okHttpClient;

    private final SessionManager sessionManager;
    private final AgriDao agriDao;
    private final LiveData<SensorDataEntity> sensorLiveData;
    private SensorDataEntity latestSensorData;
    private final Observer<SensorDataEntity> sensorObserver;

    private String currentAccountKey;
    private long historyGeneration = 0;

    public ChatViewModel(@NonNull Application application) {
        super(application);

        this.sessionManager = SessionManager.getInstance(application);
        this.agriDao = AppDatabase.getDatabase(application).agriDao();
        this.sensorLiveData = agriDao.getLatestSensorData();
        this.currentAccountKey = sessionManager.getCurrentAccountKey();

        this.okHttpClient = new OkHttpClient.Builder()
                .connectTimeout(15, TimeUnit.SECONDS)
                .readTimeout(15, TimeUnit.SECONDS)
                .writeTimeout(15, TimeUnit.SECONDS)
                .build();

        resetStoreToWelcomeLocked();
        loadAccountHistoryAsync(this.currentAccountKey, this.historyGeneration);

        sensorObserver = data -> this.latestSensorData = data;
        sensorLiveData.observeForever(sensorObserver);
    }

    public LiveData<List<ChatMessage>> getMessages() {
        return messages;
    }

    public LiveData<String> getSpeakReplyEvent() {
        return speakReplyEvent;
    }

    public void resetSpeakReplyEvent() {
        speakReplyEvent.reset();
    }

    /**
     * Kiểm tra nếu tài khoản hiện tại thay đổi (ví dụ vừa đăng nhập tài khoản khác) thì tải lại lịch sử tương ứng.
     */
    public void refreshAccountSessionIfChanged() {
        String latestAccountKey = sessionManager.getCurrentAccountKey();
        long targetGeneration;
        synchronized (historyLock) {
            if (latestAccountKey.equals(currentAccountKey)) {
                return;
            }
            currentAccountKey = latestAccountKey;
            historyGeneration++;
            targetGeneration = historyGeneration;
            resetStoreToWelcomeLocked();
        }
        loadAccountHistoryAsync(latestAccountKey, targetGeneration);
    }

    /**
     * Xóa toàn bộ lịch sử trò chuyện của tài khoản hiện tại và đặt lại tin nhắn chào mừng.
     */
    public void clearHistory() {
        speakReplyEvent.reset();
        String accountToClear;
        synchronized (historyLock) {
            historyGeneration++;
            accountToClear = currentAccountKey;
            resetStoreToWelcomeLocked();
        }
        executor.execute(() -> agriDao.deleteChatMessagesByAccount(accountToClear));
    }

    public void sendMessage(String userText) {
        sendMessage(userText, false);
    }

    /**
     * Gửi tin nhắn đến Gemini với ngữ cảnh lịch sử hội thoại theo tài khoản và dữ liệu IoT.
     * Nếu fromVoice = true, phản hồi của AI sẽ được phát sự kiện đọc thành tiếng (TTS).
     */
    public void sendMessage(String userText, boolean fromVoice) {
        if (userText == null || userText.trim().isEmpty()) return;

        refreshAccountSessionIfChanged();
        String trimmedUserText = userText.trim();

        final String accountSnapshot;
        final long generationSnapshot;
        final List<ChatMessage> historySnapshot;

        synchronized (historyLock) {
            accountSnapshot = currentAccountKey;
            generationSnapshot = historyGeneration;
            messageStore.add(new ChatMessage(trimmedUserText, true));
            publishStoreSnapshotLocked();
            historySnapshot = new ArrayList<>(messageStore);
        }

        persistChatMessageAsync(accountSnapshot, trimmedUserText, true, generationSnapshot);

        // Kiểm tra & xử lý Lệnh điều khiển giọng nói (Voice Command)
        String voiceCommandReply = checkAndExecuteVoiceCommand(trimmedUserText);
        if (voiceCommandReply != null) {
            String fullReply = "🎙️ " + voiceCommandReply;
            synchronized (historyLock) {
                if (generationSnapshot == historyGeneration && accountSnapshot.equals(currentAccountKey)) {
                    messageStore.add(new ChatMessage(fullReply, false));
                    publishStoreSnapshotLocked();
                }
            }
            persistChatMessageAsync(accountSnapshot, fullReply, false, generationSnapshot);
            if (fromVoice) {
                speakReplyEvent.postValue(fullReply);
            }
            return;
        }

        String apiKey = BuildConfig.GEMINI_API_KEY;
        if (apiKey == null || apiKey.trim().isEmpty()) {
            Log.e(GEMINI_ERROR_TAG, "sendMessage() bị chặn: GEMINI_API_KEY rỗng.");
            String keyError = "Lỗi hệ thống: Không tìm thấy API Key của AI. " +
                    "Vui lòng kiểm tra local.properties và build lại ứng dụng.";
            synchronized (historyLock) {
                if (generationSnapshot == historyGeneration) {
                    messageStore.add(new ChatMessage(keyError, false));
                    publishStoreSnapshotLocked();
                }
            }
            if (fromVoice) {
                speakReplyEvent.postValue(keyError);
            }
            return;
        }

        synchronized (historyLock) {
            messageStore.add(new ChatMessage(THINKING_MARKER, false));
            publishStoreSnapshotLocked();
        }

        executor.execute(() -> callGeminiApiRest(
                trimmedUserText, historySnapshot, apiKey, fromVoice, accountSnapshot, generationSnapshot));
    }

    private void loadAccountHistoryAsync(String accountKey, long expectedGeneration) {
        executor.execute(() -> {
            List<ChatMessageEntity> saved = agriDao.getChatMessagesByAccountSync(accountKey);
            synchronized (historyLock) {
                if (expectedGeneration != historyGeneration || !accountKey.equals(currentAccountKey)) {
                    return;
                }
                List<ChatMessage> merged = new ArrayList<>();
                merged.add(new ChatMessage(WELCOME_MESSAGE, false));
                if (saved != null) {
                    for (ChatMessageEntity entity : saved) {
                        merged.add(new ChatMessage(entity.messageText, entity.isFromUser));
                    }
                }
                // Giữ lại các tin nhắn người dùng kịp gửi trước khi tải xong từ DB
                if (messageStore.size() > 1) {
                    for (int i = 1; i < messageStore.size(); i++) {
                        merged.add(messageStore.get(i));
                    }
                }
                messageStore.clear();
                messageStore.addAll(merged);
                publishStoreSnapshotLocked();
            }
        });
    }

    private void persistChatMessageAsync(
            String accountKey, String text, boolean isFromUser, long expectedGeneration) {
        executor.execute(() -> {
            synchronized (historyLock) {
                if (expectedGeneration != historyGeneration || !accountKey.equals(currentAccountKey)) {
                    return;
                }
            }
            agriDao.insertChatMessage(
                    new ChatMessageEntity(accountKey, text, isFromUser, System.currentTimeMillis()));
        });
    }

    private void resetStoreToWelcomeLocked() {
        messageStore.clear();
        messageStore.add(new ChatMessage(WELCOME_MESSAGE, false));
        publishStoreSnapshotLocked();
    }

    private void publishStoreSnapshotLocked() {
        List<ChatMessage> snapshot = new ArrayList<>(messageStore);
        if (Looper.myLooper() == Looper.getMainLooper()) {
            messages.setValue(snapshot);
        } else {
            messages.postValue(snapshot);
        }
    }

    /**
     * Lọc và giới hạn lịch sử hội thoại gần nhất gửi cho Gemini (bắt đầu bằng tin nhắn user, loại WELCOME/THINKING).
     */
    @NonNull
    public static List<ChatMessage> extractRecentHistoryForPrompt(
            @NonNull List<ChatMessage> allMessages, int maxMessages) {
        List<ChatMessage> filtered = new ArrayList<>();
        for (int i = 0; i < allMessages.size(); i++) {
            ChatMessage msg = allMessages.get(i);
            if (msg == null || msg.getText() == null) continue;
            String text = msg.getText().trim();
            if (text.isEmpty() || THINKING_MARKER.equals(text)) continue;
            if (i == 0 && !msg.isFromUser()) continue;
            filtered.add(msg);
        }

        if (filtered.isEmpty()) {
            return Collections.emptyList();
        }
        int limit = maxMessages > 0 ? maxMessages : MAX_MULTI_TURN_MESSAGES;
        int start = Math.max(0, filtered.size() - limit);
        while (start < filtered.size() && !filtered.get(start).isFromUser()) {
            start++;
        }
        return new ArrayList<>(filtered.subList(start, filtered.size()));
    }

    private String checkAndExecuteVoiceCommand(String text) {
        if (text == null) return null;
        String lower = text.toLowerCase().trim();

        if (lower.contains("bật máy bơm") || lower.contains("mở máy bơm") || lower.contains("tưới nước")) {
            Log.d(TAG, "Lệnh giọng nói: Bật máy bơm");
            return "Đã nhận lệnh: Bật máy bơm tưới.";
        } else if (lower.contains("tắt máy bơm") || lower.contains("khóa máy bơm") || lower.contains("ngừng tưới")) {
            Log.d(TAG, "Lệnh giọng nói: Tắt máy bơm");
            return "Đã nhận lệnh: Tắt máy bơm an toàn.";
        } else if (lower.contains("bật đèn") || lower.contains("mở đèn")) {
            Log.d(TAG, "Lệnh giọng nói: Bật đèn");
            return "Đã nhận lệnh: Bật đèn khu vực canh tác.";
        } else if (lower.contains("tắt đèn") || lower.contains("khóa đèn")) {
            Log.d(TAG, "Lệnh giọng nói: Tắt đèn");
            return "Đã nhận lệnh: Tắt đèn khu vực canh tác.";
        }

        return null;
    }

    private JSONArray buildMultiTurnContents(List<ChatMessage> historySnapshot, String currentPrompt) {
        JSONArray contents = new JSONArray();
        List<ChatMessage> recent = extractRecentHistoryForPrompt(historySnapshot, MAX_MULTI_TURN_MESSAGES);

        for (int i = 0; i < recent.size(); i++) {
            ChatMessage msg = recent.get(i);
            String text = msg.getText();
            try {
                JSONObject contentObj = new JSONObject();
                contentObj.put("role", msg.isFromUser() ? "user" : "model");

                JSONArray parts = new JSONArray();
                JSONObject partObj = new JSONObject();
                if (msg.isFromUser() && i >= recent.size() - 2) {
                    partObj.put("text", buildPromptWithIoTContext(text));
                } else {
                    partObj.put("text", text);
                }
                parts.put(partObj);
                contentObj.put("parts", parts);
                contents.put(contentObj);
            } catch (Exception e) {
                Log.e(GEMINI_ERROR_TAG, "Lỗi đóng gói tin nhắn lịch sử: " + e.getMessage());
            }
        }

        if (contents.length() == 0) {
            try {
                JSONObject contentObj = new JSONObject();
                contentObj.put("role", "user");
                JSONArray parts = new JSONArray();
                JSONObject partObj = new JSONObject();
                partObj.put("text", buildPromptWithIoTContext(currentPrompt));
                parts.put(partObj);
                contentObj.put("parts", parts);
                contents.put(contentObj);
            } catch (Exception ignored) {
            }
        }

        return contents;
    }

    private void callGeminiApiRest(
            String currentPrompt,
            List<ChatMessage> historySnapshot,
            String apiKey,
            boolean fromVoice,
            String accountKey,
            long expectedGeneration) {
        String[] models = new String[]{
                "gemini-3.8-flash",
                "gemini-3.5-flash-lite",
                "gemini-3.1-flash-lite",
                "gemini-flash-lite-latest",
                "gemini-3.7-flash",
                "gemini-3.6-flash",
                "gemini-3.5-flash",
                "gemini-flash-latest"
        };
        String lastErrorMsg = null;

        for (int i = 0; i < models.length; i++) {
            String modelName = models[i];
            String url = "https://generativelanguage.googleapis.com/v1beta/models/" + modelName + ":generateContent?key=" + apiKey;

            try {
                JSONObject jsonBody = new JSONObject();

                JSONObject systemInstruction = new JSONObject();
                JSONArray sysParts = new JSONArray();
                JSONObject sysPartObj = new JSONObject();
                sysPartObj.put("text", SYSTEM_INSTRUCTION);
                sysParts.put(sysPartObj);
                systemInstruction.put("parts", sysParts);
                jsonBody.put("systemInstruction", systemInstruction);

                JSONObject generationConfig = new JSONObject();
                generationConfig.put("temperature", 0.35);
                jsonBody.put("generationConfig", generationConfig);

                JSONArray contents = buildMultiTurnContents(historySnapshot, currentPrompt);
                jsonBody.put("contents", contents);

                RequestBody body = RequestBody.create(jsonBody.toString(), JSON_MEDIA_TYPE);

                Request request = new Request.Builder()
                        .url(url)
                        .addHeader("Content-Type", "application/json")
                        .addHeader("X-goog-api-key", apiKey)
                        .post(body)
                        .build();

                try (Response response = okHttpClient.newCall(request).execute()) {
                    ResponseBody responseBody = response.body();
                    String responseStr = responseBody != null ? responseBody.string() : "";

                    if (response.isSuccessful()) {
                        JSONObject jsonResponse = new JSONObject(responseStr);
                        JSONArray candidates = jsonResponse.optJSONArray("candidates");
                        if (candidates != null && candidates.length() > 0) {
                            JSONObject firstCandidate = candidates.getJSONObject(0);
                            JSONObject content = firstCandidate.optJSONObject("content");
                            if (content != null) {
                                JSONArray resParts = content.optJSONArray("parts");
                                if (resParts != null && resParts.length() > 0) {
                                    String replyText = resParts.getJSONObject(0).optString("text", "");
                                    if (!replyText.trim().isEmpty()) {
                                        replaceThinkingMessageAsync(
                                                replyText.trim(), fromVoice, true, accountKey, expectedGeneration);
                                        return;
                                    }
                                }
                            }
                        }
                    } else {
                        Log.e(GEMINI_ERROR_TAG, "HTTP Error (" + modelName + ") " + response.code() + ": " + responseStr);

                        String googleApiErrorMsg = "";
                        try {
                            JSONObject errJson = new JSONObject(responseStr);
                            if (errJson.has("error")) {
                                googleApiErrorMsg = errJson.getJSONObject("error").optString("message", "");
                            }
                        } catch (Exception ignored) {
                        }

                        if ((response.code() == 503 || response.code() == 404 || response.code() == 429) && i < models.length - 1) {
                            Log.w(GEMINI_ERROR_TAG, "Model " + modelName + " bị lỗi (HTTP " + response.code() + "), tự động thử model tiếp theo...");
                            continue;
                        }

                        if (!googleApiErrorMsg.trim().isEmpty()) {
                            lastErrorMsg = "Lỗi kết nối AI (" + response.code() + "): " + googleApiErrorMsg;
                        } else if (response.code() == 401) {
                            lastErrorMsg = "Lỗi xác thực API Key (401). Vui lòng kiểm tra lại Key trên Google AI Studio.";
                        } else if (response.code() == 503) {
                            lastErrorMsg = "Máy chủ Gemini hiện đang quá tải (HTTP 503). Vui lòng bấm gửi lại sau vài giây!";
                        } else if (response.code() == 404) {
                            lastErrorMsg = "Lỗi 404: Endpoint hoặc Model Gemini chưa hỗ trợ.";
                        } else {
                            lastErrorMsg = "Lỗi kết nối máy chủ Gemini (" + response.code() + "). Vui lòng thử lại sau.";
                        }
                        break;
                    }
                }
            } catch (Exception e) {
                Log.e(GEMINI_ERROR_TAG, "Lỗi gọi API REST Gemini (" + modelName + "): " + e.getMessage(), e);
                lastErrorMsg = "Lỗi kết nối AI: " + (e.getMessage() != null ? e.getMessage() : "Vui lòng kiểm tra mạng.");
            }
        }

        if (lastErrorMsg == null) {
            lastErrorMsg = "AI đã phản hồi nhưng không có nội dung. Vui lòng thử hỏi lại!";
        }
        replaceThinkingMessageAsync(lastErrorMsg, fromVoice, false, accountKey, expectedGeneration);
    }

    private String buildPromptWithIoTContext(String userText) {
        StringBuilder prompt = new StringBuilder();

        if (latestSensorData != null) {
            prompt.append("=== CẢM BIẾN HIỆN TẠI ===\n");
            prompt.append("Nhiệt độ: ").append(formatMetric(latestSensorData.temperature, "°C"))
                    .append(" | Độ ẩm đất: ").append(formatMetric(latestSensorData.humidity, "%"))
                    .append(" | pH: ").append(formatMetric(latestSensorData.phValue, ""))
                    .append(" | EC: ").append(formatMetric(latestSensorData.ecValue, " mS/cm"))
                    .append(" | NPK: ").append(formatMetric(latestSensorData.nitrogen, ""))
                    .append("/").append(formatMetric(latestSensorData.phosphorus, ""))
                    .append("/").append(formatMetric(latestSensorData.potassium, " mg/kg"))
                    .append(" | Mực nước: ").append(formatMetric(latestSensorData.waterLevel, " cm"))
                    .append("\n===\n");
        } else {
            prompt.append("[Chưa có dữ liệu cảm biến thực địa]\n");
        }

        prompt.append("Câu hỏi: ").append(userText);
        return prompt.toString();
    }

    private String formatMetric(Double value, String unit) {
        if (value == null) {
            return "chưa có";
        }
        return String.format(java.util.Locale.US, "%.1f%s", value, unit);
    }

    private void replaceThinkingMessageAsync(
            String reply,
            boolean shouldSpeak,
            boolean persistReply,
            String accountKey,
            long expectedGeneration) {
        boolean shouldSave = false;
        synchronized (historyLock) {
            if (expectedGeneration != historyGeneration || !accountKey.equals(currentAccountKey)) {
                return;
            }
            boolean replaced = false;
            for (int i = messageStore.size() - 1; i >= 0; i--) {
                if (!messageStore.get(i).isFromUser() &&
                        THINKING_MARKER.equals(messageStore.get(i).getText())) {
                    messageStore.set(i, new ChatMessage(reply, false));
                    replaced = true;
                    break;
                }
            }
            if (!replaced) {
                messageStore.add(new ChatMessage(reply, false));
            }
            shouldSave = persistReply;
            publishStoreSnapshotLocked();
        }

        if (shouldSave) {
            agriDao.insertChatMessage(
                    new ChatMessageEntity(accountKey, reply, false, System.currentTimeMillis()));
        }
        if (shouldSpeak) {
            speakReplyEvent.postValue(reply);
        }
    }

    @Override
    protected void onCleared() {
        super.onCleared();
        sensorLiveData.removeObserver(sensorObserver);
        executor.shutdownNow();
    }
}
