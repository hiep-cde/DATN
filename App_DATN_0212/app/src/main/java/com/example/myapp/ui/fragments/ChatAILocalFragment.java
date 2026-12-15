package com.example.myapp.ui.fragments;

import android.app.Activity;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.speech.RecognizerIntent;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import android.util.Log;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Toast;

import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.content.ContextCompat;
import androidx.fragment.app.Fragment;
import androidx.lifecycle.ViewModelProvider;
import androidx.recyclerview.widget.LinearLayoutManager;

import com.example.myapp.R;
import com.example.myapp.databinding.FragmentChatAiLocalBinding;
import com.example.myapp.ui.viewmodel.ChatViewModel;
import com.google.android.material.chip.Chip;

import java.util.ArrayList;
import java.util.List;

public class ChatAILocalFragment extends Fragment {

    private static final String TAG = "ChatAILocalFragment";

    private FragmentChatAiLocalBinding binding;
    private ChatViewModel viewModel;
    private ChatAdapter adapter;

    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private TextToSpeech textToSpeech;
    private boolean isTtsReady = false;
    private boolean isTtsInitializing = false;
    private boolean hasVietnameseVoice = false;
    private boolean isTtsEnabled = true;
    private int ttsInitGeneration = 0;
    private String pendingSpeechText;
    private boolean pendingSpeechManual = false;
    private String lastSpokenText;

    // Launcher nhận diện giọng nói (Speech-to-Text)
    private final ActivityResultLauncher<Intent> speechRecognizerLauncher =
            registerForActivityResult(new ActivityResultContracts.StartActivityForResult(), result -> {
                if (result.getResultCode() == Activity.RESULT_OK && result.getData() != null) {
                    ArrayList<String> matches = result.getData()
                            .getStringArrayListExtra(RecognizerIntent.EXTRA_RESULTS);
                    if (matches != null && !matches.isEmpty()) {
                        String spokenText = matches.get(0);
                        if (!spokenText.trim().isEmpty()) {
                            binding.etMessage.setText(spokenText);
                            // Gửi câu hỏi từ giọng nói (fromVoice = true) để AI vừa viết chữ vừa đọc lại
                            viewModel.sendMessage(spokenText, true);
                            binding.etMessage.setText("");
                        }
                    }
                }
            });

    @Nullable
    @Override
    public View onCreateView(@NonNull LayoutInflater inflater, @Nullable ViewGroup container, @Nullable Bundle savedInstanceState) {
        binding = FragmentChatAiLocalBinding.inflate(inflater, container, false);
        return binding.getRoot();
    }

    @Override
    public void onViewCreated(@NonNull View view, @Nullable Bundle savedInstanceState) {
        super.onViewCreated(view, savedInstanceState);

        // Thiết lập RecyclerView — chạm vào bong bóng AI để nghe lại hoặc dừng đọc
        adapter = new ChatAdapter(message -> {
            if (textToSpeech != null && textToSpeech.isSpeaking()
                    && message.getText().equals(lastSpokenText)) {
                stopSpeaking();
            } else {
                speakOut(message.getText(), true);
            }
        });
        LinearLayoutManager layoutManager = new LinearLayoutManager(getContext());
        layoutManager.setStackFromEnd(true);
        binding.rvChat.setLayoutManager(layoutManager);
        binding.rvChat.setAdapter(adapter);

        viewModel = new ViewModelProvider(this).get(ChatViewModel.class);

        initTextToSpeech();
        updateTtsToggleButton();
        setupSuggestionChips();
        observeViewModel();

        // Xử lý gửi tin nhắn văn bản
        binding.btnSend.setOnClickListener(v -> {
            String text = binding.etMessage.getText().toString();
            if (!text.trim().isEmpty()) {
                viewModel.sendMessage(text, false);
                binding.etMessage.setText("");
            }
        });

        // Xử lý bật/tắt giọng nói AI
        binding.btnTtsToggle.setOnClickListener(v -> {
            if (textToSpeech != null && textToSpeech.isSpeaking()) {
                stopSpeaking();
                Toast.makeText(getContext(), "Đã dừng đọc phản hồi AI.", Toast.LENGTH_SHORT).show();
                return;
            }
            isTtsEnabled = !isTtsEnabled;
            if (!isTtsEnabled) {
                stopSpeaking();
            }
            updateTtsToggleButton();
            Toast.makeText(
                    getContext(),
                    isTtsEnabled ? "Đã bật đọc phản hồi AI bằng giọng nói" : "Đã tắt giọng nói AI",
                    Toast.LENGTH_SHORT
            ).show();
        });

        // Xử lý xóa lịch sử trò chuyện
        binding.btnClearChat.setOnClickListener(v -> {
            stopSpeaking();
            viewModel.clearHistory();
        });

        // Xử lý nút Micro (Speech-to-Text & Voice Commands)
        binding.btnVoice.setOnClickListener(v -> {
            stopSpeaking();
            startVoiceInput();
        });
    }

