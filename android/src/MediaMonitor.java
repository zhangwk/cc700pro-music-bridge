package local.cc700.music;

import android.app.NotificationManager;
import android.content.ComponentName;
import android.media.MediaDescription;
import android.media.MediaMetadata;
import android.media.session.MediaController;
import android.media.session.MediaSession;
import android.media.session.MediaSessionManager;
import android.media.session.PlaybackState;
import android.os.Handler;
import android.os.Looper;
import android.text.TextUtils;
import android.view.KeyEvent;

import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

import android.content.Context;

final class MediaMonitor {
    static final String APPLE_MUSIC = "com.apple.android.music";
    private final Handler main = new Handler(Looper.getMainLooper());
    private final Map<MediaSession.Token, WatchedSession> sessions = new LinkedHashMap<>();
    private final MediaSessionManager.OnActiveSessionsChangedListener sessionListener = this::watch;
    private final MediaSessionManager manager;
    private final ComponentName access;
    private boolean listening;
    private final Context context;
    private final Runnable changed;

    MediaMonitor(Context context, Runnable changed) {
        this.context = context;
        this.changed = changed;
        manager = context.getSystemService(MediaSessionManager.class);
        access = new ComponentName(context, MediaAccess.class);
    }

    boolean isListening() { return listening; }

    void start() {
        if (context.getSystemService(NotificationManager.class).isNotificationListenerAccessGranted(access)) {
            try {
                manager.addOnActiveSessionsChangedListener(sessionListener, access, main);
                listening = true;
                watch(manager.getActiveSessions(access));
                return;
            } catch (SecurityException e) {
                stop();
            }
        }
        changed.run();
    }

    static final class Snapshot {
        final CharSequence title;
        final CharSequence artist;
        final int state;
        final int actions;
        final String source;

        Snapshot(CharSequence title, CharSequence artist, int state, int actions, String source) {
            this.title = title;
            this.artist = artist;
            this.state = state;
            this.actions = actions;
            this.source = source;
        }
    }

    void stop() {
        if (listening) manager.removeOnActiveSessionsChangedListener(sessionListener);
        listening = false;
        for (WatchedSession session : sessions.values()) session.close();
        sessions.clear();
    }

    private void watch(List<MediaController> controllers) {
        if (!listening) return;
        Map<MediaSession.Token, WatchedSession> updated = new LinkedHashMap<>();
        if (controllers != null) {
            for (MediaController controller : controllers) {
                MediaSession.Token token = controller.getSessionToken();
                if (updated.containsKey(token)) continue;
                WatchedSession session = sessions.remove(token);
                updated.put(token, session == null ? new WatchedSession(controller) : session);
            }
        }
        for (WatchedSession session : sessions.values()) session.close();
        sessions.clear();
        sessions.putAll(updated);
        changed.run();
    }

    private MediaController current() {
        MediaController appleMusic = null;
        MediaController playing = null;
        MediaController first = null;
        for (WatchedSession session : sessions.values()) {
            MediaController controller = session.controller;
            if (first == null) first = controller;
            boolean active = isPlaying(controller.getPlaybackState());
            if (APPLE_MUSIC.equals(controller.getPackageName())) {
                if (active) return controller;
                if (appleMusic == null) appleMusic = controller;
            }
            if (active && playing == null) playing = controller;
        }
        if (playing != null) return playing;
        return appleMusic != null ? appleMusic : first;
    }

