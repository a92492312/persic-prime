package ru.enterprise3826.parental;

import android.Manifest;
import android.app.AppOpsManager;
import android.app.admin.DevicePolicyManager;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.location.Location;
import android.location.LocationManager;
import android.net.Uri;
import android.os.Build;
import android.os.PowerManager;
import android.os.Process;
import android.provider.Settings;
import android.util.Base64;

import androidx.core.app.ActivityCompat;
import androidx.core.content.ContextCompat;

import com.getcapacitor.JSObject;
import com.getcapacitor.Plugin;
import com.getcapacitor.PluginCall;
import com.getcapacitor.PluginMethod;
import com.getcapacitor.annotation.CapacitorPlugin;

import org.json.JSONArray;
import org.json.JSONObject;

import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/** Нативный мост родительского контроля Райи для мобильного интерфейса. */
@CapacitorPlugin(name = "Parental")
public class ParentalPlugin extends Plugin {

    private ComponentName adminComponent() {
        return new ComponentName(getContext(), RayaDeviceAdminReceiver.class);
    }

    private static String hashPin(String saltB64, String pin) throws Exception {
        byte[] salt = Base64.decode(saltB64, Base64.NO_WRAP);
        MessageDigest md = MessageDigest.getInstance("SHA-256");
        md.update(salt);
        byte[] digest = md.digest(pin.getBytes(StandardCharsets.UTF_8));
        return Base64.encodeToString(digest, Base64.NO_WRAP);
    }

    private boolean checkPin(String pin) {
        if (pin == null) return false;
        SharedPreferences p = RayaPolicy.prefs(getContext());
        String salt = p.getString("pin_salt", "");
        String hash = p.getString("pin_hash", "");
        if (salt.isEmpty() || hash.isEmpty()) return false;
        try {
            return hash.equals(hashPin(salt, pin.trim()));
        } catch (Exception e) {
            return false;
        }
    }

    private boolean isAccessibilityEnabled() {
        try {
            String enabled = Settings.Secure.getString(
                    getContext().getContentResolver(), Settings.Secure.ENABLED_ACCESSIBILITY_SERVICES);
            if (enabled == null) return false;
            ComponentName cn = new ComponentName(getContext(), RayaAccessibilityService.class);
            return enabled.contains(cn.flattenToString()) || enabled.contains(cn.flattenToShortString());
        } catch (Exception e) {
            return false;
        }
    }

    private boolean hasUsageAccess() {
        try {
            AppOpsManager ops = (AppOpsManager) getContext().getSystemService(Context.APP_OPS_SERVICE);
            if (ops == null) return false;
            int mode = ops.checkOpNoThrow(AppOpsManager.OPSTR_GET_USAGE_STATS,
                    Process.myUid(), getContext().getPackageName());
            return mode == AppOpsManager.MODE_ALLOWED;
        } catch (Exception e) {
            return false;
        }
    }

    private boolean notificationsAllowed() {
        if (Build.VERSION.SDK_INT < 33) return true;
        return ContextCompat.checkSelfPermission(getContext(), Manifest.permission.POST_NOTIFICATIONS)
                == PackageManager.PERMISSION_GRANTED;
    }

    private boolean isDeviceOwner() {
        try {
            DevicePolicyManager dpm = (DevicePolicyManager) getContext().getSystemService(Context.DEVICE_POLICY_SERVICE);
            return dpm != null && dpm.isDeviceOwnerApp(getContext().getPackageName());
        } catch (Exception e) {
            return false;
        }
    }

    private boolean isAdminActive() {
        try {
            DevicePolicyManager dpm = (DevicePolicyManager) getContext().getSystemService(Context.DEVICE_POLICY_SERVICE);
            return dpm != null && dpm.isAdminActive(adminComponent());
        } catch (Exception e) {
            return false;
        }
    }

