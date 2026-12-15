package com.example.myapp.ui.fragments;

/**
 * Chuẩn hóa văn bản phản hồi của AI (loại bỏ markdown, emoji, ký hiệu) để đọc tự nhiên bằng Text-to-Speech.
 */
public final class SpeechTextSanitizer {

    private static final int MAX_TTS_LENGTH = 3800;

    private SpeechTextSanitizer() {
    }

    public static String sanitizeForSpeech(String rawText) {
        if (rawText == null) {
            return "";
        }
        String text = rawText.trim();
        if (text.isEmpty() || "__THINKING__".equals(text)) {
            return "";
        }

        // Loại bỏ emoji / surrogate pairs và biến thể icon
        text = text.replaceAll("[\\uD83C-\\uDBFF\\uDC00-\\uDFFF]+", " ");
        text = text.replaceAll("[\\u2600-\\u27BF\\uFE0F]", " ");

        // Loại bỏ ký tự định dạng Markdown
        text = text.replaceAll("(?m)^\\s{0,3}#{1,6}\\s*", "");
        text = text.replaceAll("(?m)^\\s*[-*•]\\s+", "");
        text = text.replace("**", "")
                .replace("__", "")
                .replace("*", "")
                .replace("`", "")
                .replace("[", "")
                .replace("]", "");

        // Đọc đơn vị tự nhiên hơn
        text = text.replace("°C", " độ C")
                .replace("°F", " độ F");

        // Xuống dòng thành ngắt câu tự nhiên (giữ nguyên dấu câu nếu dòng trước đã kết thúc bằng dấu câu)
        text = text.replaceAll("([.!?:;])\\s*\\r?\\n+", "$1 ");
        text = text.replaceAll("\\r?\\n+", ". ");
        text = text.replaceAll("\\s*\\.\\s*\\.+", ". ");
        text = text.replaceAll("\\s{2,}", " ").trim();

        if (text.length() > MAX_TTS_LENGTH) {
            text = text.substring(0, MAX_TTS_LENGTH);
        }
        return text;
    }
}