    Snapshot snapshot() {
        MediaController controller = current();
        MediaMetadata metadata = controller == null ? null : controller.getMetadata();
        MediaDescription description = metadata == null ? null : metadata.getDescription();
        PlaybackState playback = controller == null ? null : controller.getPlaybackState();
        CharSequence song = metadata == null ? null : metadata.getText(MediaMetadata.METADATA_KEY_TITLE);
        CharSequence performer = metadata == null ? null : metadata.getText(MediaMetadata.METADATA_KEY_ARTIST);
        if (TextUtils.isEmpty(song) && description != null) song = description.getTitle();
        if (TextUtils.isEmpty(performer) && description != null) performer = description.getSubtitle();

        int state = MusicProtocol.IDLE;
        if (isPlaying(playback)) state = MusicProtocol.PLAYING;
        else if (playback != null && playback.getState() == PlaybackState.STATE_PAUSED) state = MusicProtocol.PAUSED;
        else if (playback != null && playback.getState() == PlaybackState.STATE_BUFFERING) state = MusicProtocol.BUFFERING;
        int actions = 0;
        if (supports(playback, PlaybackState.ACTION_SKIP_TO_PREVIOUS)) actions |= MusicProtocol.PREVIOUS;
        if (supports(playback, PlaybackState.ACTION_SKIP_TO_NEXT)) actions |= MusicProtocol.NEXT;
        long toggle = playOrPause(playback);
        if (supports(playback, toggle | PlaybackState.ACTION_PLAY_PAUSE)) {
            actions |= toggle == PlaybackState.ACTION_PAUSE ? MusicProtocol.PAUSE : MusicProtocol.PLAY;
        }
        return new Snapshot(song, performer, state, actions, controller == null ? null : controller.getPackageName());
    }

    void command(long action) {
        MediaController controller = current();
        if (controller == null) return;
        PlaybackState playback = controller.getPlaybackState();
        MediaController.TransportControls transport = controller.getTransportControls();
        if (action == PlaybackState.ACTION_PLAY_PAUSE) {
            long directAction = playOrPause(playback);
            if (supports(playback, directAction)) {
                if (directAction == PlaybackState.ACTION_PAUSE) transport.pause();
                else transport.play();
            } else if (action == PlaybackState.ACTION_PLAY || action == PlaybackState.ACTION_PAUSE) {
            if (action == playOrPause(playback)) command(PlaybackState.ACTION_PLAY_PAUSE);
        } else if (supports(playback, action)) {
                int key = KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE;
                controller.dispatchMediaButtonEvent(new KeyEvent(KeyEvent.ACTION_DOWN, key));
                controller.dispatchMediaButtonEvent(new KeyEvent(KeyEvent.ACTION_UP, key));
            }
        } else if (action == PlaybackState.ACTION_PLAY || action == PlaybackState.ACTION_PAUSE) {
            if (action == playOrPause(playback)) command(PlaybackState.ACTION_PLAY_PAUSE);
        } else if (supports(playback, action)) {
            if (action == PlaybackState.ACTION_SKIP_TO_PREVIOUS) transport.skipToPrevious();
            else if (action == PlaybackState.ACTION_SKIP_TO_NEXT) transport.skipToNext();
        }
    }

    private static boolean supports(PlaybackState state, long actions) {
        return state != null && (state.getActions() & actions) != 0;
    }

    private static boolean isPlaying(PlaybackState state) {
        return state != null && state.getState() == PlaybackState.STATE_PLAYING;
    }

    private static long playOrPause(PlaybackState state) {
        boolean playbackInProgress = isPlaying(state) ||
                (state != null && state.getState() == PlaybackState.STATE_BUFFERING);
        return playbackInProgress ? PlaybackState.ACTION_PAUSE : PlaybackState.ACTION_PLAY;
    }

    private final class WatchedSession extends MediaController.Callback {
        private final MediaController controller;

        private WatchedSession(MediaController controller) {
            this.controller = controller;
            controller.registerCallback(this, main);
        }

        private void close() {
            controller.unregisterCallback(this);
        }

        @Override public void onPlaybackStateChanged(PlaybackState state) { changed.run(); }
        @Override public void onMetadataChanged(MediaMetadata metadata) { changed.run(); }

        @Override public void onSessionDestroyed() {
            if (sessions.get(controller.getSessionToken()) != this) return;
            sessions.remove(controller.getSessionToken());
            close();
            changed.run();
        }
    }
}
