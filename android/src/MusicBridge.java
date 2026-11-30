package local.cc700.music;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCallback;
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattServer;
import android.bluetooth.BluetoothGattServerCallback;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothManager;
import android.bluetooth.BluetoothProfile;
import android.bluetooth.le.AdvertiseCallback;
import android.bluetooth.le.AdvertiseData;
import android.bluetooth.le.AdvertiseSettings;
import android.bluetooth.le.BluetoothLeAdvertiser;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.media.session.PlaybackState;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.ParcelUuid;

import java.util.Arrays;

public final class MusicBridge extends Service {
    static final String APPROVE = "local.cc700.music.APPROVE";
    static final String TARGET = "local.cc700.music.TARGET";
    private static final String STOP = "local.cc700.music.STOP";
    private static final String CHANNEL = "music_bridge";

    // Service and activity share the main thread and the same process.
    static Runnable statusChanged;
    static String status = "蓝牙联调未开启";
    static boolean running;
    static boolean canApprove;

    private final Handler main = new Handler(Looper.getMainLooper());
    private byte[] music;
    private MediaMonitor media;
    private BluetoothAdapter adapter;
    private BluetoothGattServer server;
    private GattCallbacks gattCallbacks;
    private BluetoothLeAdvertiser advertiser;
    private boolean advertising;
    private BluetoothDevice peer;
    private BluetoothDevice approved;
    private BluetoothDevice target;
    private String selectedAddress;
    private boolean watchingAdapter;
    private BluetoothGatt dial;
    private int reconnectDelay = 2000;
    private final Runnable reconnect = this::connectBike;
    private final Runnable dialTimeout = () -> retryBike("连接码表超时");
    private byte[] readSnapshot;
    private final BroadcastReceiver adapterState = new BroadcastReceiver() {
        @Override public void onReceive(Context context, Intent intent) {
            if (!running || !BluetoothAdapter.ACTION_STATE_CHANGED.equals(intent.getAction())) return;
            try {
                updateGatt();
            } catch (SecurityException | IllegalStateException e) {
                fail("无法恢复蓝牙连接，请检查附近设备权限");
            }
        }
    };

    @Override public IBinder onBind(Intent intent) { return null; }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        String action = intent == null ? null : intent.getAction();
        if (STOP.equals(action)) {
            stopSelf();
            return START_NOT_STICKY;
        }
        if (APPROVE.equals(action)) {
            if (running && peer != null && (approved == null || approved.equals(peer))) {
                approved = peer;
                updateStatus("已允许连接，等待读取播放信息");
            }
            return START_NOT_STICKY;
        }
        if (running) return START_NOT_STICKY;

