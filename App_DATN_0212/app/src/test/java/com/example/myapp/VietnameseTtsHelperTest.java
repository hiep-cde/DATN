package com.example.myapp;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import com.example.myapp.ui.fragments.VietnameseTtsHelper;
import com.example.myapp.ui.fragments.VietnameseTtsHelper.VoiceCandidate;

import org.junit.Test;

import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.Locale;

public class VietnameseTtsHelperTest {

    @Test
    public void buildEngineCandidateOrder_prefersGoogleTtsBeforeSamsungDefault() {
        List<String> order = VietnameseTtsHelper.buildEngineCandidateOrder(
                "com.samsung.SMT",
                Arrays.asList("com.samsung.SMT", "com.google.android.tts", "com.example.other")
        );

        assertEquals(
                Arrays.asList("com.google.android.tts", "com.samsung.SMT", "com.example.other"),
                order
        );
    }

    @Test
    public void buildEngineCandidateOrder_putsVietnameseEngineBeforeSystemDefaultAndDeduplicates() {
        List<String> order = VietnameseTtsHelper.buildEngineCandidateOrder(
                "com.samsung.SMT",
                Arrays.asList("com.samsung.SMT", "vn.vbee.tts", "com.google.android.tts", "vn.vbee.tts")
        );

        assertEquals(
                Arrays.asList("com.google.android.tts", "vn.vbee.tts", "com.samsung.SMT"),
                order
        );
    }

    @Test
    public void selectBestVietnameseVoice_skipsNotInstalledAndEnglishVoices() {
        VoiceCandidate english = new VoiceCandidate("en-us-x-sfg", "en", "US", 400, 200, false, true);
        VoiceCandidate notInstalledVi = new VoiceCandidate("vi-vn-x-gft-local", "vi", "VN", 500, 200, false, false);
        VoiceCandidate installedNetworkVi = new VoiceCandidate("vi-vn-x-gft-network", "vi", "VN", 400, 300, true, true);

        VoiceCandidate best = VietnameseTtsHelper.selectBestVietnameseVoice(
                Arrays.asList(english, notInstalledVi, installedNetworkVi)
        );

        assertNotNull(best);
        assertEquals("vi-vn-x-gft-network", best.name);
    }

    @Test
    public void selectBestVietnameseVoice_prefersLocalOfflineNormalOverNetworkWhenBothInstalled() {
        VoiceCandidate networkVi = new VoiceCandidate("vi-vn-x-gft-network", "vi", "VN", 400, 300, true, true);
        VoiceCandidate localVi = new VoiceCandidate("vi-vn-x-gft-local", "vi", "VN", 400, 200, false, true);

        VoiceCandidate best = VietnameseTtsHelper.selectBestVietnameseVoice(
                Arrays.asList(networkVi, localVi)
        );

        assertNotNull(best);
        assertEquals("vi-vn-x-gft-local", best.name);
    }

    @Test
    public void selectBestVietnameseVoice_returnsNullWhenOnlyForeignVoicesAvailable() {
        VoiceCandidate english = new VoiceCandidate("en-us", "en", "US", 400, 200, false, true);
        assertNull(VietnameseTtsHelper.selectBestVietnameseVoice(Collections.singletonList(english)));
    }

    @Test
    public void isVietnameseLocale_handlesViAndIso3Vie() {
        assertTrue(VietnameseTtsHelper.isVietnameseLocale(Locale.forLanguageTag("vi-VN")));
        assertTrue(VietnameseTtsHelper.isVietnameseLanguageCode("vie"));
        assertFalse(VietnameseTtsHelper.isVietnameseLocale(Locale.US));
    }

    @Test
    public void splitForSpeech_splitsLongTextAlongSentenceBoundaries() {
        String longText = "Cây sầu riêng giai đoạn ra hoa cần giữ ẩm ổn định. "
                + "Bạn nên tưới vừa phải và bổ sung phân NPK cân đối để hạn chế rụng hoa hàng loạt.";
        List<String> chunks = VietnameseTtsHelper.splitForSpeech(longText, 70);

        assertTrue(chunks.size() >= 2);
        for (String chunk : chunks) {
            assertTrue("Chunk length exceeded limit: " + chunk.length(), chunk.length() <= 70);
        }
        assertTrue(chunks.get(0).endsWith("."));
    }
}
