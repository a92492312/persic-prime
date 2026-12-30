package ru.enterprise3826.parental;

import android.accessibilityservice.AccessibilityService;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.graphics.Color;
import android.graphics.PixelFormat;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import org.json.JSONArray;

import java.util.Calendar;
import java.util.Map;
import java.util.regex.Pattern;

/**
 * Служба специальных возможностей Райи: следит за активным приложением, применяет лимиты,
 * расписание сна, чёрный список, фильтр слов и защиту Настроек/установщика от удаления.
 */
public class RayaAccessibilityService extends AccessibilityService {

    private WindowManager windowManager;
    private View overlayView;
    private boolean overlayShown = false;
    private String overlayPkg = "";
    private long lastKeywordCheck = 0;

    @Override
    protected void onServiceConnected() {
        super.onServiceConnected();
        windowManager = (WindowManager) getSystemService(Context.WINDOW_SERVICE);
        Toast.makeText(this, "◈ Райя: защита приложений подключена", Toast.LENGTH_SHORT).show();
    }

    @Override
    public void onAccessibilityEvent(AccessibilityEvent event) {
        if (event == null || event.getPackageName() == null) return;
        String pkg = event.getPackageName().toString();
        if (pkg.isEmpty()) return;

        SharedPreferences prefs = RayaPolicy.prefs(this);
        if (!prefs.getBoolean("protection_enabled", false)) {
            removeOverlay();
            return;
        }
        if (pkg.equals(getPackageName()) || isLauncherOrSystemUi(pkg)) {
            removeOverlay();
            return;
        }
        if (isDialer(pkg)) {
            removeOverlay();
            return;
        }

        // Защита от удаления: не даём без PIN открыть Настройки и установщик пакетов.
        if (prefs.getBoolean("strict_uninstall_guard", true)) {
            long unlockedUntil = prefs.getLong("parent_unlocked_until", 0);
            boolean parentUnlocked = System.currentTimeMillis() < unlockedUntil;
            if (!parentUnlocked && isSettingsOrInstaller(pkg)) {
                blockApp(pkg, "Настройки и установка приложений защищены Райей.\n\nЧтобы изменить системные параметры, введите родительский PIN в приложении «Райя · Родительский контроль».");
                return;
            }
        }

        String blocked = prefs.getString("blocked_apps", "[]");
        if (RayaPolicy.jsonArrayContains(blocked, pkg)) {
            blockApp(pkg, "Это приложение заблокировано родителем.");
            return;
        }

        long now = System.currentTimeMillis();
        long dayStart = RayaPolicy.startOfTodayMillis();
        Map<String, Long> totals = null;

        // Лимит на конкретное приложение.
        int appLimit = RayaPolicy.jsonObjectInt(prefs.getString("app_limits", "{}"), pkg, 0);
        if (appLimit > 0) {
            totals = RayaPolicy.usageTotals(this, dayStart, now);
            long used = totals.getOrDefault(pkg, 0L);
            if (used >= appLimit * 60000L) {
                blockApp(pkg, "Лимит времени на это приложение исчерпан (" + appLimit + " мин в день).");
                return;
            }
        }

        // Общий лимит экранного времени.
        if (prefs.getBoolean("screen_time_enabled", true)) {
            int dailyLimit = prefs.getInt("daily_limit_minutes", 120);
            if (dailyLimit > 0) {
                if (totals == null) totals = RayaPolicy.usageTotals(this, dayStart, now);
                long total = 0;
                for (Long v : totals.values()) total += v == null ? 0 : v;
                if (total >= dailyLimit * 60000L) {
                    blockApp(pkg, "Дневной лимит экранного времени исчерпан: " + dailyLimit + " мин.\n\nЗавтра лимит обновится автоматически.");
                    return;
                }
            }
        }

        // Режим сна / bedtime.
        if (prefs.getBoolean("bedtime_enabled", false)) {
            Calendar cal = Calendar.getInstance();
            int nowMinutes = cal.get(Calendar.HOUR_OF_DAY) * 60 + cal.get(Calendar.MINUTE);
            String start = prefs.getString("bedtime_start", "21:00");
            String end = prefs.getString("bedtime_end", "07:00");
            if (RayaPolicy.isBedtime(start, end, nowMinutes)) {
                blockApp(pkg, "Сейчас время сна (" + start + "–" + end + ").\n\nТелефон отдыхает до утра — экранное время ограничено Райей.");
                return;
            }
        }

        // Фильтр нежелательного контента по ключевым словам.
        if (prefs.getBoolean("filter_enabled", false)) {
            String keywords = prefs.getString("filter_keywords", "");
            if (!keywords.trim().isEmpty() && now - lastKeywordCheck > 900) {
                lastKeywordCheck = now;
                String hit = findBlockedKeyword(keywords);
                if (hit != null) {
                    blockApp(pkg, "Фильтр Райи заблокировал контент по слову «" + hit + "».\n\nПопроси родителя проверить страницу или снять ограничение.");
                    return;
                }
            }
        } else {
            removeOverlay();
        }
    }

