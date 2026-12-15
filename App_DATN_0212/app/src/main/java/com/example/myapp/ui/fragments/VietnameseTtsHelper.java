package com.example.myapp.ui.fragments;

import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.media.AudioAttributes;
import android.os.Build;
import android.speech.tts.TextToSpeech;
import android.speech.tts.Voice;
import android.util.Log;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;

import java.util.ArrayList;
import java.util.Collection;
import java.util.Collections;
import java.util.Comparator;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

/**
 * Helper chọn engine và giọng đọc Tiếng Việt (vi-VN) cho TextToSpeech,
 * tránh lỗi một số thiết bị (như Samsung SMT) tự rơi về giọng tiếng Anh mặc định
 * khi gói Tiếng Việt chưa được cài trên engine hệ thống.
 */
public final class VietnameseTtsHelper {

    public static final String GOOGLE_TTS_PACKAGE = "com.google.android.tts";
    private static final String TAG = "VietnameseTtsHelper";
    private static final int DEFAULT_MAX_CHUNK_LENGTH = 3500;

    private VietnameseTtsHelper() {
    }

    /**
     * Mô tả gọn nhẹ cho Voice của Android TTS để dễ chấm điểm và viết unit test thuần JVM.
     */
    public static final class VoiceCandidate {
        public final String name;
        public final String language;
        public final String country;
        public final int quality;
        public final int latency;
        public final boolean networkRequired;
        public final boolean installed;

        public VoiceCandidate(
                @NonNull String name,
                @Nullable String language,
                @Nullable String country,
                int quality,
                int latency,
                boolean networkRequired,
                boolean installed) {
            this.name = name;
            this.language = language != null ? language : "";
            this.country = country != null ? country : "";
            this.quality = quality;
            this.latency = latency;
            this.networkRequired = networkRequired;
            this.installed = installed;
        }
    }

    /**
     * Liệt kê các TTS engine đã cài trên máy theo thứ tự ưu tiên hỗ trợ Tiếng Việt.
     */
    @NonNull
    public static List<String> discoverCandidateEngines(
            @NonNull Context context,
            @Nullable String defaultEngine) {
        List<String> discovered = new ArrayList<>();
        PackageManager pm = context.getPackageManager();
        Intent ttsIntent = new Intent(TextToSpeech.Engine.INTENT_ACTION_TTS_SERVICE);
        List<ResolveInfo> resolveInfos = pm.queryIntentServices(ttsIntent, 0);
        if (resolveInfos != null) {
            for (ResolveInfo info : resolveInfos) {
                if (info != null && info.serviceInfo != null && info.serviceInfo.packageName != null) {
                    discovered.add(info.serviceInfo.packageName);
                }
            }
        }
        return buildEngineCandidateOrder(defaultEngine, discovered);
    }

    /**
     * Sắp xếp danh sách TTS engine: ưu tiên Google TTS -> các engine Việt Nam -> default -> phần còn lại.
     */
    @NonNull
    public static List<String> buildEngineCandidateOrder(
            @Nullable String defaultEngine,
            @Nullable Collection<String> installedEngines) {
        LinkedHashSet<String> available = new LinkedHashSet<>();
        if (installedEngines != null) {
            for (String pkg : installedEngines) {
                if (pkg != null && !pkg.trim().isEmpty()) {
                    available.add(pkg.trim());
                }
            }
        }
        if (defaultEngine != null && !defaultEngine.trim().isEmpty()) {
            available.add(defaultEngine.trim());
        }

        LinkedHashSet<String> ordered = new LinkedHashSet<>();
        if (available.contains(GOOGLE_TTS_PACKAGE)) {
            ordered.add(GOOGLE_TTS_PACKAGE);
        }
        for (String pkg : available) {
            String lower = pkg.toLowerCase(Locale.ROOT);
            if (lower.contains("vbee") || lower.contains("vais")
                    || lower.contains("fpt") || lower.contains("zalo")
                    || lower.contains("viet")) {
                ordered.add(pkg);
            }
        }
        if (defaultEngine != null && !defaultEngine.trim().isEmpty()) {
            ordered.add(defaultEngine.trim());
        }
        ordered.addAll(available);
        return new ArrayList<>(ordered);
    }