        getSystemService(NotificationManager.class).createNotificationChannel(
                new NotificationChannel(CHANNEL, "音乐蓝牙联调", NotificationManager.IMPORTANCE_LOW));
        PendingIntent open = PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class),
                PendingIntent.FLAG_IMMUTABLE);
        PendingIntent stop = PendingIntent.getService(this, 1,
                new Intent(this, MusicBridge.class).setAction(STOP), PendingIntent.FLAG_IMMUTABLE);
        try {
            startForeground(1, new Notification.Builder(this, CHANNEL)
                    .setSmallIcon(android.R.drawable.ic_media_play)
                    .setContentTitle("音乐蓝牙联调")
                    .setContentText("可从应用或此通知关闭")
                    .setContentIntent(open).setOngoing(true)
                    .addAction(new Notification.Action.Builder(null, "关闭", stop).build()).build());
            running = true;
            updateStatus("正在启动蓝牙联调…");
            media = new MediaMonitor(this, () -> music = MusicProtocol.encode(media.snapshot()));
            media.start();
            selectedAddress = intent == null ? null : intent.getStringExtra(TARGET);
            BluetoothManager manager = getSystemService(BluetoothManager.class);
            adapter = manager == null ? null : manager.getAdapter();
            if (adapter == null) {
                fail("此手机不支持蓝牙");
                return START_NOT_STICKY;
            }
            IntentFilter filter = new IntentFilter(BluetoothAdapter.ACTION_STATE_CHANGED);
            if (Build.VERSION.SDK_INT >= 33) registerReceiver(adapterState, filter, Context.RECEIVER_EXPORTED);
            else registerReceiver(adapterState, filter);
            watchingAdapter = true;
            updateGatt();
        } catch (SecurityException | IllegalStateException e) {
            fail("无法启动蓝牙联调，请检查蓝牙和附近设备权限");
        }
        return START_NOT_STICKY;
    }

    private void updateGatt() {
        if (!adapter.isEnabled()) {
            closeGatt();
            updateStatus("蓝牙已关闭，重新开启后将自动连接");
            return;
        }
        if (server != null) return;
        updateStatus("正在启动蓝牙联调…");
        if (selectedAddress != null) {
            for (BluetoothDevice device : adapter.getBondedDevices()) {
                if (device.getAddress().equals(selectedAddress)) {
                    target = approved = device;
                    break;
                }
            }
            if (target == null) {
                fail("码表已取消配对，请重新配对");
                return;
            }
        } else {
            advertiser = adapter.getBluetoothLeAdvertiser();
            if (advertiser == null) {
                fail("此手机不支持 BLE 广播");
                return;
            }
        }
        gattCallbacks = new GattCallbacks();
        server = getSystemService(BluetoothManager.class).openGattServer(this, gattCallbacks);
        if (server == null) {
            fail("无法打开手机的蓝牙服务");
            return;
        }
        BluetoothGattService service = new BluetoothGattService(
                MusicProtocol.SERVICE, BluetoothGattService.SERVICE_TYPE_PRIMARY);
        service.addCharacteristic(new BluetoothGattCharacteristic(MusicProtocol.STATE,
                BluetoothGattCharacteristic.PROPERTY_READ,
                BluetoothGattCharacteristic.PERMISSION_READ_ENCRYPTED));
        service.addCharacteristic(new BluetoothGattCharacteristic(MusicProtocol.COMMAND,
                BluetoothGattCharacteristic.PROPERTY_WRITE,
                BluetoothGattCharacteristic.PERMISSION_WRITE_ENCRYPTED));
        if (!server.addService(service)) gattFailure("无法注册音乐蓝牙服务");
    }

    private void gattFailure(String message) {
        if (adapter.isEnabled()) fail(message);
        else updateGatt();
    }

    private void connectBike() {
        if (!running || target == null || dial != null) return;
        try {
            if (!adapter.isEnabled()) {
                updateGatt();
                return;
            }
            if (target.getBondState() != BluetoothDevice.BOND_BONDED) {
                fail("码表已取消配对，请重新配对");
                return;
            }
            updateStatus("正在连接码表…");
            dial = target.connectGatt(this, false, dialCallback, BluetoothDevice.TRANSPORT_LE);
            if (dial == null) retryBike("无法连接码表");
            else main.postDelayed(dialTimeout, 15000);
        } catch (SecurityException | IllegalStateException e) {
            fail("无法连接码表，请检查蓝牙和附近设备权限");
        }
    }

    private void retryBike(String reason) {
        closeDial();
        if (!running || target == null) return;
        peer = null;
        readSnapshot = null;
        updateStatus(reason + "，将自动重试");
        main.removeCallbacks(reconnect);
        main.postDelayed(reconnect, reconnectDelay);
        reconnectDelay = Math.min(30000, reconnectDelay * 2);
    }

    private void closeDial() {
        main.removeCallbacks(dialTimeout);
        BluetoothGatt closing = dial;
        dial = null;
        if (closing != null) {
            try {
                closing.close();
            } catch (SecurityException ignored) {}
        }
    }

    private final BluetoothGattCallback dialCallback = new BluetoothGattCallback() {
        @Override public void onConnectionStateChange(BluetoothGatt gatt, int status, int state) {
            main.post(() -> {
                if (!running || dial != gatt) return;
                if (status == BluetoothGatt.GATT_SUCCESS && state == BluetoothProfile.STATE_CONNECTED) {
                    main.removeCallbacks(dialTimeout);
                    reconnectDelay = 2000;
                    if (!target.equals(peer)) updateStatus("已连接码表，等待音乐页读取");
                } else if (status != BluetoothGatt.GATT_SUCCESS || state == BluetoothProfile.STATE_DISCONNECTED) {
                    retryBike("码表连接已断开 (" + status + ")");
                }
            });
        }
    };

    private void advertise() {
        if (server == null || advertising) return;
        AdvertiseSettings settings = new AdvertiseSettings.Builder()
                .setAdvertiseMode(AdvertiseSettings.ADVERTISE_MODE_LOW_LATENCY)
                .setConnectable(true).build();
        AdvertiseData data = new AdvertiseData.Builder()
                .addServiceUuid(new ParcelUuid(MusicProtocol.SERVICE)).build();
        try {
            advertising = true;
            advertiser.startAdvertising(settings, data, advertCallback);
        } catch (SecurityException | IllegalStateException e) {
            fail("无法广播音乐服务，请检查蓝牙");
        }
    }

    private void stopAdvertising() {
        if (!advertising) return;
        advertising = false;
        advertiser.stopAdvertising(advertCallback);
    }

    private final AdvertiseCallback advertCallback = new AdvertiseCallback() {
        @Override public void onStartSuccess(AdvertiseSettings settings) {
            main.post(() -> {
                if (server != null && advertising && peer == null) updateStatus("正在广播，等待测试设备连接");
            });
        }

        @Override public void onStartFailure(int errorCode) {
            main.post(() -> {
                if (server != null && advertising) fail("蓝牙广播启动失败 (" + errorCode + ")");
            });
        }
    };

    private final class GattCallbacks extends BluetoothGattServerCallback {
        private boolean isCurrent() {
            return server != null && gattCallbacks == this;
        }

        @Override public void onServiceAdded(int result, BluetoothGattService service) {
            main.post(() -> {
                if (!isCurrent()) return;
                if (result == BluetoothGatt.GATT_SUCCESS && target != null) connectBike();
                else if (result == BluetoothGatt.GATT_SUCCESS) advertise();
                else gattFailure("蓝牙服务注册失败 (" + result + ")");
            });
        }

        @Override public void onConnectionStateChange(BluetoothDevice device, int result, int state) {
            main.post(() -> {
                if (!isCurrent()) return;
                if (state == BluetoothProfile.STATE_CONNECTED && result == BluetoothGatt.GATT_SUCCESS
                        && device.equals(approved)) {
                    peer = device;
                    updateStatus(target == null ? "测试设备已连接" : "已连接码表，等待音乐页读取");
                } else if (state == BluetoothProfile.STATE_DISCONNECTED && device.equals(peer)) {
                    peer = null;
                    readSnapshot = null;
                    updateStatus(target == null ? "正在广播，等待测试设备连接" : "码表音乐连接已断开");
                }
            });
        }

        @Override public void onCharacteristicReadRequest(BluetoothDevice device, int requestId,
                int offset, BluetoothGattCharacteristic characteristic) {
            main.post(() -> {
                if (!isCurrent()) return;
                if (!MusicProtocol.STATE.equals(characteristic.getUuid()) || !authorizeRequest(device)) {
                    reply(device, requestId, BluetoothGatt.GATT_READ_NOT_PERMITTED, offset, null);
                    return;
                }
                if (offset == 0) readSnapshot = music;
                if (readSnapshot == null || offset < 0 || offset > readSnapshot.length) {
                    reply(device, requestId, BluetoothGatt.GATT_INVALID_OFFSET, offset, null);
                    return;
                }
                if (offset == 0) updateStatus("播放信息正在同步");
                reply(device, requestId, BluetoothGatt.GATT_SUCCESS, offset,
                        Arrays.copyOfRange(readSnapshot, offset, readSnapshot.length));
            });
        }

        @Override public void onCharacteristicWriteRequest(BluetoothDevice device, int requestId,
                BluetoothGattCharacteristic characteristic, boolean preparedWrite, boolean responseNeeded,
                int offset, byte[] value) {
            main.post(() -> {
                if (!isCurrent()) return;
                int result = BluetoothGatt.GATT_WRITE_NOT_PERMITTED;
                long action = 0;
                if (authorized(device) && MusicProtocol.COMMAND.equals(characteristic.getUuid()) && !preparedWrite) {
                    if (offset != 0) {
                        result = BluetoothGatt.GATT_INVALID_OFFSET;
                    } else if (value == null || value.length != 1) {
                        result = BluetoothGatt.GATT_INVALID_ATTRIBUTE_LENGTH;
                    } else if ((action = supportedCommand(value[0])) != 0) {
                        result = BluetoothGatt.GATT_SUCCESS;
                    } else {
                        result = BluetoothGatt.GATT_REQUEST_NOT_SUPPORTED;
                    }
                }
                if (responseNeeded) reply(device, requestId, result, offset, null);
                if (result == BluetoothGatt.GATT_SUCCESS) media.command(action);
            });
        }
    }

    private boolean authorized(BluetoothDevice device) {
        return device.equals(peer) && device.equals(approved);
    }

    private boolean authorizeRequest(BluetoothDevice device) {
        if (device.equals(approved)) {
            peer = device;
            return true;
        }
        if (approved == null && peer == null) {
            peer = device;
            String name;
            try {
                name = device.getName();
            } catch (SecurityException e) {
                name = null;
            }
            String address = device.getAddress();
            if (name == null || name.isEmpty()) name = address;
            updateStatus(name + " 请求读取播放信息");
        }
        return false;
    }

    private long supportedCommand(int command) {
        if ((media.snapshot().actions & command) == 0) return 0;
        switch (command) {
            case MusicProtocol.PREVIOUS: return PlaybackState.ACTION_SKIP_TO_PREVIOUS;
            case MusicProtocol.PLAY: return PlaybackState.ACTION_PLAY;
            case MusicProtocol.PAUSE: return PlaybackState.ACTION_PAUSE;
            case MusicProtocol.NEXT: return PlaybackState.ACTION_SKIP_TO_NEXT;
            default: return 0;
        }
    }

    private void reply(BluetoothDevice device, int id, int result, int offset, byte[] value) {
        try {
            server.sendResponse(device, id, result, offset, value);
        } catch (SecurityException e) {
            fail("附近设备权限已关闭");
        }
    }

    private void fail(String message) {
        close();
        updateStatus(message);
        stopSelf();
    }

    private void updateStatus(String message) {
        boolean pending = running && peer != null && approved == null;
        if (status.equals(message) && canApprove == pending) return;
        status = message;
        canApprove = pending;
        if (statusChanged != null) statusChanged.run();
    }

    private void close() {
        running = false;
        canApprove = false;
        if (watchingAdapter) {
            unregisterReceiver(adapterState);
            watchingAdapter = false;
        }
        if (media != null) media.stop();
        closeGatt();
    }

    private void closeGatt() {
        main.removeCallbacks(reconnect);
        closeDial();
        gattCallbacks = null;
        try {
            stopAdvertising();
        } catch (SecurityException ignored) {}
        advertiser = null;
        if (server != null) {
            BluetoothGattServer closing = server;
            server = null;
            try {
                closing.close();
            } catch (SecurityException ignored) {}
        }
        peer = null;
        approved = null;
        target = null;
        readSnapshot = null;
        reconnectDelay = 2000;
    }

    @Override public void onDestroy() {
        boolean wasRunning = running;
        close();
        if (wasRunning) updateStatus("蓝牙联调已关闭");
        super.onDestroy();
    }
}
