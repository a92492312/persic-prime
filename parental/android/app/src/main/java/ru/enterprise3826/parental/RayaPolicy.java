package ru.enterprise3826.parental;

import android.app.usage.UsageEvents;
import android.app.usage.UsageStatsManager;
import android.content.Context;
import android.content.SharedPreferences;
import android.os.Build;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.Calendar;
import java.util.HashMap;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Общие правила родительского контроля Райи: настройки, лимиты и расписание сна. */
public final class RayaPolicy {
    public static final String PREFS = "raya_parental";

    private RayaPolicy() {}

    public static SharedPreferences prefs(Context ctx) {
        return ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    }

    public static long startOfTodayMillis() {
        Calendar c = Calendar.getInstance();
        c.set(Calendar.HOUR_OF_DAY, 0);
        c.set(Calendar.MINUTE, 0);
        c.set(Calendar.SECOND, 0);
        c.set(Calendar.MILLISECOND, 0);
        return c.getTimeInMillis();
    }

    public static int parseHm(String s, int fallback) {
        if (s == null) return fallback;
        Matcher m = Pattern.compile("^(\\d{1,2}):(\\d{2})$").matcher(s.trim());
        if (!m.matches()) return fallback;
        int h = Math.min(23, Math.max(0, Integer.parseInt(m.group(1))));
        int min = Math.min(59, Math.max(0, Integer.parseInt(m.group(2))));
        return h * 60 + min;
    }

    public static boolean isBedtime(String start, String end, int nowMinutes) {
        int s = parseHm(start, 21 * 60);
        int e = parseHm(end, 7 * 60);
        if (s == e) return false;
        if (s < e) return nowMinutes >= s && nowMinutes < e;
        return nowMinutes >= s || nowMinutes < e;
    }

    public static Map<String, Long> usageTotals(Context ctx, long start, long end) {
        Map<String, Long> totals = new HashMap<>();
        try {
            UsageStatsManager usm = (UsageStatsManager) ctx.getSystemService(Context.USAGE_STATS_SERVICE);
            if (usm == null) return totals;
            UsageEvents events = usm.queryEvents(start, end);
            if (events == null) return totals;
            int fg = Build.VERSION.SDK_INT >= 29
                    ? UsageEvents.Event.ACTIVITY_RESUMED
                    : UsageEvents.Event.MOVE_TO_FOREGROUND;
            int bg = Build.VERSION.SDK_INT >= 29
                    ? UsageEvents.Event.ACTIVITY_PAUSED
                    : UsageEvents.Event.MOVE_TO_BACKGROUND;
            String lastPkg = null;
            long lastTs = 0;
            UsageEvents.Event ev = new UsageEvents.Event();
            while (events.hasNextEvent()) {
                events.getNextEvent(ev);
                String pkg = ev.getPackageName();
                int type = ev.getEventType();
                if (type == fg) {
                    if (lastPkg != null) {
                        long add = Math.max(0, ev.getTimeStamp() - lastTs);
                        totals.put(lastPkg, totals.getOrDefault(lastPkg, 0L) + add);
                    }
                    lastPkg = pkg;
                    lastTs = ev.getTimeStamp();
                } else if (type == bg) {
                    if (lastPkg != null && lastPkg.equals(pkg)) {
                        long add = Math.max(0, ev.getTimeStamp() - lastTs);
                        totals.put(lastPkg, totals.getOrDefault(lastPkg, 0L) + add);
                        lastPkg = null;
                    }
                }
            }
            if (lastPkg != null) {
                long add = Math.max(0, end - lastTs);
                totals.put(lastPkg, totals.getOrDefault(lastPkg, 0L) + add);
            }
        } catch (Exception ignored) {
        }
        return totals;
    }

    public static long totalUsageToday(Context ctx) {
        long sum = 0;
        for (Long v : usageTotals(ctx, startOfTodayMillis(), System.currentTimeMillis()).values()) {
            sum += v == null ? 0 : v;
        }
        return sum;
    }

    public static boolean jsonArrayContains(String raw, String value) {
        if (raw == null || value == null) return false;
        try {
            JSONArray arr = new JSONArray(raw);
            for (int i = 0; i < arr.length(); i++) {
                if (value.equals(arr.optString(i))) return true;
            }
        } catch (Exception ignored) {
        }
        return false;
    }

    public static int jsonObjectInt(String raw, String key, int fallback) {
        if (raw == null || key == null) return fallback;
        try {
            JSONObject o = new JSONObject(raw);
            return o.optInt(key, fallback);
        } catch (Exception ignored) {
        }
        return fallback;
    }
}