    private boolean isLauncherOrSystemUi(String pkg) {
        if (pkg.equals("com.android.systemui")) return true;
        try {
            Intent home = new Intent(Intent.ACTION_MAIN);
            home.addCategory(Intent.CATEGORY_HOME);
            ResolveInfo ri = getPackageManager().resolveActivity(home, PackageManager.MATCH_DEFAULT_ONLY);
            if (ri != null && ri.activityInfo != null && pkg.equals(ri.activityInfo.packageName)) return true;
        } catch (Exception ignored) {
        }
        return false;
    }

    private boolean isDialer(String pkg) {
        try {
            Intent dial = new Intent(Intent.ACTION_DIAL);
            ResolveInfo ri = getPackageManager().resolveActivity(dial, PackageManager.MATCH_DEFAULT_ONLY);
            if (ri != null && ri.activityInfo != null && pkg.equals(ri.activityInfo.packageName)) return true;
        } catch (Exception ignored) {
        }
        return pkg.equals("com.android.dialer") || pkg.equals("com.google.android.dialer");
    }

    private boolean isSettingsOrInstaller(String pkg) {
        if (pkg.equals("com.android.settings")) return true;
        if (pkg.contains("packageinstaller")) return true;
        return pkg.equals("com.google.android.packageinstaller")
                || pkg.equals("com.android.packageinstaller")
                || pkg.equals("com.android.permissioncontroller")
                || pkg.equals("com.google.android.permissioncontroller");
    }

    private String findBlockedKeyword(String raw) {
        AccessibilityNodeInfo root = null;
        try {
            root = getRootInActiveWindow();
            if (root == null) return null;
            String[] parts = raw.toLowerCase().split("[,;\\n]+");
            for (String part : parts) {
                String kw = part.trim();
                if (kw.length() < 3) continue;
                if (containsText(root, kw, 0)) return kw;
            }
        } catch (Exception ignored) {
        } finally {
            if (root != null) {
                try {
                    root.recycle();
                } catch (Exception ignored) {
                }
            }
        }
        return null;
    }

    private boolean containsText(AccessibilityNodeInfo node, String kw, int depth) {
        if (node == null || depth > 6) return false;
        try {
            CharSequence text = node.getText();
            if (text != null && text.toString().toLowerCase().contains(kw)) return true;
            CharSequence desc = node.getContentDescription();
            if (desc != null && desc.toString().toLowerCase().contains(kw)) return true;
            int count = node.getChildCount();
            for (int i = 0; i < count; i++) {
                AccessibilityNodeInfo child = node.getChild(i);
                if (child != null) {
                    boolean hit = containsText(child, kw, depth + 1);
                    try {
                        child.recycle();
                    } catch (Exception ignored) {
                    }
                    if (hit) return true;
                }
            }
        } catch (Exception ignored) {
        }
        return false;
    }

    private void blockApp(String pkg, String reason) {
        if (overlayShown && pkg.equals(overlayPkg)) return;
        removeOverlay();
        overlayPkg = pkg;
        showOverlay(reason);
    }