    private void initTextToSpeech() {
        if (getContext() == null) return;
        shutdownTextToSpeech();
        ttsInitGeneration++;
        final int generation = ttsInitGeneration;
        isTtsReady = false;
        hasVietnameseVoice = false;
        isTtsInitializing = true;

        android.content.Context appContext = requireContext().getApplicationContext();
        String defaultEngine = Settings.Secure.getString(
                appContext.getContentResolver(), "tts_default_synth");
        List<String> engines = new ArrayList<>(
                VietnameseTtsHelper.discoverCandidateEngines(appContext, defaultEngine));
        // Nếu danh sách rỗng vẫn thử khởi tạo engine mặc định hệ thống (null)
        if (engines.isEmpty()) {
            engines.add(null);
        }
        Log.d(TAG, "Khởi tạo TTS Tiếng Việt theo thứ tự engine: " + engines);
        tryInitializeNextEngine(appContext, engines, 0, generation);
    }

    private void tryInitializeNextEngine(
            android.content.Context appContext,
            List<String> engines,
            int index,
            int generation) {
        if (generation != ttsInitGeneration || index >= engines.size()) {
            isTtsInitializing = false;
            if (generation == ttsInitGeneration && !hasVietnameseVoice) {
                Log.w(TAG, "Không tìm thấy TTS engine nào hỗ trợ giọng Tiếng Việt sẵn sàng.");
                if (pendingSpeechText != null && pendingSpeechManual) {
                    pendingSpeechText = null;
                    pendingSpeechManual = false;
                    promptInstallVietnameseTts();
                } else {
                    pendingSpeechText = null;
                    pendingSpeechManual = false;
                }
            }
            return;
        }

        String enginePkg = engines.get(index);
        final TextToSpeech[] holder = new TextToSpeech[1];
        TextToSpeech.OnInitListener listener = status -> mainHandler.post(() ->
                onEngineInitResult(appContext, holder[0], enginePkg, engines, index, status, generation));
        holder[0] = enginePkg != null
                ? new TextToSpeech(appContext, listener, enginePkg)
                : new TextToSpeech(appContext, listener);
    }

    private void onEngineInitResult(
            android.content.Context appContext,
            TextToSpeech candidate,
            String enginePkg,
            List<String> engines,
            int index,
            int status,
            int generation) {
        if (generation != ttsInitGeneration || getContext() == null || candidate == null) {
            safelyShutdown(candidate);
            return;
        }

        String label = enginePkg != null ? enginePkg : "default";
        if (status == TextToSpeech.SUCCESS
                && VietnameseTtsHelper.configureVietnameseVoice(candidate, label)) {
            candidate.setOnUtteranceProgressListener(new UtteranceProgressListener() {
                @Override public void onStart(String utteranceId) {}
                @Override public void onDone(String utteranceId) {}

                @Override
                public void onError(String utteranceId) {
                    Log.e(TAG, "TTS phát giọng Tiếng Việt bị lỗi utteranceId=" + utteranceId);
                }
            });

            shutdownTextToSpeech();
            textToSpeech = candidate;
            isTtsReady = true;
            hasVietnameseVoice = true;
            isTtsInitializing = false;
            Log.i(TAG, "Đã kích hoạt TTS Tiếng Việt thành công với engine=" + label);

            if (pendingSpeechText != null) {
                String queued = pendingSpeechText;
                boolean wasManual = pendingSpeechManual;
                pendingSpeechText = null;
                pendingSpeechManual = false;
                if (isAdded() && (isTtsEnabled || wasManual)) {
                    speakOut(queued, wasManual);
                }
            }
            return;
        }

        safelyShutdown(candidate);
        tryInitializeNextEngine(appContext, engines, index + 1, generation);
    }

