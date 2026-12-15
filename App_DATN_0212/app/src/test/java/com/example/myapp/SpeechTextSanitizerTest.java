package com.example.myapp;

import static org.junit.Assert.assertEquals;

import com.example.myapp.ui.fragments.SpeechTextSanitizer;
import com.example.myapp.ui.viewmodel.ChatViewModel;

import org.junit.Test;

import static org.junit.Assert.assertTrue;

/**
 * Kiểm tra chuẩn hóa văn bản phản hồi của AI trước khi đọc qua Text-to-Speech.
 */
public class SpeechTextSanitizerTest {

    @Test
    public void sanitizeForSpeech_cleansMarkdownEmojisAndUnits() {
        String raw = "🎙️ **Khuyến nghị:**\n- Nhiệt độ đất là `23.5°C`\n- Mực nước: [11.6 cm]";
        assertEquals(
                "Khuyến nghị: Nhiệt độ đất là 23.5 độ C. Mực nước: 11.6 cm",
                SpeechTextSanitizer.sanitizeForSpeech(raw)
        );
    }

    @Test
    public void sanitizeForSpeech_handlesBlankAndThinkingMarker() {
        assertEquals("", SpeechTextSanitizer.sanitizeForSpeech(null));
        assertEquals("", SpeechTextSanitizer.sanitizeForSpeech("   "));
        assertEquals("", SpeechTextSanitizer.sanitizeForSpeech("__THINKING__"));
    }

    @Test
    public void chatPrompts_requireCropIdentificationAndProvideSuggestions() {
        assertTrue(ChatViewModel.SYSTEM_INSTRUCTION.contains("Xác định cây trồng"));
        assertTrue(ChatViewModel.SYSTEM_INSTRUCTION.contains("Không bịa đặt thông tin kỹ thuật"));
        assertTrue(ChatViewModel.WELCOME_MESSAGE.contains("Hiện bạn đang muốn tư vấn cho loại cây trồng nào?"));
        assertTrue(ChatViewModel.WELCOME_MESSAGE.contains("[tên cây]"));
    }
}