    private int dp(float value) {
        return (int) TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, getResources().getDisplayMetrics());
    }

    private void showOverlay(String reason) {
        if (windowManager == null) return;
        try {
            FrameLayout root = new FrameLayout(this);
            root.setBackgroundColor(Color.parseColor("#F2060C1A"));

            LinearLayout box = new LinearLayout(this);
            box.setOrientation(LinearLayout.VERTICAL);
            box.setGravity(Gravity.CENTER);
            box.setPadding(dp(28), dp(36), dp(28), dp(36));
            FrameLayout.LayoutParams boxLp = new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT);
            root.addView(box, boxLp);

            TextView emblem = new TextView(this);
            emblem.setText("◈");
            emblem.setTextColor(Color.parseColor("#00E5FF"));
            emblem.setTextSize(TypedValue.COMPLEX_UNIT_SP, 46);
            emblem.setGravity(Gravity.CENTER);
            box.addView(emblem);

            TextView brand = new TextView(this);
            brand.setText("П.Е.Р.С.И.К. ПРАЙМ · РАЙЯ");
            brand.setTextColor(Color.parseColor("#00E5FF"));
            brand.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
            brand.setGravity(Gravity.CENTER);
            brand.setLetterSpacing(0.12f);
            LinearLayout.LayoutParams brandLp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            brandLp.topMargin = dp(8);
            box.addView(brand, brandLp);

            TextView title = new TextView(this);
            title.setText("ЗАЩИТА АКТИВНА");
            title.setTextColor(Color.WHITE);
            title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 26);
            title.setGravity(Gravity.CENTER);
            LinearLayout.LayoutParams titleLp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            titleLp.topMargin = dp(14);
            box.addView(title, titleLp);

            TextView msg = new TextView(this);
            msg.setText(reason);
            msg.setTextColor(Color.parseColor("#C7D6F0"));
            msg.setTextSize(TypedValue.COMPLEX_UNIT_SP, 17);
            msg.setGravity(Gravity.CENTER);
            msg.setLineSpacing(dp(4), 1f);
            LinearLayout.LayoutParams msgLp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            msgLp.topMargin = dp(18);
            box.addView(msg, msgLp);

            TextView hint = new TextView(this);
            hint.setText("Родитель может снять ограничение через приложение Райи (PIN).");
            hint.setTextColor(Color.parseColor("#7D91BD"));
            hint.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
            hint.setGravity(Gravity.CENTER);
            LinearLayout.LayoutParams hintLp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            hintLp.topMargin = dp(14);
            box.addView(hint, hintLp);

            Button btn = new Button(this);
            btn.setText("ПОНЯТНО · НА ГЛАВНЫЙ ЭКРАН");
            btn.setTextColor(Color.WHITE);
            btn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
            btn.setAllCaps(true);
            GradientDrawable bg = new GradientDrawable();
            bg.setColor(Color.parseColor("#00A3FF"));
            bg.setCornerRadius(dp(14));
            btn.setBackground(bg);
            LinearLayout.LayoutParams btnLp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, dp(54));
            btnLp.topMargin = dp(28);
            box.addView(btn, btnLp);
            btn.setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    removeOverlay();
                    performGlobalAction(GLOBAL_ACTION_HOME);
                }
            });

            WindowManager.LayoutParams lp = new WindowManager.LayoutParams(
                    WindowManager.LayoutParams.MATCH_PARENT,
                    WindowManager.LayoutParams.MATCH_PARENT,
                    Build.VERSION.SDK_INT >= 22
                            ? WindowManager.LayoutParams.TYPE_ACCESSIBILITY_OVERLAY
                            : WindowManager.LayoutParams.TYPE_SYSTEM_ALERT,
                    WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
                            | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
                    PixelFormat.TRANSLUCENT);
            lp.gravity = Gravity.CENTER;
            windowManager.addView(root, lp);
            overlayView = root;
            overlayShown = true;
        } catch (Exception ignored) {
            overlayShown = false;
            performGlobalAction(GLOBAL_ACTION_HOME);
        }
    }

    private void removeOverlay() {
        if (!overlayShown) return;
        try {
            if (windowManager != null && overlayView != null) {
                windowManager.removeView(overlayView);
            }
        } catch (Exception ignored) {
        }
        overlayView = null;
        overlayShown = false;
        overlayPkg = "";
    }

    @Override
    public void onInterrupt() {
    }

    @Override
    public void onDestroy() {
        removeOverlay();
        super.onDestroy();
    }
}