    /**
     * Kiểm tra Locale có phải Tiếng Việt ("vi" / "vie") hay không.
     */
    public static boolean isVietnameseLocale(@Nullable Locale locale) {
        if (locale == null) return false;
        return isVietnameseLanguageCode(locale.getLanguage());
    }

    public static boolean isVietnameseLanguageCode(@Nullable String language) {
        if (language == null) return false;
        String lower = language.trim().toLowerCase(Locale.ROOT);
        return "vi".equals(lower) || "vie".equals(lower) || lower.startsWith("vi-") || lower.startsWith("vi_");
    }

    /**
     * Chọn giọng đọc Tiếng Việt tốt nhất từ danh sách ứng viên đã cài/sẵn sàng.
     */
    @Nullable
    public static VoiceCandidate selectBestVietnameseVoice(@Nullable Collection<VoiceCandidate> voices) {
        if (voices == null || voices.isEmpty()) return null;

        List<VoiceCandidate> viable = new ArrayList<>();
        for (VoiceCandidate voice : voices) {
            if (voice != null && voice.installed && isVietnameseLanguageCode(voice.language)) {
                viable.add(voice);
            }
        }
        if (viable.isEmpty()) return null;

        viable.sort(Comparator
                .comparing((VoiceCandidate v) -> "VN".equalsIgnoreCase(v.country) ? 1 : 0).reversed()
                .thenComparing(Comparator.comparingInt((VoiceCandidate v) ->
                        v.quality >= Voice.QUALITY_NORMAL ? 1 : 0).reversed())
                .thenComparing(Comparator.comparingInt((VoiceCandidate v) -> v.networkRequired ? 0 : 1).reversed())
                .thenComparing(Comparator.comparingInt((VoiceCandidate v) -> v.quality).reversed())
                .thenComparingInt(v -> v.latency));
        return viable.get(0);
    }

    /**
     * Cấu hình TextToSpeech bắt buộc dùng giọng Tiếng Việt thực sự.
     * Trả về true nếu engine hỗ trợ đọc Tiếng Việt; false nếu engine thiếu dữ liệu hoặc không hỗ trợ.
     */
    public static boolean configureVietnameseVoice(@NonNull TextToSpeech tts, @NonNull String enginePkg) {
        Locale viVnLocale = Locale.forLanguageTag("vi-VN");

        // 1. Thử tìm Voice Tiếng Việt sẵn sàng trong getVoices()
        List<Voice> androidViVoices = new ArrayList<>();
        List<VoiceCandidate> descriptors = new ArrayList<>();
        try {
            Set<Voice> voices = tts.getVoices();
            if (voices != null) {
                for (Voice voice : voices) {
                    if (voice != null && isVietnameseLocale(voice.getLocale())) {
                        Set<String> features = voice.getFeatures();
                        boolean notInstalled = features != null
                                && features.contains(TextToSpeech.Engine.KEY_FEATURE_NOT_INSTALLED);
                        androidViVoices.add(voice);
                        descriptors.add(new VoiceCandidate(
                                voice.getName(),
                                voice.getLocale().getLanguage(),
                                voice.getLocale().getCountry(),
                                voice.getQuality(),
                                voice.getLatency(),
                                voice.isNetworkConnectionRequired(),
                                !notInstalled
                        ));
                        Log.d(TAG, "Engine=" + enginePkg
                                + " voice=" + voice.getName()
                                + " locale=" + voice.getLocale().toLanguageTag()
                                + " quality=" + voice.getQuality()
                                + " net=" + voice.isNetworkConnectionRequired()
                                + " installed=" + !notInstalled);
                    }
                }
            }
        } catch (Exception e) {
            Log.w(TAG, "Không đọc được danh sách voices từ engine " + enginePkg, e);
        }

        VoiceCandidate bestDescriptor = selectBestVietnameseVoice(descriptors);
        Voice matchedVoice = null;
        if (bestDescriptor != null) {
            for (Voice v : androidViVoices) {
                if (bestDescriptor.name.equals(v.getName())) {
                    matchedVoice = v;
                    break;
                }
            }
        }

        if (matchedVoice != null) {
            // Đặt language trước rồi mới setVoice để setLanguage không ghi đè lại voice đã chọn
            int langResult = tts.setLanguage(matchedVoice.getLocale());
            int voiceResult = tts.setVoice(matchedVoice);
            Log.i(TAG, "Selected vi voice=" + matchedVoice.getName()
                    + " engine=" + enginePkg
                    + " setVoiceResult=" + voiceResult
                    + " setLanguageResult=" + langResult);
            if (voiceResult == TextToSpeech.SUCCESS
                    && (langResult >= TextToSpeech.LANG_AVAILABLE || matchedVoice.isNetworkConnectionRequired())) {
                applySpeechTuning(tts);
                return true;
            }
        }

        // 2. Fallback kiểm tra setLanguage(vi-VN) / vi trực tiếp nếu engine không expose Voice chi tiết
        Locale[] candidates = new Locale[]{
                viVnLocale,
                new Locale("vi", "VN"),
                Locale.forLanguageTag("vi")
        };
        for (Locale locale : candidates) {
            int langResult = tts.setLanguage(locale);
            Voice currentVoice = null;
            try {
                currentVoice = tts.getVoice();
            } catch (Exception ignored) {
            }
            boolean voiceMatchesVi = currentVoice == null
                    || isVietnameseLocale(currentVoice.getLocale());
            Log.d(TAG, "Engine=" + enginePkg
                    + " locale=" + locale.toLanguageTag()
                    + " langResult=" + langResult
                    + " currentVoice=" + (currentVoice != null ? currentVoice.getName() : "null"));
            if (langResult >= TextToSpeech.LANG_AVAILABLE && voiceMatchesVi) {
                applySpeechTuning(tts);
                return true;
            }
        }

        Log.w(TAG, "Engine " + enginePkg + " không hỗ trợ giọng Tiếng Việt sẵn sàng.");
        return false;
    }