    private void promptInstallVietnameseTts() {
        if (!isAdded() || getContext() == null) return;
        Toast.makeText(
                getContext(),
                "Thiết bị chưa cài gói giọng nói Tiếng Việt (vi-VN). Đang mở phần cài đặt giọng đọc.",
                Toast.LENGTH_LONG
        ).show();
        Intent installIntent = new Intent(TextToSpeech.Engine.ACTION_INSTALL_TTS_DATA);
        android.content.pm.PackageManager pm = getContext().getPackageManager();
        Intent googleInstall = new Intent(installIntent)
                .setPackage(VietnameseTtsHelper.GOOGLE_TTS_PACKAGE);
        try {
            if (googleInstall.resolveActivity(pm) != null) {
                startActivity(googleInstall);
            } else if (installIntent.resolveActivity(pm) != null) {
                startActivity(installIntent);
            }
        } catch (Exception e) {
            Log.w(TAG, "Không thể mở màn hình tải gói giọng Tiếng Việt", e);
        }
    }

    private void updateTtsToggleButton() {
        if (binding == null || getContext() == null) return;
        if (isTtsEnabled) {
            binding.btnTtsToggle.setIconResource(R.drawable.ic_volume_up);
            binding.btnTtsToggle.setBackgroundTintList(
                    ColorStateList.valueOf(ContextCompat.getColor(requireContext(), R.color.accent_green_light)));
            binding.btnTtsToggle.setIconTint(
                    ColorStateList.valueOf(ContextCompat.getColor(requireContext(), R.color.agri_primary_green)));
        } else {
            binding.btnTtsToggle.setIconResource(R.drawable.ic_volume_off);
            binding.btnTtsToggle.setBackgroundTintList(
                    ColorStateList.valueOf(ContextCompat.getColor(requireContext(), R.color.card_stroke)));
            binding.btnTtsToggle.setIconTint(
                    ColorStateList.valueOf(ContextCompat.getColor(requireContext(), R.color.text_secondary)));
        }
    }

    private void speakOut(String rawText) {
        speakOut(rawText, false);
    }

    private void speakOut(String rawText, boolean manualRequest) {
        String cleanText = SpeechTextSanitizer.sanitizeForSpeech(rawText);
        if (cleanText.isEmpty()) {
            return;
        }
        if (isTtsInitializing) {
            pendingSpeechText = rawText;
            pendingSpeechManual = manualRequest;
            return;
        }
        if (textToSpeech == null || !isTtsReady || !hasVietnameseVoice) {
            if (manualRequest) {
                pendingSpeechText = rawText;
                pendingSpeechManual = true;
                initTextToSpeech();
            }
            return;
        }
        lastSpokenText = rawText;
        List<String> chunks = VietnameseTtsHelper.splitForSpeech(
                cleanText, TextToSpeech.getMaxSpeechInputLength());
        long timestamp = System.currentTimeMillis();
        for (int i = 0; i < chunks.size(); i++) {
            int queueMode = i == 0 ? TextToSpeech.QUEUE_FLUSH : TextToSpeech.QUEUE_ADD;
            textToSpeech.speak(chunks.get(i), queueMode, null, "agri_ai_" + timestamp + "_" + i);
        }
    }

    private void stopSpeaking() {
        pendingSpeechText = null;
        pendingSpeechManual = false;
        if (textToSpeech != null) {
            textToSpeech.stop();
        }
    }

    private void shutdownTextToSpeech() {
        safelyShutdown(textToSpeech);
        textToSpeech = null;
        isTtsReady = false;
        hasVietnameseVoice = false;
    }

    private static void safelyShutdown(TextToSpeech tts) {
        if (tts != null) {
            try {
                tts.stop();
                tts.shutdown();
            } catch (Exception ignored) {
            }
        }
    }

