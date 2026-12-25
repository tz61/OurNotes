package org.ournotes;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.graphics.drawable.Icon;
import android.media.MediaMetadata;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;

/**
 * A PDF read aloud goes on behind other apps and with the screen off: this service, with its
 * notification, tells the system so, which stops an app that is not seen otherwise. The buttons of
 * the notification, of the lock screen and of headphones are its media session's. Voice says when it
 * is read; all here is in the main thread.
 */
public class ReadingService extends Service {
    static final int OFF = 0, PAUSED = 1, READING = 2;  // (as Speaker::Use)

    private static final String CHANNEL = "reading";
    private static final String PLAY = "org.ournotes.PLAY", PAUSE = "org.ournotes.PAUSE", END = "org.ournotes.END";
    private static final int NOTIFICATION = 1;
    private static final long PAUSE_LASTS = 10 * 60 * 1000;  // paused for longer it is over, as for players of music

    private static final Handler main = new Handler(Looper.getMainLooper());
    private static ReadingService service;  // null: it does not run
    private static Voice voice;
    private static String title = "";
    private static int use = OFF;

    private MediaSession session;
    private PowerManager.WakeLock awake;
    private final Runnable end = this::end;

    static void show(Context context, Voice by, int now, String what) {
        Context app = context.getApplicationContext();
        main.post(() -> {
            if (now == OFF && by != voice)
                return;  // (another reads meanwhile)
            voice = now == OFF ? null : by;
            use = now;
            title = what;
            if (service != null) {
                service.update();
            } else if (now == READING) {
                try {
                    app.startForegroundService(new Intent(app, ReadingService.class));
                } catch (IllegalStateException e) {
                    // (not while the app is behind others: it is read as long as the system lets it)
                }
            }
        });
    }

    @Override
    public void onCreate() {
        super.onCreate();
        service = this;
        NotificationChannel channel = new NotificationChannel(CHANNEL, "Reading aloud", NotificationManager.IMPORTANCE_LOW);
        channel.setShowBadge(false);
        getSystemService(NotificationManager.class).createNotificationChannel(channel);
        awake = getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "OurNotes:reading");
        awake.setReferenceCounted(false);
        session = new MediaSession(this, "OurNotes");
        session.setCallback(new MediaSession.Callback() {
            @Override
            public void onPlay() {
                command(true);
            }

            @Override
            public void onPause() {
                command(false);
            }

            @Override
            public void onStop() {
                command(false);
                end();
            }
        }, main);
        session.setActive(true);
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int id) {
        update();  // (a service that was started for the foreground has to go there, if only to end)
        String action = intent != null ? intent.getAction() : null;
        if (PLAY.equals(action) || PAUSE.equals(action))
            command(PLAY.equals(action));
        if (END.equals(action)) {
            command(false);
            end();
        }
        return START_NOT_STICKY;
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public void onDestroy() {
        main.removeCallbacks(end);
        awake.release();
        session.release();
        service = null;
        super.onDestroy();
    }

    private static void command(boolean play) {
        if (voice != null)
            voice.command(play);
    }

    private void end() {
        awake.release();
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
        service = null;  // (what is read from now on starts another)
    }

    private void update() {
        boolean reading = use == READING;
        session.setMetadata(new MediaMetadata.Builder().putString(MediaMetadata.METADATA_KEY_TITLE, title)
                .putString(MediaMetadata.METADATA_KEY_ARTIST, "OurNotes").build());
        session.setPlaybackState(new PlaybackState.Builder()
                .setActions(PlaybackState.ACTION_PLAY | PlaybackState.ACTION_PAUSE | PlaybackState.ACTION_PLAY_PAUSE | PlaybackState.ACTION_STOP)
                .setState(reading ? PlaybackState.STATE_PLAYING : PlaybackState.STATE_PAUSED, PlaybackState.PLAYBACK_POSITION_UNKNOWN, reading ? 1 : 0)
                .build());
        try {
            if (Build.VERSION.SDK_INT >= 29)
                startForeground(NOTIFICATION, notification(reading), ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
            else
                startForeground(NOTIFICATION, notification(reading));
        } catch (IllegalStateException e) {
            // (Android 12 and later, behind other apps: as above)
        }
        main.removeCallbacks(end);
        if (use == OFF) {
            end();
        } else if (reading) {
            awake.acquire();
        } else {
            awake.release();
            main.postDelayed(end, PAUSE_LASTS);
        }
    }

    private Notification notification(boolean reading) {
        Intent open = getPackageManager().getLaunchIntentForPackage(getPackageName());
        return new Notification.Builder(this, CHANNEL).setSmallIcon(icon("reading")).setContentTitle(title)
                .setContentText(reading ? "Reading aloud" : "Paused").setVisibility(Notification.VISIBILITY_PUBLIC)
                .setContentIntent(PendingIntent.getActivity(this, 0, open, PendingIntent.FLAG_IMMUTABLE))
                .setDeleteIntent(button(END)).setOngoing(reading).setShowWhen(false)
                .addAction(reading ? action("pause", "Pause", PAUSE) : action("play", "Play", PLAY))
                .addAction(action("end", "Stop", END))
                .setStyle(new Notification.MediaStyle().setMediaSession(session.getSessionToken()).setShowActionsInCompactView(0, 1))
                .build();
    }

    // (by its name: the class R is the package's, which a build can call otherwise)
    private int icon(String name) {
        return getResources().getIdentifier(name, "drawable", getPackageName());
    }

    private Notification.Action action(String icon, String name, String what) {
        return new Notification.Action.Builder(Icon.createWithResource(this, icon(icon)), name, button(what)).build();
    }

    private PendingIntent button(String what) {
        return PendingIntent.getService(this, 0, new Intent(this, ReadingService.class).setAction(what), PendingIntent.FLAG_IMMUTABLE);
    }
}
