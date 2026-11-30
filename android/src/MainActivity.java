package local.cc700.music;
import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothManager;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.media.session.PlaybackState;
import android.os.Build;
import android.os.Bundle;
import android.provider.Settings;
import android.text.TextUtils;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.util.ArrayList;

public final class MainActivity extends Activity {
    private static final int NEARBY_PERMISSION = 1;
    private static final String[] NEARBY = {
            Manifest.permission.BLUETOOTH_CONNECT, Manifest.permission.BLUETOOTH_ADVERTISE
    };
    private final Runnable bridgeObserver = this::renderBridge;
    private MediaMonitor media;
    private TextView title;
    private TextView artist;
    private TextView status;
    private Button settings;
    private Button previous;
    private Button toggle;
    private Button next;
    private TextView bridgeStatus;
    private Button bridgeToggle;
    private Button bridgeApprove;
    private Button connectBike;
    private boolean selectBikeAfterPermission;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        media = new MediaMonitor(this, this::render);

        ScrollView scroll = new ScrollView(this);
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(dp(24), dp(28), dp(24), dp(24));
        scroll.addView(page);
        setContentView(scroll);
        text(page, "CC700Pro 音乐测试", 18);
        title = text(page, "—", 30);
        artist = text(page, "", 18);
        status = text(page, "", 15);
        status.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);

        LinearLayout controls = new LinearLayout(this);
        page.addView(controls, new LinearLayout.LayoutParams(-1, -2));
        previous = control(controls, "上一首", PlaybackState.ACTION_SKIP_TO_PREVIOUS);
        toggle = control(controls, "播放", PlaybackState.ACTION_PLAY_PAUSE);
        next = control(controls, "下一首", PlaybackState.ACTION_SKIP_TO_NEXT);

        settings = new Button(this);
        settings.setText("开启通知使用权");
        settings.setOnClickListener(v -> startActivity(
                new Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS)));
        page.addView(settings);

        bridgeStatus = text(page, "", 15);
        bridgeStatus.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        bridgeToggle = new Button(this);
        bridgeToggle.setOnClickListener(v -> {
            if (MusicBridge.running) stopService(new Intent(this, MusicBridge.class));
            else startBridge();
        });
        page.addView(bridgeToggle);
        connectBike = new Button(this);
        connectBike.setText("连接已配对的 CC700 Pro");
        connectBike.setOnClickListener(v -> {
            if (hasNearbyPermission()) chooseBike();
            else {
                selectBikeAfterPermission = true;
                requestPermissions(NEARBY, NEARBY_PERMISSION);
            }
        });
        page.addView(connectBike);
        bridgeApprove = new Button(this);
        bridgeApprove.setText("允许此设备");
        bridgeApprove.setOnClickListener(v ->
                startService(new Intent(this, MusicBridge.class).setAction(MusicBridge.APPROVE)));
        page.addView(bridgeApprove);
    }

    @Override protected void onResume() {
        super.onResume();
        media.start();
        MusicBridge.statusChanged = bridgeObserver;
        renderBridge();
    }

    @Override protected void onPause() {
        if (MusicBridge.statusChanged == bridgeObserver) MusicBridge.statusChanged = null;
        media.stop();
        super.onPause();
    }

    private void renderBridge() {
        bridgeStatus.setText(MusicBridge.status);
        bridgeToggle.setText(MusicBridge.running ? "关闭蓝牙联调" : "开启蓝牙联调");
        bridgeApprove.setVisibility(MusicBridge.canApprove ? View.VISIBLE : View.GONE);
        connectBike.setVisibility(MusicBridge.running ? View.GONE : View.VISIBLE);
    }

    private boolean hasNearbyPermission() {
        if (Build.VERSION.SDK_INT < 31) return true;
        for (String permission : NEARBY) {
            if (checkSelfPermission(permission) != PackageManager.PERMISSION_GRANTED) return false;
        }
        return true;
    }

    private void startBridge() {
        selectBikeAfterPermission = false;
        if (hasNearbyPermission()) startForegroundService(new Intent(this, MusicBridge.class));
        else requestPermissions(NEARBY, NEARBY_PERMISSION);
    }

    private void chooseBike() {
        BluetoothManager manager = getSystemService(BluetoothManager.class);
        BluetoothAdapter adapter = manager == null ? null : manager.getAdapter();
        if (adapter == null || !adapter.isEnabled()) {
            bridgeStatus.setText("请先开启蓝牙");
            return;
        }
        ArrayList<BluetoothDevice> bikes = new ArrayList<>();
        ArrayList<String> labels = new ArrayList<>();
        for (BluetoothDevice device : adapter.getBondedDevices()) {
            String name = device.getName();
            if (name != null && (name.startsWith("CC700P_") || name.startsWith("CC700 Pro"))) {
                bikes.add(device);
                labels.add(name + " · " + device.getAddress());
            }
        }
        if (bikes.isEmpty()) {
            bridgeStatus.setText("没有找到已配对的 CC700 Pro，请先完成原厂配对。");
            return;
        }
        new AlertDialog.Builder(this).setTitle("允许码表读取和控制当前播放")
                .setItems(labels.toArray(new String[0]), (dialog, index) -> startForegroundService(
                        new Intent(this, MusicBridge.class).putExtra(MusicBridge.TARGET,
                                bikes.get(index).getAddress())))
                .setNegativeButton("取消", null).show();
    }

    @Override public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        if (request != NEARBY_PERMISSION) return;
        boolean select = selectBikeAfterPermission;
        selectBikeAfterPermission = false;
        if (hasNearbyPermission()) {
            if (select) chooseBike();
            else startForegroundService(new Intent(this, MusicBridge.class));
        }
        else bridgeStatus.setText("开启蓝牙联调需要附近设备权限");
    }

    private void render() {
        MediaMonitor.Snapshot music = media.snapshot();
        title.setText(TextUtils.isEmpty(music.title) ? "—" : music.title);
        artist.setText(music.artist);
        if (!media.isListening()) {
            status.setText("请授予通知使用权以读取当前播放。");
        } else if (music.source == null) {
            status.setText("请先在 Apple Music 播放一首歌。");
        } else {
            String label = "播放状态未知";
            if (music.state == MusicProtocol.PLAYING) label = "正在播放";
            else if (music.state == MusicProtocol.PAUSED) label = "已暂停";
            else if (music.state == MusicProtocol.BUFFERING) label = "正在缓冲";
            status.setText(label + " · " + (MediaMonitor.APPLE_MUSIC.equals(music.source) ? "Apple Music" : music.source));
        }
        settings.setVisibility(media.isListening() ? View.GONE : View.VISIBLE);
        previous.setEnabled((music.actions & MusicProtocol.PREVIOUS) != 0);
        next.setEnabled((music.actions & MusicProtocol.NEXT) != 0);
        toggle.setText((music.actions & MusicProtocol.PAUSE) != 0 ? "暂停" : "播放");
        toggle.setEnabled((music.actions & (MusicProtocol.PLAY | MusicProtocol.PAUSE)) != 0);
    }

    private TextView text(LinearLayout parent, String value, int size) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextSize(size);
        view.setPadding(0, 0, 0, dp(12));
        parent.addView(view);
        return view;
    }

    private Button control(LinearLayout parent, String label, long action) {
        Button button = new Button(this);
        button.setText(label);
        button.setOnClickListener(view -> media.command(action));
        parent.addView(button, new LinearLayout.LayoutParams(0, -2, 1));
        return button;
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

}