    private JSObject buildStatus() {
        Context ctx = getContext();
        SharedPreferences p = RayaPolicy.prefs(ctx);
        JSObject ret = new JSObject();
        ret.put("pinSet", !p.getString("pin_hash", "").isEmpty());
        ret.put("adminActive", isAdminActive());
        ret.put("deviceOwner", isDeviceOwner());
        ret.put("serviceRunning", ParentalService.RUNNING);
        ret.put("accessibilityEnabled", isAccessibilityEnabled());
        ret.put("overlayAllowed", Settings.canDrawOverlays(ctx));
        ret.put("usageAccess", hasUsageAccess());
        ret.put("notificationsAllowed", notificationsAllowed());
        boolean batteryUnrestricted = true;
        try {
            PowerManager pm = (PowerManager) ctx.getSystemService(Context.POWER_SERVICE);
            if (pm != null) batteryUnrestricted = pm.isIgnoringBatteryOptimizations(ctx.getPackageName());
        } catch (Exception ignored) {
        }
        ret.put("batteryUnrestricted", batteryUnrestricted);
        ret.put("protectionEnabled", p.getBoolean("protection_enabled", false));
        ret.put("packageName", ctx.getPackageName());
        ret.put("deviceOwnerCommand", "adb shell dpm set-device-owner "
                + ctx.getPackageName() + "/.RayaDeviceAdminReceiver");
        ret.put("sdk", Build.VERSION.SDK_INT);
        ret.put("model", Build.MANUFACTURER + " " + Build.MODEL);
        ret.put("parentUnlockedUntil", p.getLong("parent_unlocked_until", 0));
        ret.put("todayUsageMs", RayaPolicy.totalUsageToday(ctx));
        return ret;
    }

    @PluginMethod
    public void getStatus(PluginCall call) {
        call.resolve(buildStatus());
    }

    @PluginMethod
    public void setPin(PluginCall call) {
        String pin = call.getString("pin", "");
        String oldPin = call.getString("oldPin", "");
        pin = pin == null ? "" : pin.trim();
        if (!pin.matches("\\d{4,8}")) {
            call.reject("PIN должен состоять из 4–8 цифр");
            return;
        }
        SharedPreferences p = RayaPolicy.prefs(getContext());
        boolean pinSet = !p.getString("pin_hash", "").isEmpty();
        if (pinSet && !checkPin(oldPin)) {
            call.reject("Неверный текущий PIN");
            return;
        }
        try {
            byte[] salt = new byte[16];
            new SecureRandom().nextBytes(salt);
            String saltB64 = Base64.encodeToString(salt, Base64.NO_WRAP);
            String hash = hashPin(saltB64, pin);
            p.edit().putString("pin_salt", saltB64).putString("pin_hash", hash).apply();
            JSObject ret = new JSObject();
            ret.put("ok", true);
            call.resolve(ret);
        } catch (Exception e) {
            call.reject("Не удалось сохранить PIN: " + e.getMessage());
        }
    }

    @PluginMethod
    public void verifyPin(PluginCall call) {
        String pin = call.getString("pin", "");
        boolean ok = checkPin(pin);
        if (ok) {
            SharedPreferences p = RayaPolicy.prefs(getContext());
            p.edit().putLong("parent_unlocked_until", System.currentTimeMillis() + 10 * 60 * 1000L).apply();
        }
        JSObject ret = new JSObject();
        ret.put("ok", ok);
        call.resolve(ret);
    }

    private JSObject buildConfig() {
        SharedPreferences p = RayaPolicy.prefs(getContext());
        JSObject ret = new JSObject();
        ret.put("dailyLimitMinutes", p.getInt("daily_limit_minutes", 120));
        ret.put("screenTimeEnabled", p.getBoolean("screen_time_enabled", true));
        ret.put("bedtimeEnabled", p.getBoolean("bedtime_enabled", false));
        ret.put("bedtimeStart", p.getString("bedtime_start", "21:00"));
        ret.put("bedtimeEnd", p.getString("bedtime_end", "07:00"));
        ret.put("strictUninstallGuard", p.getBoolean("strict_uninstall_guard", true));
        ret.put("filterEnabled", p.getBoolean("filter_enabled", false));
        ret.put("filterKeywords", p.getString("filter_keywords", ""));
        try {
            ret.put("blockedApps", new JSONArray(p.getString("blocked_apps", "[]")));
        } catch (Exception e) {
            ret.put("blockedApps", new JSONArray());
        }
        try {
            ret.put("appLimits", new JSONObject(p.getString("app_limits", "{}")));
        } catch (Exception e) {
            ret.put("appLimits", new JSONObject());
        }
        return ret;
    }

    @PluginMethod
    public void getConfig(PluginCall call) {
        call.resolve(buildConfig());
    }

