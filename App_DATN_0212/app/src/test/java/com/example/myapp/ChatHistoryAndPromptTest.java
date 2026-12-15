package com.example.myapp;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import com.example.myapp.data.local.SessionManager;
import com.example.myapp.domain.model.ChatMessage;
import com.example.myapp.ui.viewmodel.ChatViewModel;

import org.junit.Test;

import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.Base64;
import java.util.List;

public class ChatHistoryAndPromptTest {

    @Test
    public void resolveAccountKey_prefersNormalizedEmailOverToken() {
        String key = SessionManager.resolveAccountKey("  LeTienDuc247@Gmail.com ", "ignored.jwt.token");
        assertEquals("letienduc247@gmail.com", key);
    }

    @Test
    public void resolveAccountKey_extractsSubjectFromJwtWhenEmailMissing() {
        String header = Base64.getUrlEncoder().withoutPadding()
                .encodeToString("{\"alg\":\"HS512\"}".getBytes(StandardCharsets.UTF_8));
        String payload = Base64.getUrlEncoder().withoutPadding()
                .encodeToString("{\"sub\":\"FarmerA@Example.com\",\"userId\":\"u-1\"}".getBytes(StandardCharsets.UTF_8));
        String jwt = header + "." + payload + ".signature";

        assertEquals("farmera@example.com", SessionManager.extractSubjectFromJwt(jwt));
        assertEquals("farmera@example.com", SessionManager.resolveAccountKey(null, jwt));
    }

    @Test
    public void resolveAccountKey_handlesMockAdminAndInvalidTokensSafely() {
        assertEquals("mockadmin", SessionManager.resolveAccountKey(null, "mock_admin_token"));
        assertEquals("guest", SessionManager.resolveAccountKey(null, "not-a-jwt"));
        assertNull(SessionManager.extractSubjectFromJwt("invalid"));
    }

    @Test
    public void extractRecentHistoryForPrompt_filtersWelcomeThinkingAndStartsWithUser() {
        List<ChatMessage> full = Arrays.asList(
                new ChatMessage(ChatViewModel.WELCOME_MESSAGE, false),
                new ChatMessage("Câu 1", true),
                new ChatMessage("Trả lời 1", false),
                new ChatMessage("Câu 2", true),
                new ChatMessage("Trả lời 2", false),
                new ChatMessage("Câu 3", true),
                new ChatMessage("__THINKING__", false)
        );

        // Giới hạn 4 tin cuối -> gồm [Trả lời 1, Câu 2, Trả lời 2, Câu 3],
        // phải bỏ "Trả lời 1" ở đầu để turn đầu tiên gửi Gemini luôn là "user"
        List<ChatMessage> trimmed = ChatViewModel.extractRecentHistoryForPrompt(full, 4);

        assertEquals(3, trimmed.size());
        assertTrue(trimmed.get(0).isFromUser());
        assertEquals("Câu 2", trimmed.get(0).getText());
        assertEquals("Trả lời 2", trimmed.get(1).getText());
        assertEquals("Câu 3", trimmed.get(2).getText());
        for (ChatMessage msg : trimmed) {
            assertFalse("__THINKING__".equals(msg.getText()));
        }
    }

    @Test
    public void systemInstruction_enforcesConciseAndCropFirstGuidelines() {
        assertTrue(ChatViewModel.SYSTEM_INSTRUCTION.contains("NGẮN GỌN, SÚC TÍCH"));
        assertTrue(ChatViewModel.SYSTEM_INSTRUCTION.contains("Xác định cây trồng"));
        assertTrue(ChatViewModel.WELCOME_MESSAGE.length() < 260);
    }
}
