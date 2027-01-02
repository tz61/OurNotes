package org.ournotes;

import android.content.Context;
import android.media.AudioManager;
import android.media.audiofx.LoudnessEnhancer;

/**
 * An audio session whose sound can be louder than it is by itself: its loudest places are held down
 * in place of being cut off (src/gui/sound_android.cpp, Voice.java).
 */
public class Loudness {
    private final int session;
    private LoudnessEnhancer enhancer;

    public Loudness(Context context) {
        session = ((AudioManager) context.getSystemService(Context.AUDIO_SERVICE)).generateAudioSessionId();
    }

    public int session() {
        return session;
    }

    /** 1 and less: as it is. A device that cannot do it plays on as it is. */
    public synchronized void set(float volume) {
        if (volume <= 1 && enhancer == null)
            return;
        try {
            if (enhancer == null)
                enhancer = new LoudnessEnhancer(session);
            enhancer.setTargetGain(volume > 1 ? (int) Math.round(2000 * Math.log10(volume)) : 0);
            enhancer.setEnabled(volume > 1);
        } catch (RuntimeException e) {
            android.util.Log.w("OurNotes", "louder: " + e);
        }
    }

    public synchronized void release() {
        if (enhancer != null)
            enhancer.release();
        enhancer = null;
    }
}