    @PluginMethod
    public void saveRules(PluginCall call) {
        SharedPreferences p = RayaPolicy.prefs(getContext());
        SharedPreferences.Editor ed = p.edit();
        JSObject data = call.getData();
        if (data.has("dailyLimitMinutes")) {
            ed.putInt("daily_limit_minutes", Math.max(0, Math.min(1440, data.optInt("dailyLimitMinutes", 120))));
        }
        if (data.has("screenTimeEnabled")) {
            ed.putBoolean("screen_time_enabled", data.optBoolean("screenTimeEnabled", true));
        }
        if (data.has("bedtimeEnabled")) {
            ed.putBoolean("bedtime_enabled", data.optBoolean("bedtimeEnabled", false));
        }
        if (data.has("bedtimeStart")) {
            ed.putString("bedtime_start", data.optString("bedtimeStart", "21:00"));
        }
        if (data.has("bedtimeEnd")) {
            ed.putString("bedtime_end", data.optString("bedtimeEnd", "07:00"));
        }
        if (data.has("strictUninstallGuard")) {
            ed.putBoolean("strict_uninstall_guard", data.optBoolean("strictUninstallGuard", true));
        }
        if (data.has("filterEnabled")) {
            ed.putBoolean("filter_enabled", data.optBoolean("filterEnabled", false));
        }
        if (data.has("filterKeywords")) {
            ed.putString("filter_keywords", data.optString("filterKeywords", ""));
        }
        if (data.has("blockedApps")) {
            JSONArray arr = data.optJSONArray("blockedApps");
            ed.putString("blocked_apps", arr == null ? "[]" : arr.toString());
        }
        if (data.has("appLimits")) {
            JSONObject obj = data.optJSONObject("appLimits");
            ed.putString("app_limits", obj == null ? "{}" : obj.toString());
        }
        ed.apply();
        call.resolve(buildConfig());
    }

    @PluginMethod
    public void setProtection(PluginCall call) {
        boolean enabled = Boolean.TRUE.equals(call.getBoolean("enabled", false));
        Context ctx = getContext();
        SharedPreferences p = RayaPolicy.prefs(ctx);
        p.edit().putBoolean("protection_enabled", enabled).apply();
        try {
            if (enabled) {
                ContextCompat.startForegroundService(ctx, new Intent(ctx, ParentalService.class));
            } else {
                ctx.stopService(new Intent(ctx, ParentalService.class));
                p.edit().remove("parent_unlocked_until").apply();
            }
        } catch (Exception e) {
            call.reject("Не удалось запустить службу защиты: " + e.getMessage());
            return;
        }
        if (isDeviceOwner()) {
            try {
                DevicePolicyManager dpm = (DevicePolicyManager) ctx.getSystemService(Context.DEVICE_POLICY_SERVICE);
                if (dpm != null) {
                    dpm.setUninstallBlocked(adminComponent(), ctx.getPackageName(), enabled);
                }
            } catch (Exception ignored) {
            }
        }
        call.resolve(buildStatus());
    }

    @PluginMethod
    public void setUninstallBlocked(PluginCall call) {
        boolean enabled = Boolean.TRUE.equals(call.getBoolean("enabled", true));
        Context ctx = getContext();
        if (!isDeviceOwner()) {
            call.reject("Нужны права Device Owner. Выполните команду из инструкции на ПК через ADB.");
            return;
        }
        try {
            DevicePolicyManager dpm = (DevicePolicyManager) ctx.getSystemService(Context.DEVICE_POLICY_SERVICE);
            if (dpm == null) {
                call.reject("Служба DevicePolicyManager недоступна");
                return;
            }
            dpm.setUninstallBlocked(adminComponent(), ctx.getPackageName(), enabled);
            JSObject ret = new JSObject();
            ret.put("ok", true);
            ret.put("enabled", enabled);
            call.resolve(ret);
        } catch (Exception e) {
            call.reject("Не удалось изменить блокировку удаления: " + e.getMessage());
        }
    }

    @PluginMethod
    public void lockNow(PluginCall call) {
        Context ctx = getContext();
        if (!isAdminActive()) {
            call.reject("Сначала активируйте права администратора устройства");
            return;
        }
        try {
            DevicePolicyManager dpm = (DevicePolicyManager) ctx.getSystemService(Context.DEVICE_POLICY_SERVICE);
            if (dpm != null) {
                dpm.lockNow();
                JSObject ret = new JSObject();
                ret.put("ok", true);
                call.resolve(ret);
                return;
            }
            call.reject("Служба DevicePolicyManager недоступна");
        } catch (Exception e) {
            call.reject("Не удалось заблокировать экран: " + e.getMessage());
        }
    }

