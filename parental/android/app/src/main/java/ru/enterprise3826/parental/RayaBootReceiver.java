package ru.enterprise3826.parental;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;

import androidx.core.content.ContextCompat;

/** Автозапуск защиты Райи после перезагрузки или обновления приложения. */
public class RayaBootReceiver extends BroadcastReceiver {
    @Override
    public void onReceive(Context context, Intent intent) {
        if (context == null || intent == null) return;
        if (!RayaPolicy.prefs(context).getBoolean("protection_enabled", false)) return;
        try {
            ContextCompat.startForegroundService(context, new Intent(context, ParentalService.class));
        } catch (Exception ignored) {
        }
    }
}
