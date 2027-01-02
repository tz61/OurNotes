package org.ournotes;

import android.app.Activity;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.os.Build;
import android.os.Bundle;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import android.view.WindowManager;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * The phone's own voice, to read a PDF aloud (src/gui/speaker_android.cpp). It is started when it is
 * first asked for, which takes a moment: what is to be said meanwhile waits.
 */
public class Voice {
    static native void started(long to, int id);
    static native void word(long to, int id, int from, int length);
    static native void finished(long to, int id);
    static native void failed(long to, boolean none);  // none: there is no voice at all
    static native void interrupted(long to);
    static native void commanded(long to, boolean play);

    private static class Text {
        int id;
        String text, language;
        float rate, volume;
    }

    private final Context context;
    private final AudioManager audio;
    private final AudioFocusRequest focus;
    private final Loudness loudness;
    private long to;  // 0: nobody listens any more
    private TextToSpeech speech;
    private boolean ready, none;
    private boolean quiet;
    private final List<Text> waiting = new ArrayList<>();
    private String language = "";
    private boolean reading;
    private boolean focused;   // the sound is ours alone
    private Object callsHeard;  // beside music: told of calls (Android 12)

    private final BroadcastReceiver unplugged = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            tellInterrupted();
        }
    };

    public Voice(Context context, long to, boolean quiet) {
        this.context = context;
        this.to = to;
        this.quiet = quiet;
        audio = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
        AudioAttributes attributes = new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA)
                .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH).build();
        focus = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN).setAudioAttributes(attributes)
                .setWillPauseWhenDucked(true)
                .setOnAudioFocusChangeListener(change -> {
                    if (change < 0)
                        tellInterrupted();
                }).build();
        loudness = new Loudness(context);
        speech = new TextToSpeech(context.getApplicationContext(), status -> begun(status, attributes));
    }

    private synchronized void begun(int status, AudioAttributes attributes) {
        if (status != TextToSpeech.SUCCESS) {  // (told at once, before the constructor is through)
            none = true;
            waiting.clear();
            if (to != 0)
                failed(to, true);
            return;
        }
        if (speech == null)
            return;  // (ended meanwhile)
        speech.setAudioAttributes(attributes);
        speech.setOnUtteranceProgressListener(new UtteranceProgressListener() {
            @Override
            public void onStart(String id) {
                synchronized (Voice.this) {
                    if (to != 0)
                        started(to, Integer.parseInt(id));
                }
            }

            @Override
            public void onRangeStart(String id, int start, int end, int frame) {
                synchronized (Voice.this) {
                    if (to != 0 && end > start)
                        word(to, Integer.parseInt(id), start, end - start);
                }
            }

            @Override
            public void onDone(String id) {
                synchronized (Voice.this) {
                    if (to != 0)
                        finished(to, Integer.parseInt(id));
                }
            }

            @Override
            public void onError(String id) {
                synchronized (Voice.this) {
                    if (to != 0)
                        failed(to, false);
                }
            }
        });
        ready = true;
        for (Text text : waiting)
            speak(text);
        waiting.clear();
    }

    private void speak(Text text) {
        if (!text.language.equals(language)) {
            language = text.language;
            // (a voice that does not know the language says what it can)
            if (speech.setLanguage(Locale.forLanguageTag(language)) < TextToSpeech.LANG_AVAILABLE)
                speech.setLanguage(Locale.getDefault());
        }
        speech.setSpeechRate(text.rate);
        Bundle how = new Bundle();
        how.putFloat(TextToSpeech.Engine.KEY_PARAM_VOLUME, quiet ? 0 : Math.min(text.volume, 1));
        loudness.set(text.volume);
        if (text.volume > 1)
            how.putInt(TextToSpeech.Engine.KEY_PARAM_SESSION_ID, loudness.session());
        if (speech.speak(text.text, TextToSpeech.QUEUE_ADD, how, Integer.toString(text.id)) != TextToSpeech.SUCCESS && to != 0)
            failed(to, false);
    }

    // volume: 1 as the voice is by itself, up to 3 (Speaker::kLoudest)
    public synchronized void say(int id, String text, String language, float rate, float volume) {
        if (none && to != 0)
            failed(to, true);
        if (none || speech == null)
            return;
        Text t = new Text();
        t.id = id;
        t.text = text;
        t.language = language;
        t.rate = rate;
        t.volume = volume;
        if (ready)
            speak(t);
        else
            waiting.add(t);
    }

    public synchronized void stop() {
        waiting.clear();
        if (ready)
            speech.stop();
    }

    // While it is read the screen stays on. Music of another app that is playing plays on beside it; else
    // the sound is this app's, and what begins later in another one ends the reading. A PDF (it has a
    // title) is read behind other apps as well.
    public synchronized void use(int use, String title) {
        if (!title.isEmpty())
            ReadingService.show(context, this, use, title);
        boolean on = use == ReadingService.READING;
        if (on == reading)
            return;
        reading = on;
        if (on) {
            focused = !audio.isMusicActive();
            if (focused)
                audio.requestAudioFocus(focus);
            else
                hearCalls(true);
            context.registerReceiver(unplugged, new IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY));
        } else {
            if (focused)
                audio.abandonAudioFocusRequest(focus);
            hearCalls(false);
            focused = false;
            context.unregisterReceiver(unplugged);
        }
        if (context instanceof Activity) {
            Activity activity = (Activity) context;
            activity.runOnUiThread(() -> {
                if (on)
                    activity.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                else
                    activity.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            });
        }
    }

    // Without the audio focus nothing tells of a call, which the reading has to wait for
    private void hearCalls(boolean on) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S)
            return;
        if (on && callsHeard == null) {
            AudioManager.OnModeChangedListener heard = mode -> {
                if (mode != AudioManager.MODE_NORMAL)
                    tellInterrupted();
            };
            audio.addOnModeChangedListener(context.getMainExecutor(), heard);
            callsHeard = heard;
        } else if (!on && callsHeard != null) {
            audio.removeOnModeChangedListener((AudioManager.OnModeChangedListener) callsHeard);
            callsHeard = null;
        }
    }

    public synchronized void end() {
        use(ReadingService.OFF, "OurNotes");
        to = 0;
        waiting.clear();
        if (speech != null)
            speech.shutdown();
        speech = null;
        loudness.release();
        ready = false;
    }

    synchronized void command(boolean play) {
        if (to != 0)
            commanded(to, play);
    }

    private synchronized void tellInterrupted() {
        if (to != 0)
            interrupted(to);
    }
}