    @PluginMethod
    public void requestAdmin(PluginCall call) {
        try {
            Intent intent = new Intent(DevicePolicyManager.ACTION_ADD_DEVICE_ADMIN);
            intent.putExtra(DevicePolicyManager.EXTRA_DEVICE_ADMIN, adminComponent());
            intent.putExtra(DevicePolicyManager.EXTRA_ADD_EXPLANATION,
                    "Райя защищает приложение от удаления, следит за лимитами экрана и может заблокировать устройство.");
            getActivity().startActivity(intent);
            call.resolve();
        } catch (Exception e) {
            call.reject("Не удалось открыть запрос прав администратора: " + e.getMessage());
        }
    }

    private void openSettingsIntent(PluginCall call, Intent intent) {
        try {
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            getContext().startActivity(intent);
            call.resolve();
        } catch (Exception e) {
            call.reject("Не удалось открыть системные настройки: " + e.getMessage());
        }
    }

    @PluginMethod
    public void openAccessibilitySettings(PluginCall call) {
        openSettingsIntent(call, new Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS));
    }

    @PluginMethod
    public void openUsageAccessSettings(PluginCall call) {
        openSettingsIntent(call, new Intent(Settings.ACTION_USAGE_ACCESS_SETTINGS));
    }

    @PluginMethod
    public void openOverlaySettings(PluginCall call) {
        Intent i = new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION,
                Uri.parse("package:" + getContext().getPackageName()));
        openSettingsIntent(call, i);
    }

    @PluginMethod
    public void openNotificationSettings(PluginCall call) {
        Intent i = new Intent(Settings.ACTION_APP_NOTIFICATION_SETTINGS);
        i.putExtra(Settings.EXTRA_APP_PACKAGE, getContext().getPackageName());
        openSettingsIntent(call, i);
    }

    @PluginMethod
    public void openBatterySettings(PluginCall call) {
        openSettingsIntent(call, new Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS));
    }

    @PluginMethod
    public void openSecuritySettings(PluginCall call) {
        openSettingsIntent(call, new Intent(Settings.ACTION_SECURITY_SETTINGS));
    }

    @PluginMethod
    public void requestRuntimePermissions(PluginCall call) {
        List<String> perms = new ArrayList<>();
        if (Build.VERSION.SDK_INT >= 33) perms.add(Manifest.permission.POST_NOTIFICATIONS);
        perms.add(Manifest.permission.ACCESS_FINE_LOCATION);
        perms.add(Manifest.permission.ACCESS_COARSE_LOCATION);
        ActivityCompat.requestPermissions(getActivity(), perms.toArray(new String[0]), 3826);
        call.resolve();
    }

    @PluginMethod
    public void getInstalledApps(PluginCall call) {
        try {
            PackageManager pm = getContext().getPackageManager();
            Intent intent = new Intent(Intent.ACTION_MAIN, null);
            intent.addCategory(Intent.CATEGORY_LAUNCHER);
            List<ResolveInfo> list = pm.queryIntentActivities(intent, 0);
            Map<String, JSObject> map = new HashMap<>();
            String own = getContext().getPackageName();
            for (ResolveInfo ri : list) {
                if (ri.activityInfo == null) continue;
                String pkg = ri.activityInfo.packageName;
                if (pkg.equals(own)) continue;
                if (map.containsKey(pkg)) continue;
                ApplicationInfo ai = null;
                try {
                    ai = pm.getApplicationInfo(pkg, 0);
                } catch (Exception ignored) {
                }
                String label = "";
                try {
                    label = pm.getApplicationLabel(ai != null ? ai
                            : pm.getApplicationInfo(pkg, 0)).toString();
                } catch (Exception ignored) {
                    label = pkg;
                }
                boolean system = ai != null && ((ai.flags & ApplicationInfo.FLAG_SYSTEM) != 0);
                JSObject app = new JSObject();
                app.put("package", pkg);
                app.put("name", label);
                app.put("system", system);
                map.put(pkg, app);
            }
            List<JSObject> apps = new ArrayList<>(map.values());
            Collections.sort(apps, new Comparator<JSObject>() {
                @Override
                public int compare(JSObject a, JSObject b) {
                    return a.optString("name", "").compareToIgnoreCase(b.optString("name", ""));
                }
            });
            JSONArray arr = new JSONArray();
            for (JSObject a : apps) arr.put(a);
            JSObject ret = new JSObject();
            ret.put("apps", arr);
            call.resolve(ret);
        } catch (Exception e) {
            call.reject("Не удалось получить список приложений: " + e.getMessage());
        }
    }

    @PluginMethod
    public void getUsageStats(PluginCall call) {
        try {
            long end = call.getLong("end", System.currentTimeMillis());
            long start = call.getLong("start", RayaPolicy.startOfTodayMillis());
            Map<String, Long> totals = RayaPolicy.usageTotals(getContext(), start, end);
            PackageManager pm = getContext().getPackageManager();
            List<JSONObject> rows = new ArrayList<>();
            long totalAll = 0;
            for (Map.Entry<String, Long> e : totals.entrySet()) {
                long ms = e.getValue() == null ? 0 : e.getValue();
                if (ms < 1000) continue;
                totalAll += ms;
                String label;
                try {
                    ApplicationInfo ai = pm.getApplicationInfo(e.getKey(), 0);
                    label = pm.getApplicationLabel(ai).toString();
                } catch (Exception ex) {
                    label = e.getKey();
                }
                JSONObject o = new JSONObject();
                o.put("package", e.getKey());
                o.put("name", label);
                o.put("ms", ms);
                o.put("minutes", Math.round(ms / 60000.0));
                rows.add(o);
            }
            Collections.sort(rows, new Comparator<JSONObject>() {
                @Override
                public int compare(JSONObject a, JSONObject b) {
                    return Long.compare(b.optLong("ms", 0), a.optLong("ms", 0));
                }
            });
            JSONArray arr = new JSONArray();
            for (JSONObject o : rows) arr.put(o);
            JSObject ret = new JSObject();
            ret.put("apps", arr);
            ret.put("totalMs", totalAll);
            ret.put("totalMinutes", Math.round(totalAll / 60000.0));
            call.resolve(ret);
        } catch (Exception e) {
            call.reject("Не удалось получить статистику: " + e.getMessage());
        }
    }

    @PluginMethod
    public void getLocation(PluginCall call) {
        Context ctx = getContext();
        boolean fine = ContextCompat.checkSelfPermission(ctx, Manifest.permission.ACCESS_FINE_LOCATION)
                == PackageManager.PERMISSION_GRANTED;
        boolean coarse = ContextCompat.checkSelfPermission(ctx, Manifest.permission.ACCESS_COARSE_LOCATION)
                == PackageManager.PERMISSION_GRANTED;
        if (!fine && !coarse) {
            ActivityCompat.requestPermissions(getActivity(), new String[]{
                    Manifest.permission.ACCESS_FINE_LOCATION,
                    Manifest.permission.ACCESS_COARSE_LOCATION
            }, 3827);
            call.reject("Разрешите доступ к геолокации и нажмите кнопку ещё раз");
            return;
        }
        try {
            LocationManager lm = (LocationManager) ctx.getSystemService(Context.LOCATION_SERVICE);
            if (lm == null) {
                call.reject("Служба геолокации недоступна");
                return;
            }
            Location best = null;
            List<String> providers = lm.getProviders(true);
            for (String provider : providers) {
                try {
                    Location loc = lm.getLastKnownLocation(provider);
                    if (loc != null && (best == null || loc.getTime() > best.getTime())) best = loc;
                } catch (Exception ignored) {
                }
            }
            if (best == null) {
                call.reject("Геолокация ещё не определена. Включите GPS и откройте приложение на улице/у окна.");
                return;
            }
            SharedPreferences p = RayaPolicy.prefs(ctx);
            p.edit()
                    .putString("last_lat", String.valueOf(best.getLatitude()))
                    .putString("last_lon", String.valueOf(best.getLongitude()))
                    .putLong("last_loc_ts", best.getTime())
                    .apply();
            JSObject ret = new JSObject();
            ret.put("lat", best.getLatitude());
            ret.put("lon", best.getLongitude());
            ret.put("accuracy", best.getAccuracy());
            ret.put("time", best.getTime());
            ret.put("provider", best.getProvider());
            call.resolve(ret);
        } catch (Exception e) {
            call.reject("Ошибка геолокации: " + e.getMessage());
        }
    }

    @PluginMethod
    public void getLastLocation(PluginCall call) {
        SharedPreferences p = RayaPolicy.prefs(getContext());
        JSObject ret = new JSObject();
        String lat = p.getString("last_lat", "");
        String lon = p.getString("last_lon", "");
        if (lat.isEmpty() || lon.isEmpty()) {
            ret.put("available", false);
        } else {
            ret.put("available", true);
            try {
                ret.put("lat", Double.parseDouble(lat));
                ret.put("lon", Double.parseDouble(lon));
            } catch (Exception ignored) {
            }
            ret.put("time", p.getLong("last_loc_ts", 0));
        }
        call.resolve(ret);
    }
}
