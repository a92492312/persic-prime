package ru.enterprise3826.parental;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.app.admin.DevicePolicyManager;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;

import androidx.core.app.NotificationCompat;
import androidx.core.content.ContextCompat;

/** Постоянная служба защиты Райи: держит уведомление и следит за состоянием ограничений. */
public class ParentalService extends Service {
    public static volatile boolean RUNNING = false;

    private static final String CHANNEL_ID = "raya_parental_guard";
    private static final int NOTIF_ID = 3826;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private Runnable ticker;

    @Override
    public void onCreate() {
        super.onCreate();
        RUNNING = true;
        createChannel();
        Notification n = buildNotification();
        if (Build.VERSION.SDK_INT >= 34) {
            startForeground(NOTIF_ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE);
        } else {
            startForeground(NOTIF_ID, n);
        }
        ticker = new Runnable() {
            @Override
            public void run() {
                try {
                    NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
                    if (nm != null) nm.notify(NOTIF_ID, buildNotification());
                } catch (Exception ignored) {
                }
                handler.postDelayed(this, 30000);
            }
        };
        handler.postDelayed(ticker, 30000);
    }

    private void createChannel() {
        if (Build.VERSION.SDK_INT >= 26) {
            NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
            if (nm != null) {
                NotificationChannel ch = new NotificationChannel(
                        CHANNEL_ID, "Райя · Родительский контроль", NotificationManager.IMPORTANCE_LOW);
                ch.setDescription("Постоянная защита экранного времени и приложений");
                ch.setShowBadge(false);
                nm.createNotificationChannel(ch);
            }
        }
    }

    private Notification buildNotification() {
        SharedPreferences prefs = RayaPolicy.prefs(this);
        long usedMin = RayaPolicy.totalUsageToday(this) / 60000L;
        int limit = prefs.getInt("daily_limit_minutes", 120);
        boolean screenOn = prefs.getBoolean("screen_time_enabled", true);
        boolean adminActive = false;
        try {
            DevicePolicyManager dpm = (DevicePolicyManager) getSystemService(DEVICE_POLICY_SERVICE);
            if (dpm != null) {
                adminActive = dpm.isAdminActive(new ComponentName(this, RayaDeviceAdminReceiver.class));
            }
        } catch (Exception ignored) {
        }
        String text;
        if (!adminActive) {
            text = "Включите права администратора в приложении, чтобы защитить удаление.";
        } else if (screenOn && limit > 0) {
            text = "Экран сегодня: " + usedMin + " мин из " + limit + " мин. Защита активна.";
        } else {
            text = "Экран сегодня: " + usedMin + " мин. Защита активна.";
        }
        Intent open = new Intent(this, MainActivity.class);
        open.setFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP | Intent.FLAG_ACTIVITY_CLEAR_TOP);
        PendingIntent pi;
        if (Build.VERSION.SDK_INT >= 23) {
            pi = PendingIntent.getActivity(this, 0, open, PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
        } else {
            pi = PendingIntent.getActivity(this, 0, open, PendingIntent.FLAG_UPDATE_CURRENT);
        }
        NotificationCompat.Builder b = new NotificationCompat.Builder(this, CHANNEL_ID)
                .setSmallIcon(android.R.drawable.ic_lock_lock)
                .setContentTitle("◈ Райя · защита активна")
                .setContentText(text)
                .setStyle(new NotificationCompat.BigTextStyle().bigText(text))
                .setOngoing(true)
                .setOnlyAlertOnce(true)
                .setPriority(NotificationCompat.PRIORITY_LOW)
                .setCategory(NotificationCompat.CATEGORY_SERVICE)
                .setContentIntent(pi);
        return b.build();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        return START_STICKY;
    }

    @Override
    public void onTaskRemoved(Intent rootIntent) {
        super.onTaskRemoved(rootIntent);
        if (RayaPolicy.prefs(this).getBoolean("protection_enabled", false)) {
            try {
                ContextCompat.startForegroundService(this, new Intent(this, ParentalService.class));
            } catch (Exception ignored) {
            }
        }
    }

    @Override
    public void onDestroy() {
        RUNNING = false;
        if (ticker != null) handler.removeCallbacks(ticker);
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