    private void setupSuggestionChips() {
        bindSuggestionChip(
                binding.chipSuggestFertilizer,
                "Tôi đang trồng [tên cây], giai đoạn [cây con/ra hoa/nuôi trái], cần tư vấn lịch bón phân và tưới nước."
        );
        bindSuggestionChip(
                binding.chipSuggestDisease,
                "Cây [tên cây] của tôi đang bị [vàng lá/thối rễ/sâu đục thân], cách xử lý ra sao?"
        );
        bindSuggestionChip(
                binding.chipSuggestVariety,
                "Tôi muốn chọn giống [tên cây] phù hợp cho vùng [địa phương/khí hậu] và mô hình [đất/nhà màng]."
        );
        bindSuggestionChip(
                binding.chipSuggestSensor,
                "Thông số cảm biến đất hiện tại của vườn [tên cây] cần điều chỉnh gì?"
        );
    }

    private void bindSuggestionChip(Chip chip, String template) {
        chip.setOnClickListener(v -> {
            if (binding == null) return;
            binding.etMessage.setText(template);
            binding.etMessage.requestFocus();
            String placeholder = "[tên cây]";
            int start = template.indexOf(placeholder);
            if (start >= 0) {
                binding.etMessage.setSelection(start, start + placeholder.length());
            } else {
                binding.etMessage.setSelection(template.length());
            }
        });
    }

    /**
     * Kích hoạt nhận diện giọng nói Tiếng Việt (Speech-to-Text)
     */
    private void startVoiceInput() {
        Intent intent = new Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH);
        intent.putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL, RecognizerIntent.LANGUAGE_MODEL_FREE_FORM);
        intent.putExtra(RecognizerIntent.EXTRA_LANGUAGE, "vi-VN");
        intent.putExtra(RecognizerIntent.EXTRA_LANGUAGE_PREFERENCE, "vi-VN");
        intent.putExtra(RecognizerIntent.EXTRA_ONLY_RETURN_LANGUAGE_PREFERENCE, "vi-VN");
        intent.putExtra(RecognizerIntent.EXTRA_PROMPT, "Hãy nói câu hỏi về cây trồng hoặc lệnh điều khiển...");

        try {
            speechRecognizerLauncher.launch(intent);
        } catch (Exception e) {
            Toast.makeText(getContext(), "Thiết bị chưa hỗ trợ nhận diện giọng nói.", Toast.LENGTH_SHORT).show();
        }
    }

    private void observeViewModel() {
        viewModel.getMessages().observe(getViewLifecycleOwner(), messages -> {
            if (messages != null && binding != null) {
                int previousCount = adapter.getItemCount();
                adapter.setMessages(messages);
                binding.scrollSuggestions.setVisibility(messages.size() <= 1 ? View.VISIBLE : View.GONE);
                if (!messages.isEmpty()) {
                    int lastIndex = messages.size() - 1;
                    if (messages.size() - previousCount > 2) {
                        binding.rvChat.post(() -> {
                            if (binding != null) {
                                binding.rvChat.scrollToPosition(lastIndex);
                            }
                        });
                    } else {
                        binding.rvChat.smoothScrollToPosition(lastIndex);
                    }
                }
            }
        });

        viewModel.getSpeakReplyEvent().observe(getViewLifecycleOwner(), replyText -> {
            if (replyText != null && !replyText.isEmpty() && isTtsEnabled) {
                speakOut(replyText);
                viewModel.resetSpeakReplyEvent();
            }
        });
    }

    @Override
    public void onResume() {
        super.onResume();
        if (viewModel != null) {
            viewModel.refreshAccountSessionIfChanged();
        }
        if (!hasVietnameseVoice && !isTtsInitializing && getContext() != null) {
            initTextToSpeech();
        }
    }

    @Override
    public void onPause() {
        super.onPause();
        stopSpeaking();
    }

    @Override
    public void onDestroyView() {
        super.onDestroyView();
        ttsInitGeneration++;
        isTtsInitializing = false;
        stopSpeaking();
        shutdownTextToSpeech();
        mainHandler.removeCallbacksAndMessages(null);
        binding = null;
    }
}
