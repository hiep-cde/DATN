package com.example.myapp.ui;

import android.app.Activity;
import android.graphics.Color;
import android.os.Build;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.graphics.Insets;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowCompat;
import androidx.core.view.WindowInsetsCompat;
import androidx.core.view.WindowInsetsControllerCompat;

/**
 * Chuẩn hóa Edge-to-Edge WindowInsets (status bar, navigation bar, notch/cutout và bàn phím IME)
 * để giao diện hiển thị vừa vặn trên mọi kích thước màn hình và phiên bản Android.
 */
public final class UiInsetsHelper {

    private UiInsetsHelper() {
    }

    public static void configureSystemBars(
            @NonNull Activity activity,
            boolean lightStatusBar,
            boolean lightNavigationBar) {
        Window window = activity.getWindow();
        WindowCompat.setDecorFitsSystemWindows(window, false);
        if (Build.VERSION.SDK_INT < 35) {
            window.setStatusBarColor(Color.TRANSPARENT);
            window.setNavigationBarColor(Color.TRANSPARENT);
        }
        WindowInsetsControllerCompat controller =
                WindowCompat.getInsetsController(window, window.getDecorView());
        if (controller != null) {
            controller.setAppearanceLightStatusBars(lightStatusBar);
            controller.setAppearanceLightNavigationBars(lightNavigationBar);
        }
    }

    /**
     * Áp dụng inset cho MainActivity:
     * - Tránh status bar / tai thỏ cho fragmentContainer.
     * - Tự đệm bottom navigation phía trên thanh điều hướng hệ thống.
     * - Ẩn bottom navigation khi bàn phím mở để nhường không gian cho khung chat/nhập liệu.
     */
    public static void applyMainScreenInsets(
            @NonNull Activity activity,
            @NonNull View rootLayout,
            @NonNull View fragmentContainer,
            @NonNull View bottomNavigation) {
        configureSystemBars(activity, true, true);

        ViewCompat.setOnApplyWindowInsetsListener(rootLayout, (v, windowInsets) -> {
            Insets sysBars = windowInsets.getInsets(
                    WindowInsetsCompat.Type.systemBars() | WindowInsetsCompat.Type.displayCutout());
            Insets ime = windowInsets.getInsets(WindowInsetsCompat.Type.ime());
            boolean imeVisible = windowInsets.isVisible(WindowInsetsCompat.Type.ime());

            fragmentContainer.setPadding(0, sysBars.top, 0, 0);

            if (imeVisible && ime.bottom > sysBars.bottom) {
                bottomNavigation.setVisibility(View.GONE);
                bottomNavigation.setPadding(0, 0, 0, 0);
                rootLayout.setPadding(sysBars.left, 0, sysBars.right, ime.bottom);
            } else {
                bottomNavigation.setVisibility(View.VISIBLE);
                bottomNavigation.setPadding(0, 0, 0, sysBars.bottom);
                rootLayout.setPadding(sysBars.left, 0, sysBars.right, 0);
            }
            return WindowInsetsCompat.CONSUMED;
        });
        ViewCompat.requestApplyInsets(rootLayout);
    }

    /**
     * Áp dụng inset cho các màn hình Auth (Login/Register/ForgotPassword):
     * hỗ trợ cuộn mượt khi bàn phím mở và tránh tai thỏ/thanh điều hướng.
     */
    public static void applyAuthScreenInsets(
            @NonNull Activity activity,
            @NonNull View scrollContainer,
            boolean lightStatusBar,
            @Nullable View... topMarginTargets) {
        configureSystemBars(activity, lightStatusBar, true);

        final int baseLeft = scrollContainer.getPaddingLeft();
        final int baseTop = scrollContainer.getPaddingTop();
        final int baseRight = scrollContainer.getPaddingRight();
        final int baseBottom = scrollContainer.getPaddingBottom();

        final int[] baseTopMargins = topMarginTargets != null ? new int[topMarginTargets.length] : new int[0];
        if (topMarginTargets != null) {
            for (int i = 0; i < topMarginTargets.length; i++) {
                View target = topMarginTargets[i];
                if (target != null && target.getLayoutParams() instanceof ViewGroup.MarginLayoutParams) {
                    baseTopMargins[i] = ((ViewGroup.MarginLayoutParams) target.getLayoutParams()).topMargin;
                }
            }
        }

        ViewCompat.setOnApplyWindowInsetsListener(scrollContainer, (v, windowInsets) -> {
            Insets sysBars = windowInsets.getInsets(
                    WindowInsetsCompat.Type.systemBars() | WindowInsetsCompat.Type.displayCutout());
            Insets ime = windowInsets.getInsets(WindowInsetsCompat.Type.ime());

            int bottomInset = Math.max(sysBars.bottom, ime.bottom);
            boolean applyTopPaddingOnScroll = topMarginTargets == null || topMarginTargets.length == 0;

            scrollContainer.setPadding(
                    baseLeft + sysBars.left,
                    baseTop + (applyTopPaddingOnScroll ? sysBars.top : 0),
                    baseRight + sysBars.right,
                    baseBottom + bottomInset
            );

            if (topMarginTargets != null) {
                for (int i = 0; i < topMarginTargets.length; i++) {
                    View target = topMarginTargets[i];
                    if (target != null && target.getLayoutParams() instanceof ViewGroup.MarginLayoutParams) {
                        ViewGroup.MarginLayoutParams lp =
                                (ViewGroup.MarginLayoutParams) target.getLayoutParams();
                        int desiredTop = baseTopMargins[i] + sysBars.top;
                        if (lp.topMargin != desiredTop) {
                            lp.topMargin = desiredTop;
                            target.setLayoutParams(lp);
                        }
                    }
                }
            }
            return WindowInsetsCompat.CONSUMED;
        });
        ViewCompat.requestApplyInsets(scrollContainer);
    }
}
