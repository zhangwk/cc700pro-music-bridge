package local.cc700.music;

import java.nio.ByteBuffer;
import java.nio.CharBuffer;
import java.nio.charset.CodingErrorAction;
import java.nio.charset.StandardCharsets;
import java.util.UUID;

final class MusicProtocol {
    static final UUID SERVICE = UUID.fromString("9d6d1ab0-24fd-4c5e-9b89-6d232175ca01");
    static final UUID STATE = UUID.fromString("9d6d1ab0-24fd-4c5e-9b89-6d232175ca02");
    static final UUID COMMAND = UUID.fromString("9d6d1ab0-24fd-4c5e-9b89-6d232175ca03");

    static final int VERSION = 1;
    static final int MAX_TEXT_BYTES = 96;
    static final int IDLE = 1;
    static final int PLAYING = 2;
    static final int PAUSED = 3;
    static final int BUFFERING = 4;
    static final int PREVIOUS = 1;
    static final int PLAY = 2;
    static final int PAUSE = 4;
    static final int NEXT = 8;

    static byte[] encode(MediaMonitor.Snapshot music) {
        ByteBuffer out = ByteBuffer.allocate(5 + MAX_TEXT_BYTES * 2);
        out.put((byte) VERSION).put((byte) music.state).put((byte) music.actions);
        putText(out, music.title);
        putText(out, music.artist);
        byte[] value = new byte[out.position()];
        out.flip();
        out.get(value);
        return value;
    }

    private static void putText(ByteBuffer out, CharSequence text) {
        int lengthOffset = out.position();
        out.put((byte) 0);
        if (text == null) return;
        ByteBuffer bytes = ByteBuffer.allocate(MAX_TEXT_BYTES);
        StandardCharsets.UTF_8.newEncoder()
                .onMalformedInput(CodingErrorAction.REPLACE)
                .onUnmappableCharacter(CodingErrorAction.REPLACE)
                .encode(CharBuffer.wrap(text.toString().replace('\0', '\uFFFD')), bytes, true);
        out.put(lengthOffset, (byte) bytes.position());
        bytes.flip();
        out.put(bytes);
    }

    private MusicProtocol() {}
}
