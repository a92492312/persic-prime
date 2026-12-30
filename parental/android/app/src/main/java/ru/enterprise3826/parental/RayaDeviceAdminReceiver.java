package ru.enterprise3826.parental;

import android.app.admin.DeviceAdminReceiver;
import android.content.Context;
import android.content.Intent;
import android.widget.Toast;

/** Администратор устройства: защищает приложение от удаления и позволяет удалённо блокировать экран. */
public class RayaDeviceAdminReceiver extends DeviceAdminReceiver {

    @Override
    public void onEnabled(Context context, Intent intent) {
        super.onEnabled(context, intent);
        Toast.makeText(context, "Райя: права администратора устройства активированы", Toast.LENGTH_SHORT).show();
    }

    @Override
    public CharSequence onDisableRequested(Context context, Intent intent) {
        return "Райя защищает устройство. Отключение администратора возможно только с родительским PIN в приложении «Райя · Родительский контроль».";
    }

    @Override
    public void onDisabled(Context context, Intent intent) {
        super.onDisabled(context, intent);
        Toast.makeText(context, "Райя: защита администратора отключена", Toast.LENGTH_SHORT).show();
    }
}
