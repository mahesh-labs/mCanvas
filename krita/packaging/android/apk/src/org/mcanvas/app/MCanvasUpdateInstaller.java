/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

package org.mcanvas.app;

import android.app.Activity;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;
import android.util.Log;

import androidx.core.app.NotificationCompat;
import androidx.core.content.FileProvider;

import org.krita.R;
import org.qtproject.qt5.android.QtNative;

import java.io.File;

/**
 * Native Android bridge for mCanvas in-app APK updates (via FileProvider)
 * and background OS notifications.
 */
public class MCanvasUpdateInstaller {
    private static final String TAG = "mCanvas.Updater";
    private static final String CHANNEL_ID = "mcanvas_studio_notifications";

    public static boolean installApk(final String apkPath) {
        try {
            Activity activity = QtNative.activity();
            if (activity == null) {
                Log.e(TAG, "QtNative.activity() is null");
                return false;
            }
            File apkFile = new File(apkPath);
            if (!apkFile.exists()) {
                Log.e(TAG, "APK file not found: " + apkPath);
                return false;
            }

            // Android 8+: verify permission to install APKs from mCanvas
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                if (!activity.getPackageManager().canRequestPackageInstalls()) {
                    Intent permIntent = new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES);
                    permIntent.setData(Uri.parse("package:" + activity.getPackageName()));
                    permIntent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                    activity.startActivity(permIntent);
                    return false;
                }
            }

            String authority = activity.getPackageName() + ".updateprovider";
            Uri contentUri = FileProvider.getUriForFile(activity, authority, apkFile);

            Intent installIntent = new Intent(Intent.ACTION_VIEW);
            installIntent.setDataAndType(contentUri, "application/vnd.android.package-archive");
            installIntent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK);
            activity.startActivity(installIntent);
            return true;
        } catch (Exception e) {
            Log.e(TAG, "Failed to launch APK installer", e);
            return false;
        }
    }

    public static void showNotification(final String title, final String message) {
        try {
            Activity activity = QtNative.activity();
            if (activity == null) {
                return;
            }
            Context ctx = activity.getApplicationContext();
            NotificationManager nm = (NotificationManager) ctx.getSystemService(Context.NOTIFICATION_SERVICE);
            if (nm == null) {
                return;
            }

            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                NotificationChannel ch = new NotificationChannel(
                        CHANNEL_ID,
                        "mCanvas Updates & Alerts",
                        NotificationManager.IMPORTANCE_DEFAULT);
                ch.setDescription("In-app updates, export completions, and studio notifications");
                nm.createNotificationChannel(ch);
            }

            NotificationCompat.Builder builder = new NotificationCompat.Builder(ctx, CHANNEL_ID)
                    .setSmallIcon(R.drawable.ic_save_notification)
                    .setContentTitle(title)
                    .setContentText(message)
                    .setStyle(new NotificationCompat.BigTextStyle().bigText(message))
                    .setAutoCancel(true)
                    .setPriority(NotificationCompat.PRIORITY_DEFAULT);

            nm.notify((int) (System.currentTimeMillis() & 0x7fffffff), builder.build());
        } catch (Exception e) {
            Log.e(TAG, "Failed to show Android notification", e);
        }
    }
}