    private static void applySpeechTuning(@NonNull TextToSpeech tts) {
        tts.setSpeechRate(0.95f);
        tts.setPitch(1.0f);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.LOLLIPOP) {
            tts.setAudioAttributes(new AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_MEDIA)
                    .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
                    .build());
        }
    }

    /**
     * Cắt văn bản dài theo ranh giới câu/từ để tránh vượt quá giới hạn ký tự mỗi lần gọi speak().
     */
    @NonNull
    public static List<String> splitForSpeech(@Nullable String text, int maxChunkLength) {
        if (text == null) return Collections.emptyList();
        String trimmed = text.trim();
        if (trimmed.isEmpty()) return Collections.emptyList();

        int limit = maxChunkLength > 0 ? maxChunkLength : DEFAULT_MAX_CHUNK_LENGTH;
        if (trimmed.length() <= limit) {
            return Collections.singletonList(trimmed);
        }

        List<String> chunks = new ArrayList<>();
        int start = 0;
        while (start < trimmed.length()) {
            int remaining = trimmed.length() - start;
            if (remaining <= limit) {
                String tail = trimmed.substring(start).trim();
                if (!tail.isEmpty()) chunks.add(tail);
                break;
            }

            int end = start + limit;
            int splitPos = findBestSplitIndex(trimmed, start, end);
            String part = trimmed.substring(start, splitPos).trim();
            if (!part.isEmpty()) {
                chunks.add(part);
            }
            start = splitPos;
            while (start < trimmed.length() && Character.isWhitespace(trimmed.charAt(start))) {
                start++;
            }
        }
        return chunks;
    }

    private static int findBestSplitIndex(@NonNull String text, int start, int maxEnd) {
        int minSearch = start + Math.max(1, (maxEnd - start) / 2);
        for (int i = maxEnd; i >= minSearch; i--) {
            char c = text.charAt(i - 1);
            if (c == '.' || c == '!' || c == '?' || c == '\n') {
                return i;
            }
        }
        for (int i = maxEnd; i >= minSearch; i--) {
            if (Character.isWhitespace(text.charAt(i - 1))) {
                return i;
            }
        }
        return maxEnd;
    }
}
